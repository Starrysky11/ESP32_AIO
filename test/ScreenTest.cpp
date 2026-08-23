#include <Arduino.h>
#include <TFT_eSPI.h>

#include "common.h"
#include "docoder.h"

// Select one test:
// 0 = normal SPI + red/blue screen
// 1 = SPI DMA + red/blue screen
// 2 = normal SPI + MJPEG video
// 3 = SPI DMA + MJPEG video
#define SCREEN_TEST_MODE 2

#define SCREEN_TEST_NORMAL_COLOR 0
#define SCREEN_TEST_DMA_COLOR 1
#define SCREEN_TEST_NORMAL_VIDEO 2
#define SCREEN_TEST_DMA_VIDEO 3

#define TEST_BLOCK_SIZE 32
#define TEST_BLOCK_PIXELS (TEST_BLOCK_SIZE * TEST_BLOCK_SIZE)
#define TEST_BLOCK_BYTES (TEST_BLOCK_PIXELS * sizeof(uint16_t))
#define TEST_VIDEO_PATH "/movie/dayByDay.mjpeg"

TFT_eSPI *tft = new TFT_eSPI(SCREEN_HOR_RES, SCREEN_VER_RES);
SdCard tf;

static uint16_t colorBlock[TEST_BLOCK_PIXELS];
static uint16_t *dmaBuffer = nullptr;
static uint16_t currentColor = TFT_RED;
static uint32_t lastColorFrameMillis = 0;

static File videoFile;
static PlayDocoderBase *videoDecoder = nullptr;

// 判断当前测试是否使用 SPI DMA 传输像素。
static bool isDmaTest()
{
  return SCREEN_TEST_MODE == SCREEN_TEST_DMA_COLOR ||
         SCREEN_TEST_MODE == SCREEN_TEST_DMA_VIDEO;
}

// 判断当前测试是否播放 SD 卡中的 MJPEG 视频。
static bool isVideoTest()
{
  return SCREEN_TEST_MODE == SCREEN_TEST_NORMAL_VIDEO ||
         SCREEN_TEST_MODE == SCREEN_TEST_DMA_VIDEO;
}

// 创建 DMA 可访问的像素缓冲区，并初始化 TFT_eSPI 的 DMA 通道。
static void initializeDma()
{
  // 申请一个 32x32 RGB565 块的 DMA 缓冲区。
  dmaBuffer = (uint16_t *)heap_caps_malloc(
      TEST_BLOCK_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
  if (dmaBuffer == nullptr) {
    Serial.println("DMA buffer allocation failed");
    while (true) {
      delay(1000);
    }
  }

  // 初始化 TFT_eSPI 使用的 SPI DMA 设备；false 表示不由 DMA 控制 CS。
  if (!tft->initDMA(false)) {
    Serial.println("TFT DMA initialization failed");
    while (true) {
      delay(1000);
    }
  }
}

// 将整屏划分为 32x32 块，并用当前颜色逐块刷新。
static void drawColorFrame()
{
  // 填充待发送的 RGB565 颜色块。
  for (uint32_t index = 0; index < TEST_BLOCK_PIXELS; ++index) {
    colorBlock[index] = currentColor;
  }

  for (int16_t y = 0; y < SCREEN_VER_RES; y += TEST_BLOCK_SIZE) {
    for (int16_t x = 0; x < SCREEN_HOR_RES; x += TEST_BLOCK_SIZE) {
      const uint16_t width =
          (x + TEST_BLOCK_SIZE <= SCREEN_HOR_RES) ?
              TEST_BLOCK_SIZE : SCREEN_HOR_RES - x;
      const uint16_t height =
          (y + TEST_BLOCK_SIZE <= SCREEN_VER_RES) ?
              TEST_BLOCK_SIZE : SCREEN_VER_RES - y;

      // DMA 路径复制到 DMA 缓冲区后异步发送，再等待传输完成。
      if (isDmaTest()) {
        tft->pushImageDMA(x, y, width, height, colorBlock, dmaBuffer);
        tft->dmaWait();
      } else {
        // 普通 SPI 路径同步发送当前图像块。
        tft->pushImage(x, y, width, height, colorBlock);
      }
    }
  }
}

// 初始化 SD 卡并打开固定的视频文件。
static void startVideo()
{
  // 挂载 SD 卡文件系统。
  tf.init();
  // 打开 SD 卡中的 MJPEG 视频文件。
  videoFile = tf.open(TEST_VIDEO_PATH);
  if (!videoFile) {
    Serial.print("Failed to open video: ");
    Serial.println(TEST_VIDEO_PATH);
    return;
  }

  // 根据当前测试模式创建普通或 DMA 视频解码器。
  videoDecoder = new MjpegPlayDocoder(&videoFile, isDmaTest());
}

// 播放一帧视频；文件结束后释放并重新开始播放。
static void playVideoFrame()
{
  if (videoDecoder == nullptr || !videoFile) {
    return;
  }

  // 文件仍有数据时，解码并渲染下一帧。
  if (videoFile.available()) {
    videoDecoder->video_play_screen();
    return;
  }

  // 文件结束时释放当前解码器和文件句柄。
  delete videoDecoder;
  videoDecoder = nullptr;
  videoFile.close();
  startVideo();
}

void setup()
{
  // 初始化串口，用于输出测试状态和错误信息。
  Serial.begin(115200);
  Serial.println("ScreenTest started");
  Serial.print("Test mode: ");
  Serial.println(SCREEN_TEST_MODE);

  // 初始化 SPI、GPIO、ST7789 控制器和背光。
  tft->begin();
  tft->init();
  // 设置屏幕方向。
  tft->setRotation(4);
  // 设置 RGB565 字节交换方式。
  tft->setSwapBytes(true);
  // 清空屏幕，确认显示控制器已经正常工作。
  tft->fillScreen(TFT_BLACK);

  // 只有 DMA 测试模式才初始化 DMA 资源。
  if (isDmaTest()) {
    initializeDma();
  }

  // 只有视频测试模式才初始化 SD 卡和视频解码器。
  if (isVideoTest()) {
    startVideo();
  }
}

void loop()
{
  // 视频模式每次循环处理一帧。
  if (isVideoTest()) {
    playVideoFrame();
    return;
  }

  // 双色模式每 500 ms 刷新一次整屏颜色。
  if (millis() - lastColorFrameMillis >= 500) {
    lastColorFrameMillis = millis();
    drawColorFrame();
    currentColor = (currentColor == TFT_RED) ? TFT_BLUE : TFT_RED;
    Serial.println("color frame drawn");
  }
}
