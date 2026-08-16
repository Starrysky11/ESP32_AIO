# ESP32_AIO

本仓库为 HoloCubic / 透明小电视 的 All-in-One 固件工程（第三方 AIO 固件）。

简要说明：
- 项目基于 PlatformIO + Arduino for ESP32 开发，目标设备为 ESP32-S3 开发板（见 [platformio.ini](platformio.ini) 中的 env）。
- 功能包含网页配置、相册、视频播放、投屏、天气/时钟、2048、BiliBili 演示、心跳/纪念日等多个 APP（详见项目文档与 `lib/` 中的第三方库）。

项目结构（重要目录）：
- `src/`：主程序源码与各 APP 源码。
- `lib/`：第三方库与本地修改的库（例如 LVGL、TFT_eSPI、JPEGDEC 等）。
- `test/`：测试/示例 sketch（通过 `platformio test` 构建并可上传到设备运行）。
- `include/`：全局头文件。
- `.pio/`, `build/`：构建产物（本地生成，通常不提交）。
- `platformio.ini`：PlatformIO 构建配置与各 env 设置（请根据设备调整 `upload_port`）。

主要特性概览：
- 多应用集成：天气、时钟、相册、视频、投屏、特效动画、PC 资源监控等。
- Web 界面：用于配网、上传文件到 SD 卡、设置应用参数与自启动项。
- 低耦合模块化架构，便于增加/移除 APP（可通过 `src/app/app_conf.h` 的宏屏蔽不需的 APP）。

## 视频播放数据流

```mermaid
flowchart TD
    A["用户操作 / 入口 APP"] --> B["media_player.cpp"]
    B --> C{"查找 movie/ 目录下视频文件"}
    C --> D["打开 SD 卡文件"]
    D --> E{"扩展名判断"}

    E -->|".mjpeg / .MJPEG"| F["MjpegPlayDocoder"]
    E -->|".rgb / .RGB"| G["RgbPlayDocoder"]

    F --> H["readJpegFromFile"]
    H --> I["持续从 SD 卡读取字节流"]
    I --> J["扫描 JPEG 结束标记 0xFF 0xD9"]
    J --> K["截取一帧 JPEG"]
    K --> L["JPEGDEC.decode"]
    L --> M["JPEGDraw callback"]
    M --> N["tft pushImage / pushImageDMA"]
    N --> O["屏幕显示一帧"]

    G --> P["RGB565 解码路径"]
    P --> Q["按像素/颜色格式输出到 TFT"]

    O --> R{"文件是否播放完"}
    R -->|"否"| H
    R -->|"是"| S["释放解码器 / 闭合文件"]
    S --> T["切换下一段视频 / 循环播放"]

    U["手势操作: 左右切换/退出"] --> B
    V["CPU 频率控制/功耗控制"] --> B
```

说明：
- 入口在 `media_player.cpp` 中，负责定位 `movie/` 下的视频文件并创建对应的解码器。
- MJPEG 方案会将流拆成一帧一帧 JPEG，再由 `JPEGDEC` 解码并送入 TFT 屏幕显示。
- 该实现适合 ESP32 的资源受限环境，并结合 DMA 加速提升刷新效率。

快速开始 — 构建与刷写
- 本地仅构建（不上传）：
```powershell
platformio run -e esp32-s3-devkitc-1
```
- 构建并上传（测试或刷机，会尝试使用 `upload_port` 指定的串口）：
```powershell
platformio test -e esp32-s3-devkitc-1
```
或使用上传命令（若只是固件上传）：
```powershell
platformio run -e esp32-s3-devkitc-1 -t upload
```

重要注意事项
- 请在 `platformio.ini` 中将 `upload_port` 设置为你机器上的正确 COM 端口，或移除该字段以让 PlatformIO 自动检测。详见：`platformio.ini`。
- 某些第三方库（如 LVGL、Wire）可能产生编译警告，通常不影响运行，但建议按源码注释修复类型不匹配或重载二义性（可在本地修改对应 `lib/` 下源码）。
- 大量资源（图片/视频）需放入 SD 卡（`image/`, `movie/` 等目录），或者通过 Web 上传功能写入 SD 卡根目录。

参考与文档
- 更详细的项目介绍与使用说明请参阅项目内的 `项目结构参考文件.md`，其中包含 APP 说明、刷机工具、注意事项与第三方资源链接。

