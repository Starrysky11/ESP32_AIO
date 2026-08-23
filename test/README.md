### 关于内存分配
如有错误请参考 https://docs.espressif.com/projects/esp-idf/zh_CN/release-v4.1/api-reference/system/index.html

### ScreenTest 测试模式

完整排查过程、验证记录与修改清单见：**[TFT_DMA_ESP32S3_调试回溯.md](./TFT_DMA_ESP32S3_调试回溯.md)**

`ScreenTest.cpp` 通过 `SCREEN_TEST_MODE` 选择测试：

| 值 | 测试内容 |
| ---: | --- |
| `0` | 普通 SPI 初始化 + 红蓝双色切换 |
| `1` | DMA 初始化 + 红蓝双色切换 |
| `2` | 普通 SPI 初始化 + MJPEG 视频 |
| `3` | DMA 初始化 + MJPEG 视频 |

视频测试需要将 `dayByDay.mjpeg` 放在 SD 卡根目录的 `movie/` 文件夹中，并确认 `platformio.ini` 中的串口配置正确。

### 构建与上传 ScreenTest

ScreenTest 与主固件 `src/HoloCubic_AIO.cpp` 不能同时编译，请使用独立 env：

```powershell
platformio run -e esp32-s3-screentest -t upload
platformio device monitor -e esp32-s3-screentest
```

### DMA 相关修复（ESP32-S3）

- `TFT_eSPI` 的 `dma_end_callback` 已针对 S3 打补丁（`SPI_DMA_CONF_REG` 清寄存器方式）。
- DMA 绘制需在 `startWrite()` / `endWrite()` 之间调用，帧末需 `dmaWait()`。
- 测试固件使用双缓冲 DMA 像素块；视频解码路径 `JPEGDraw` 在 DMA 模式下走 `pushImageDMA`。

### ffmpeg视频转换
使用pyinstaller打包程序`pyinstaller -F video_player_tool.py`

ffmpeg -i butterfly.mp4 -vf scale=240:240 input_output.mp4

ffmpeg -i input_output.mp4 -vf "fps=9,scale=-1:240:flags=lanczos,crop=240:in_h:(in_w-240)/2:0" -c:v rawvideo -pix_fmt rgb565be 240_9fps.rgb

ffmpeg -i butterfly.mp4 -vf scale=180:180 input_output.mp4

ffmpeg -i input_output.mp4 -vf "fps=9,scale=-1:180:flags=lanczos,crop=180:in_h:(in_w-180)/2:0" -c:v rawvideo -pix_fmt rgb565be 180_9fps.rgb