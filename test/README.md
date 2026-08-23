### 关于内存分配
如有错误请参考 https://docs.espressif.com/projects/esp-idf/zh_CN/release-v4.1/api-reference/system/index.html

### ScreenTest 测试模式

`ScreenTest.cpp` 通过 `SCREEN_TEST_MODE` 选择测试：

| 值 | 测试内容 |
| ---: | --- |
| `0` | 普通 SPI 初始化 + 红蓝双色切换 |
| `1` | DMA 初始化 + 红蓝双色切换 |
| `2` | 普通 SPI 初始化 + MJPEG 视频 |
| `3` | DMA 初始化 + MJPEG 视频 |

视频测试需要将 `dayByDay.mjpeg` 放在 SD 卡根目录的 `movie/` 文件夹中，并确认 `platformio.ini` 中的串口配置正确。

### ffmpeg视频转换
使用pyinstaller打包程序`pyinstaller -F video_player_tool.py`

ffmpeg -i butterfly.mp4 -vf scale=240:240 input_output.mp4

ffmpeg -i input_output.mp4 -vf "fps=9,scale=-1:240:flags=lanczos,crop=240:in_h:(in_w-240)/2:0" -c:v rawvideo -pix_fmt rgb565be 240_9fps.rgb

ffmpeg -i butterfly.mp4 -vf scale=180:180 input_output.mp4

ffmpeg -i input_output.mp4 -vf "fps=9,scale=-1:180:flags=lanczos,crop=180:in_h:(in_w-180)/2:0" -c:v rawvideo -pix_fmt rgb565be 180_9fps.rgb