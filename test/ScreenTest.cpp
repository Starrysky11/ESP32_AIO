#include <Arduino.h>
#include <TFT_eSPI.h>

#include "common.h"
#include "docoder.h"

// Select one test:
// 0 = normal SPI + red/blue screen
// 1 = SPI DMA + red/blue screen
// 2 = normal SPI + MJPEG video
// 3 = SPI DMA + MJPEG video
#define SCREEN_TEST_MODE 1

#define SCREEN_TEST_NORMAL_COLOR 0
#define SCREEN_TEST_DMA_COLOR 1
#define SCREEN_TEST_NORMAL_VIDEO 2
#define SCREEN_TEST_DMA_VIDEO 3

// Bodmer JPEG-DMA examples use 16x16 MCU tiles (256 pixels, always pure DMA).
#define TILE_SIZE 16
#define TILE_PIXELS (TILE_SIZE * TILE_SIZE)
#define TILE_BYTES (TILE_PIXELS * sizeof(uint16_t))
#define TEST_VIDEO_PATH "/movie/dayByDay.mjpeg"

TFT_eSPI *tft = new TFT_eSPI(SCREEN_HOR_RES, SCREEN_VER_RES);
SdCard tf;

static uint16_t tilePixels[TILE_PIXELS];
static uint16_t *dmaTileBuf[2] = {nullptr, nullptr};
static bool dmaTileSel = false;
static uint16_t currentColor = TFT_RED;
static uint32_t lastColorFrameMillis = 0;
static uint32_t frameCounter = 0;

static File videoFile;
static PlayDocoderBase *videoDecoder = nullptr;

static bool isDmaTest()
{
  return SCREEN_TEST_MODE == SCREEN_TEST_DMA_COLOR ||
         SCREEN_TEST_MODE == SCREEN_TEST_DMA_VIDEO;
}

static bool isVideoTest()
{
  return SCREEN_TEST_MODE == SCREEN_TEST_NORMAL_VIDEO ||
         SCREEN_TEST_MODE == SCREEN_TEST_DMA_VIDEO;
}

static void initBacklight()
{
  ledcSetup(LCD_BL_PWM_CHANNEL, 5000, 8);
  ledcAttachPin(LCD_BL_PIN, LCD_BL_PWM_CHANNEL);
  ledcWrite(LCD_BL_PWM_CHANNEL, 255);
}

static void setBacklight(uint8_t percent)
{
  const float duty = 1.0f - constrain(percent, 0, 100) / 100.0f;
  ledcWrite(LCD_BL_PWM_CHANNEL, (int)(duty * 255));
}

static void initializeDma()
{
  for (uint8_t i = 0; i < 2; ++i) {
    dmaTileBuf[i] = (uint16_t *)heap_caps_malloc(
        TILE_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (dmaTileBuf[i] == nullptr) {
      Serial.println("DMA tile buffer allocation failed");
      while (true) {
        delay(1000);
      }
    }
  }

  if (!tft->initDMA(false)) {
    Serial.println("TFT DMA initialization failed");
    while (true) {
      delay(1000);
    }
  }

  Serial.println("DMA initialized");
}

static void fillTilePixels(uint16_t color)
{
  for (uint32_t i = 0; i < TILE_PIXELS; ++i) {
    tilePixels[i] = color;
  }
}

// Same pattern as TFT_eSPI Flash_Jpg_DMA: 16x16 tiles + pushImageDMA + startWrite.
static void drawColorFrameDma()
{
  fillTilePixels(currentColor);

  for (int16_t y = 0; y < SCREEN_VER_RES; y += TILE_SIZE) {
    for (int16_t x = 0; x < SCREEN_HOR_RES; x += TILE_SIZE) {
      const int16_t width =
          (x + TILE_SIZE <= SCREEN_HOR_RES) ? TILE_SIZE : SCREEN_HOR_RES - x;
      const int16_t height =
          (y + TILE_SIZE <= SCREEN_VER_RES) ? TILE_SIZE : SCREEN_VER_RES - y;
      uint16_t *copyBuf = dmaTileBuf[dmaTileSel];

      dmaTileSel = !dmaTileSel;
      tft->pushImageDMA(x, y, width, height, tilePixels, copyBuf);
    }
  }

  tft->dmaWait();
}

static void drawColorFrame()
{
  if (isDmaTest()) {
    drawColorFrameDma();
    return;
  }

  tft->fillScreen(currentColor);
}

static void startVideo()
{
  tf.init();

  videoFile = tf.open(TEST_VIDEO_PATH);
  if (!videoFile) {
    Serial.print("Failed to open video: ");
    Serial.println(TEST_VIDEO_PATH);
    return;
  }

  videoDecoder = new MjpegPlayDocoder(&videoFile, isDmaTest());
}

static void playVideoFrame()
{
  if (videoDecoder == nullptr || !videoFile) {
    return;
  }

  if (videoFile.available()) {
    videoDecoder->video_play_screen();
    return;
  }

  delete videoDecoder;
  videoDecoder = nullptr;
  videoFile.close();
  startVideo();
}

void setup()
{
  Serial.begin(115200);
  delay(500);
  Serial.println("ScreenTest started");
  Serial.print("Test mode: ");
  Serial.println(SCREEN_TEST_MODE);

  initBacklight();

  tft->begin();
  tft->setRotation(4);
  tft->setSwapBytes(true);
  tft->writecommand(ST7789_DISPON);

  // Visible pre-DMA check (same path as Mode 0). If this is black, SPI init failed.
  tft->fillScreen(TFT_RED);
  Serial.println("Phase 0: RED 2s (pre-DMA, should match Mode 0)");
  delay(2000);

  if (isDmaTest()) {
    initializeDma();

    Serial.println("Phase 1: fillScreen(GREEN) 3s (register SPI after initDMA)");
    tft->fillScreen(TFT_GREEN);
    delay(3000);

    tft->startWrite();
    Serial.println("Phase 2: pushImageDMA(BLUE) 3s");
    currentColor = TFT_BLUE;
    drawColorFrameDma();
    delay(3000);
    Serial.println("Phase 3: DMA red/blue loop");
  }

  setBacklight(80);

  if (isVideoTest()) {
    startVideo();
  }
}

void loop()
{
  if (isVideoTest()) {
    playVideoFrame();
    return;
  }

  if (millis() - lastColorFrameMillis >= 500) {
    lastColorFrameMillis = millis();
    drawColorFrame();
    currentColor = (currentColor == TFT_RED) ? TFT_BLUE : TFT_RED;
    ++frameCounter;

    Serial.printf("dma2 frame %lu color=0x%04X dmaBusy=%d\n",
                  (unsigned long)frameCounter,
                  currentColor,
                  tft->dmaBusy() ? 1 : 0);
  }
}
