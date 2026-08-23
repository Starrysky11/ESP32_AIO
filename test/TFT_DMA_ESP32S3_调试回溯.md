# ESP32-S3 + TFT_eSPI DMA 调试回溯文档

> **项目**：HoloCubic AIO / ESP32_AIO  
> **硬件**：ESP32-S3 + ST7789 240×240（Setup24 引脚）  
> **测试入口**：`test/ScreenTest.cpp`  
> **文档目的**：记录 DMA 花屏问题的排查过程、已做验证、代码修改与参考资料，便于后续回溯。  
> **最后更新**：2026-08-24  

---

## 1. 问题背景

### 1.1 现象描述

| 阶段 | 现象 |
|------|------|
| 初始 | Mode 1（DMA 红蓝切换）**花屏**；有时闪几次后**黑屏** |
| 中期 | 串口持续打印 `frame N color=0x.... dmaBusy=0`，但屏幕不随颜色切换 |
| 对照 | **Mode 0**（普通 SPI `fillScreen`）红蓝切换**完全正常** |

### 1.2 关键结论（早期即确立）

- Mode 0 正常 → **引脚、ST7789 初始化、背光、旋转、字节序**无根本问题。
- Mode 1 串口 `dmaBusy=0` → **DMA 事务在软件层已完成**，不等于屏幕收到了正确像素。
- 问题集中在 **`initDMA()` 之后** 的数据通路与 **TFT_eSPI 在 ESP32-S3 上的双 SPI 驱动架构**。

### 1.3 测试模式定义

`ScreenTest.cpp` 中 `SCREEN_TEST_MODE`：

| 值 | 名称 | 绘制方式 | 预期串口 |
|:--:|------|----------|----------|
| 0 | 普通 SPI 双色 | `fillScreen` | `frame … color=0x….` |
| 1 | DMA 双色 | `pushImageDMA` 16×16 分块 | 同上 + `dmaBusy=0` |
| 2 | 普通 SPI + MJPEG | `JPEGDraw` → `pushImage` | `Video opened…` / `video frame …` |
| 3 | DMA + MJPEG | `JPEGDraw` → `pushImageDMA` | 同上 |

---

## 2. 架构与数据流（理解问题的基础）

### 2.1 正常 SPI 路径（Mode 0 ✅）

```mermaid
flowchart LR
    A[ScreenTest] --> B[TFT_eSPI]
    B --> C[寄存器直写 SPI<br/>HSPI / SPI3]
    C --> D[ST7789<br/>MOSI 42 / SCLK 41 / DC 40]
    D --> E[屏幕显示正常]
```

### 2.2 DMA 路径（Mode 1 ⚠️ 待完全验证）

TFT_eSPI 在 ESP32-S3 上采用 **双驱动共用同一 SPI 主机**：

```mermaid
flowchart TB
    subgraph App["应用层 ScreenTest"]
        M1[Mode 1: 16×16 pushImageDMA]
    end

    subgraph TFT["TFT_eSPI"]
        CMD[setAddrWindow / fillScreen<br/>寄存器级 SPI]
        DMA[pushImageDMA / pushPixelsDMA<br/>ESP-IDF spi_device + DMA]
    end

    subgraph HW["硬件 SPI3 (HSPI)"]
        BUS[同一 MOSI / SCLK 总线]
    end

    M1 --> CMD
    M1 --> DMA
    CMD --> BUS
    DMA --> BUS
    BUS --> LCD[ST7789]
```

**风险点**：`initDMA()` 调用 `spi_bus_initialize()` 后，**命令（窗口地址）** 与 **像素（DMA）** 由两套机制发送，若总线状态不同步，会出现「软件认为发送成功、屏幕无正确画面」。

### 2.3 整屏一次 DMA 为何会触发「假 DMA」

库内 `pushImageDMA` / `pushPixelsDMA` 在像素数 **> 0x4000（16384）** 时会回退到阻塞 `pushPixels`：

```text
240 × 240 = 57600 像素  →  远大于 16384
         ↓
大部分像素走阻塞 SPI，仅末尾一段走 DMA  →  两套驱动混用  →  花屏 / 黑屏
```

```mermaid
flowchart TD
    A["pushImageDMA(0,0,240,240)"] --> B{"w×h > 16384 ?"}
    B -->|是| C["循环 pushPixels 阻塞 SPI"]
    C --> D["仅剩余 ≤16384 像素走 DMA"]
    B -->|否| E["纯 DMA 一次发送"]
    D --> F["花屏 / 黑屏风险"]
    E --> G["相对安全"]
```

**验证结论**：整屏或 32×32 分块（64 块/帧）均可能触发混用；**16×16（256 像素/块）** 与 Bodmer JPEG-DMA 示例一致，每块恒为纯 DMA。

---

## 3. 排查时间线与验证记录

### 3.1 总览表

| 序号 | 验证项 | 方法 | 结果 | 说明 |
|:--:|--------|------|:----:|------|
| V1 | 硬件与基础 SPI | Mode 0 红蓝切换 | ✅ | 排除引脚/驱动/旋转问题 |
| V2 | DMA 初始化是否成功 | `initDMA()` + 串口 | ✅ | 未触发 `ESP_ERROR_CHECK` 崩溃 |
| V3 | DMA 是否「卡死」 | 串口 `dmaBusy=` | ✅ 恒为 0 | 事务队列已排空 |
| V4 | 屏幕是否随 DMA 更新 | Mode 1 目视 | ❌ | 串口正常但屏不切换（用户确认） |
| V5 | `TFT_CS=10` 误配置 | 改为 `-1` | ✅ 已改 | 无 CS 脚时不应驱动 GPIO10 |
| V6 | 缺少 `startWrite/endWrite` | 官方 Flash_Jpg_DMA 对照 | ⚠️ 已多轮调整 | 曾每帧 endWrite；现改为 setup 一次 startWrite |
| V7 | 整屏 / 32×32 条带 DMA | 分析库内 0x4000 阈值 | ❌ 易混用阻塞 SPI | 改为 16×16 分块 |
| V8 | `dma_end_callback` 寄存器清法 | S3 社区 workaround | ⚠️ 已 patch | `SPI_DMA_CONF_REG(spi_host), 0b11` |
| V9 | FSPI vs HSPI | `USE_HSPI_PORT` | ⚠️ 已启用 | Mode 0 仍正常；S3 上 HSPI DMA 更常被推荐 |
| V10 | SPI 频率 | 40MHz → 27MHz | ⚠️ 已降 | 提高信号余量 |
| V11 | initDMA 后写屏是否仍有效 | Phase0 红 2s → initDMA → Phase1 绿 / Phase2 蓝 | ❌ **一直红色** | Phase0 红 OK；initDMA 后绿/蓝/循环均无效，屏保留最后一帧成功内容 |
| V12 | 独立测试固件 env | `esp32-s3-screentest` | ✅ 编译通过 | 避免与 `HoloCubic_AIO.cpp` 冲突 |

### 3.2 用户反馈摘要

```text
Mode 0：屏幕红蓝切换正常
Mode 1：串口持续 frame … color=0xF800/0x001F dmaBusy=0，屏幕不正常
        （曾描述为闪动花屏数次后黑屏）
Mode 1 V11（最新）：Phase 0 红色正常 → initDMA 之后屏幕一直保持红色
        → initDMA 之后所有写屏（fillScreen / pushImageDMA）均失效
        → 不是「颜色逻辑错误」，而是 initDMA 后 SPI 总线/外设状态被破坏
说明：用户曾口误将问题描述为 Mode 2；实际故障点为 Mode 1（DMA 红蓝屏）。
      Mode 2（普通 SPI + MJPEG）未纳入本次排查，相关日志改动已撤销。
```

### 3.3 诊断分支（四阶段自检）

```mermaid
flowchart TD
    START[烧录 esp32-s3-screentest Mode 1] --> P0{Phase 0<br/>是否全红 2s?}
    P0 -->|否| HW[硬件/编译/Mode0 对照]
    P0 -->|是| P1{Phase 1<br/>initDMA 后是否变绿?}
    P1 -->|是| P2{Phase 2<br/>DMA 是否变蓝?}
    P1 -->|否| SPI_BAD["initDMA 破坏寄存器 SPI<br/>（当前状态 ✅ 已确认）"]
    P2 -->|是| P3{Phase 3<br/>红蓝是否循环?}
    P2 -->|否| DMA_ONLY[仅 DMA 像素路径有问题]
    P3 -->|是| DONE[修复成功]
    P3 -->|否| LOOP_FAIL[循环刷帧仍无效]
    SPI_BAD --> PLAN[见 §7 解决方案计划]
```

---

## 4. 已修改文件清单

### 4.1 测试固件

| 文件 | 修改要点 |
|------|----------|
| `test/ScreenTest.cpp` | 精简为 4 模式；Mode 1 用 **16×16 `pushImageDMA` + 双缓冲**；**四阶段自检**（Phase0 红 → initDMA → Phase1 绿 → Phase2 蓝 → Phase3 循环）；setup 中 **startWrite 一次**；串口 `frame/color/dmaBusy` |
| `test/mjpeg_decoder.cpp` | `JPEGDraw` 在 DMA 模式下走 `pushImageDMA`；缓冲区扩至 2048 像素；仅 DMA 时 `dmaWait` |
| `test/README.md` | 补充 screentest 构建命令与 DMA 说明 |

### 4.2 TFT_eSPI 库（本地 `lib/`）

| 文件 | 修改要点 |
|------|----------|
| `lib/TFT_eSPI/Processors/TFT_eSPI_ESP32_S3.c` | ① `dma_end_callback` → `WRITE_PERI_REG(SPI_DMA_CONF_REG(spi_host), 0b11)`<br>② `dmaWait()` 后 `SPI_BUSY_CHECK` + `SET_BUS_WRITE_MODE`<br>③ **优先** `spi_bus_add_device`，失败再 `spi_bus_initialize`（避免重复 init 破坏寄存器 SPI）<br>④ initDMA 末尾清 DMA conf + 恢复 `SET_BUS_WRITE_MODE`<br>⑤ `queue_size` 1 → 3 |
| `lib/TFT_eSPI/User_Setups/Setup24_ST7789.h` | ① `TFT_CS` 10 → **-1**<br>② `#define ESP32_DMA`<br>③ `#define USE_HSPI_PORT`<br>④ `SPI_FREQUENCY` 40M → **27M** |

### 4.3 主固件（视频播放，与 DMA 相关）

| 文件 | 修改要点 |
|------|----------|
| `src/app/media_player/mjpeg_decoder.cpp` | `JPEGDraw` 支持 DMA；`dmaWait`；DMA 缓冲区 2048 像素；修复重复 `malloc` |

### 4.4 构建配置

| 文件 | 修改要点 |
|------|----------|
| `platformio.ini` | 新增 `[env:esp32-s3-screentest]`；screentest **去掉** `CONFIG_DISABLE_HAL_LOCKS`（避免 SPI 锁被禁用） |

---

## 5. 当前 ScreenTest 关键逻辑（Mode 1）

```mermaid
sequenceDiagram
    participant S as setup()
    participant T as TFT_eSPI
    participant L as ST7789

    S->>T: begin / setRotation(4) / DISPON
    S->>T: fillScreen(RED)
    Note over L: Phase 0：全红 2s（应与 Mode 0 一致）
    S->>T: initDMA()
    S->>T: fillScreen(GREEN)
    Note over L: Phase 1：应全绿 3s
    S->>T: startWrite()
    S->>T: 16×16 pushImageDMA(BLUE)
    Note over L: Phase 2：应全蓝 3s

    loop Phase 3 每 500ms
        S->>T: 16×16 pushImageDMA × N 块
        S->>T: dmaWait()
        Note over S: 串口 dma frame / color / dmaBusy
    end
```

**当前实测（V11）**：Phase 0 红色正常；initDMA 之后 Phase 1/2/3 屏幕均保持红色不变。

**构建与烧录：**

```powershell
platformio run -e esp32-s3-screentest -t upload
platformio device monitor -e esp32-s3-screentest
```

**主固件（不受影响时使用原 env）：**

```powershell
platformio run -e esp32-s3-devkitc-1 -t upload
```

---

## 6. 根因假设（按置信度排序）

| 优先级 | 假设 | 依据 |
|:--:|------|------|
| **P0（已确认）** | **`initDMA()` 之后所有写屏失效** | V11：Phase 0 红 OK，initDMA 后绿/蓝/循环均不变，屏保留最后一帧 |
| P1 | 像素数 >16384 触发库内 **阻塞 SPI 与 DMA 混用** | 阅读 `TFT_eSPI_ESP32_S3.c` 中 `while(len>0x4000)`；已用 16×16 规避，但 V11 表明问题更早 |
| P2 | `initDMA()` 后 **寄存器 SPI 与 spi_device 争用** 同一 SPI 主机 | Mode 0 无 initDMA 正常；S3 官方 setup 注明 DMA 支持有限 |
| P3 | **`dma_end_callback` 清寄存器方式** 在部分 core 上不正确 | [Issue #3759](https://github.com/Bodmer/TFT_eSPI/issues/3759) |
| P4 | FSPI 上 DMA 不稳定，需 **HSPI**（或反之，取决于 core 版本） | [Discussion #2233](https://github.com/Bodmer/TFT_eSPI/discussions/2233)；[Issue #3759](https://github.com/Bodmer/TFT_eSPI/issues/3759) |
| P5 | 每帧 `endWrite()` 破坏 SPI 会话 | Bodmer 示例在 setup 中 `startWrite()` 并保持 |

---

## 7. 后续解决方案计划

> **状态**：计划已列出，**暂未实施**。待确认后再按优先级逐项改动。  
> **触发条件**：V11 已确认 — Phase 0 红 OK，initDMA 后屏幕一直保持红色。

### 7.1 现象归纳

| 阶段 | 预期 | 实测 | 结论 |
|:--:|------|:--:|------|
| Phase 0 | 全红 2s | ✅ 红色 | `begin()` + 寄存器 SPI **正常**（与 Mode 0 一致） |
| Phase 1 | initDMA 后变绿 | ❌ 仍红 | `fillScreen` **失效** |
| Phase 2 | DMA 变蓝 | ❌ 仍红 | `pushImageDMA` **失效** |
| Phase 3 | 红蓝循环 | ❌ 仍红 | 循环刷帧未真正写到屏上 |

屏上保留的是 Phase 0 最后一帧成功内容。串口 `dmaBusy=0` 只表示 DMA 软件队列跑完，**不代表数据到达屏幕**。

### 7.2 方案 A：平台 / 总线配置 A/B 测试（优先，成本低）

Bodmer [Issue #3759](https://github.com/Bodmer/TFT_eSPI/issues/3759) 表明 **ESP32-S3 上 DMA 与 Arduino 核心版本强相关**：

| 平台包 (espressif32) | 典型 Arduino 核心 | 寄存器 SPI | DMA |
|---------------------|-------------------|-----------|-----|
| ~6.4.0（当前） | ~2.0.14 | HSPI 可用 | 易出问题 |
| ~6.7+ / 3.x | ~3.1.0+ | 默认 FSPI 可能崩 | DMA 相对可用 |

**计划步骤：**

1. **升级 `espressif32` 平台**（如 6.7+ 或 3.x），仅在 `esp32-s3-screentest` 环境先试，避免影响主固件。
2. **A/B 对比 `USE_HSPI_PORT`**（`Setup24_ST7789.h`）：
   - **配置 1**：保留 HSPI（当前，Mode 0 已验证 OK）
   - **配置 2**：去掉 HSPI，用默认 FSPI（新版核心上 DMA 更常被推荐）
3. 每组配置只跑 Mode 1 四阶段，记录「红 → 绿 → 蓝 → 循环」在哪一步断。

**预期**：若某组「平台 + 总线」下 Phase 1 能变绿，则根因是 **核心/总线兼容性**，而非硬件。

### 7.3 方案 B：initDMA 实现策略调整（中等成本）

当前已做「优先 `spi_bus_add_device`、避免重复 `spi_bus_initialize`」，V11 仍失败，说明 **仅 add_device 也可能破坏寄存器 SPI**。

**计划逐项试：**

| 序号 | 方向 | 说明 |
|:--:|------|------|
| B1 | **`dma_end_callback` 变体** | `0` vs `0b11`；`SPI_DMA_CONF_REG(spi_host)` vs `SPI_DMA_CH_AUTO` |
| B2 | **initDMA 后强制恢复寄存器 SPI** | 清 DMA conf + `SET_BUS_WRITE_MODE`（已部分做）；必要时 initDMA 后重新 `spi.begin(引脚)` |
| B3 | **DC 线回调** | 评估为 DMA 设备加 `pre_cb` / `dc_callback`（无 CS 脚时 DC 时序更敏感） |
| B4 | **回退到 Bodmer 原版 DMA 路径** | 去掉所有自定义 patch，只保留一个最小 workaround，排除「补丁叠加」干扰 |

### 7.4 方案 C：绘制架构调整（绕过 initDMA 破坏点）

若方案 A/B 仍无法在 initDMA 后恢复写屏：

| 序号 | 方向 | 说明 |
|:--:|------|------|
| C1 | **initDMA 放在 `begin()` 之前** | 验证「先 DMA 后寄存器 SPI」是否比当前顺序更稳 |
| C2 | **与 Flash_Jpg_DMA 完全对齐** | initDMA → loop 里 `fillScreen` + `startWrite` + 16×16 `pushImageDMA`；排除 setup 测试顺序干扰 |
| C3 | **纯 DMA 刷色（不用 fillScreen）** | 若 Phase 2 能变蓝而 Phase 1 不能，则专攻 `setAddrWindow`（寄存器 SPI 命令路径） |

### 7.5 方案 D：不依赖 TFT_eSPI DMA（保底 / 产品化）

`Setup70b_ESP32_S3_ILI9341.h` 已注明：**「SPI DMA with ESP32 S3 is not currently supported」**。

| 序号 | 方向 | 说明 |
|:--:|------|------|
| D1 | **阻塞 SPI 路径** | Mode 0 `fillScreen` / `pushImage` 做 UI 与简单刷色（已验证可用） |
| D2 | **MJPEG Mode 2 不动** | 继续普通 SPI 分块解码播放 |
| D3 | **换库或自管 DMA** | LovyanGFX；ESP-IDF `esp_lcd` + SPI DMA；PSRAM 全帧缓冲 + 单次传输 |
| D4 | **接受无 DMA** | 在 S3 + ST7789 + 当前库组合下，产品侧暂不启用 DMA |

### 7.6 建议执行顺序

```mermaid
flowchart LR
    A["方案 A<br/>平台 + HSPI/FSPI A/B"] --> B["方案 C.3<br/>区分 setAddrWindow vs DMA 数据"]
    B --> C["方案 B<br/>initDMA / callback 微调"]
    C --> D["方案 D<br/>无 DMA 或换库"]
```

```text
1. 方案 A（平台升级 + HSPI/FSPI A/B）     ← 优先，改动小、信息量大
2. 方案 C.3（确认是 setAddrWindow 还是 DMA 数据路径）
3. 方案 B（initDMA / callback 微调）
4. 方案 D（接受无 DMA 或换库）            ← 若 A + B 均失败
```

### 7.7 实施前待确认

- [ ] 串口是否按顺序打印：`Phase 0` → `DMA initialized` → `Phase 1` → `Phase 2` → `Phase 3` → `dma frame …`
- [ ] 若串口正常、屏一直红 → 确认写屏失败（与 V11 一致）
- [ ] 若串口卡在 `DMA initialized` 之前 → 可能是 initDMA 崩溃/挂起，排查方向不同

### 7.8 决策记录模板（实施时填写）

| 日期 | 尝试项 | 平台版本 | HSPI | 结果 Phase0/1/2/3 | 备注 |
|------|--------|----------|:----:|:-----------------:|------|
| 2026-08-24 | V11 基线 | espressif32@~6.4.0 | 开 | 红 / 红 / 红 / 红 | 当前状态 |
| | | | | | |

---

## 8. 参考资料与链接

### 8.1 官方 / 上游库

| 资源 | 链接 |
|------|------|
| TFT_eSPI 仓库 | https://github.com/Bodmer/TFT_eSPI |
| ESP32-S3 DMA 实现源码 | https://github.com/Bodmer/TFT_eSPI/blob/master/Processors/TFT_eSPI_ESP32_S3.c |
| Flash_Jpg_DMA 示例（16×16 + startWrite） | https://github.com/Bodmer/TFT_eSPI/tree/master/examples/DMA%20test/Flash_Jpg_DMA |
| Bouncy_Circles DMA 示例 | https://github.com/Bodmer/TFT_eSPI/tree/master/examples/DMA%20test/Bouncy_Circles |
| Setup70b（S3 说明：DMA 未正式支持） | `lib/TFT_eSPI/User_Setups/Setup70b_ESP32_S3_ILI9341.h` |

### 8.2 GitHub Issues / Discussions

| 主题 | 链接 |
|------|------|
| ESP32-S3 DMA 仅首帧 / callback workaround | https://github.com/Bodmer/TFT_eSPI/issues/3759 |
| ESP32-S3 DMA 讨论（HSPI、MISO、0b11） | https://github.com/Bodmer/TFT_eSPI/discussions/2233 |
| DMA 首帧后停止更新 | https://github.com/Bodmer/TFT_eSPI/issues/3367 |
| ESP32-S3 HSPI 端口问题 | https://github.com/Bodmer/TFT_eSPI/issues/3759 |

### 8.3 社区 / 文档

| 资源 | 链接 |
|------|------|
| PlatformIO + TFT_eSPI + ESP32-S3 | https://community.platformio.org/t/esp32-s3-wroom-tft-espi-issue/46871 |
| ESP-IDF SPI Master（DMA） | https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/spi_master.html |
| ESP32 内存与 DMA 能力 | https://docs.espressif.com/projects/esp-idf/zh_CN/stable/esp32/api-reference/system/mem_alloc.html |

### 8.4 本项目内文档

| 文件 | 说明 |
|------|------|
| [README.md](../README.md) | 项目概览与视频数据流 |
| [test/README.md](./README.md) | ScreenTest 模式与 ffmpeg 说明 |
| [项目结构参考文件.md](../项目结构参考文件.md) | HoloCubic 原项目说明 |

---

## 9. 附录：引脚与平台配置快照

### 9.1 ST7789（Setup24_ST7789.h）

```text
TFT_MOSI  = 42
TFT_SCLK  = 41
TFT_MISO  = 13
TFT_DC    = 40
TFT_RST   = 45
TFT_CS    = -1   （无 CS 脚，永久选中）
TFT_BL    = 46
SPI       = 27 MHz, USE_HSPI_PORT, ESP32_DMA
```

### 9.2 平台（platformio.ini 摘要）

```text
platform  = espressif32@~6.4.0   → Arduino ESP32 2.0.11
board     = esp32-s3-devkitc-1
PSRAM     = OPI
测试 env  = esp32-s3-screentest（仅编译 test/）
```

### 9.3 串口日志样例（Mode 1，V11 基线）

```text
ScreenTest started
Test mode: 1
Phase 0: RED 2s (pre-DMA, should match Mode 0)
DMA initialized
Phase 1: fillScreen(GREEN) 3s (register SPI after initDMA)
Phase 2: pushImageDMA(BLUE) 3s
Phase 3: DMA red/blue loop
dma frame 1 color=0xF800 dmaBusy=0
dma frame 2 color=0x001F dmaBusy=0
...
```

> **注意**：`dmaBusy=0` 只表示 DMA 队列空闲；**必须结合屏幕目视** 与 **四阶段自检** 一起判断。V11 基线下串口可能正常但屏保持 Phase 0 红色。

---

## 10. 变更记录（Changelog）

| 日期 | 内容 |
|------|------|
| 2026-08-23 | 初版 ScreenTest 四模式；发现 DMA 花屏；`TFT_CS=-1` |
| 2026-08-23 | patch `dma_end_callback`；补充 startWrite/dmaWait |
| 2026-08-23 | 整屏/条带 DMA → 发现 0x4000 阈值问题 |
| 2026-08-23 | 新增 `esp32-s3-screentest` env；HSPI + 27MHz |
| 2026-08-24 | 16×16 分块 + 总线 acquire/release；绿屏自检；本文档 |
| 2026-08-24 | V11：Phase0 红 OK，initDMA 后一直红；四阶段自检；跳过重复 spi_bus_initialize |
| 2026-08-24 | §7 后续解决方案计划（A/B/C/D，暂未实施） |

---

*文档维护：请在每次 DMA 相关改动后更新 §3 验证表、§4 文件清单、§7 决策记录与 §10 变更记录。*
