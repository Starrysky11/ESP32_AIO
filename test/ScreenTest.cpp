#include <Arduino.h>

/*  
 Test the tft->print() viz embedded tft->write() function

 This sketch used font 2, 4, 7

 Make sure all the display driver and pin connections are correct by
 editing the User_Setup.h file in the TFT_eSPI library folder.

 #########################################################################
 ###### DON'T FORGET TO UPDATE THE User_Setup.h FILE IN THE LIBRARY ######
 #########################################################################
 */


#include <TFT_eSPI.h> // Graphics and font library for ILI9341 driver chip
#include "lv_port_indev.h"
#include "lv_port_fs.h"
#include "sd_card.h"
// #include "../src/sys/app_controller.h"
// #include "../src/app/app_conf.h"
#include <esp32-hal.h>
#include <esp32-hal-timer.h>

#include <SPI.h>
#include <SPIFFS.h>
#include "common.h"

#include "docoder.h"
#include "panda.h"
#include "catTest.h"  //引入gif生成的.h文件
#include <TJpg_Decoder.h>
#include "JPEGDEC.h"
#define TFT_GREY 0x5AEB // New colour
// #define TFT_MISO -1
// #define TFT_MOSI 23
// #define TFT_SCLK 18
// #define TFT_CS -1 // Not connected
// #define TFT_DC 2
// #define TFT_RST 4 // Connect reset to ensure display initialises
uint16_t *m_TestDmaBuffer[2];
#define DMA_BUFFER_SIZE 1024 // (16*16*2)
#ifdef USE_DMA
  uint16_t  dmaBuffer1[32*32]; // Toggle buffer for 16*16 MCU block, 512bytes
  uint16_t  dmaBuffer2[32*32]; // Toggle buffer for 16*16 MCU block, 512bytes
  uint16_t* dmaBufferPtr = dmaBuffer1;
  bool dmaBufferSel = 0;
#endif

TFT_eSPI *tft = new TFT_eSPI(SCREEN_HOR_RES, SCREEN_VER_RES);
SdCard tf; // SD卡
File tf_sd_file; // 从SD卡打开的文件
PlayDocoderBase *player_docoder; // 解码
int8_t getPinName(int8_t pin);
void printProcessorName(void);
setup_t user; // The library defines the type "setup_t" as a struct
              // Calling tft->getSetup(user) populates it with the settings

//动画更新时间记录
int Amimate_reflash_Time = 0;
int Animate_key = -1; //初始化图标显示帧数

//从动图数组里面获取一帧图像数据
void imgAnim(const uint8_t **Animate_value, uint32_t *Animate_size){
    Animate_key++;
    *Animate_value = catTest[Animate_key];
    *Animate_size = catTest_size[Animate_key];
    if (Animate_key >= (sizeof(catTest)/sizeof(catTest[0])-1))  //gif动图帧数
            Animate_key = -1;
}

// TFT屏幕输出函数
bool tft_outputNormal(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap){
    if (y >= tft->height())
        return 0;
    tft->pushImage(x, y, w, h, bitmap);
    return 1;
}

// This next function will be called during decoding of the jpeg file to render each
// 16x16 or 8x8 image tile (Minimum Coding Unit) to the TFT.
bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap)
{
   // Stop further decoding as image is running off bottom of screen
  if ( y >= tft->height() ) return 0;

  // STM32F767 processor takes 43ms just to decode (and not draw) jpeg (-Os compile option)
  // Total time to decode and also draw to TFT:
  // SPI 54MHz=71ms, with DMA 50ms, 71-43 = 28ms spent drawing, so DMA is complete before next MCU block is ready
  // Apparent performance benefit of DMA = 71/50 = 42%, 50 - 43 = 7ms lost elsewhere
  // SPI 27MHz=95ms, with DMA 52ms. 95-43 = 52ms spent drawing, so DMA is *just* complete before next MCU block is ready!
  // Apparent performance benefit of DMA = 95/52 = 83%, 52 - 43 = 9ms lost elsewhere
#ifdef USE_DMA
  // Double buffering is used, the bitmap is copied to the buffer by pushImageDMA() the
  // bitmap can then be updated by the jpeg decoder while DMA is in progress
  // if (dmaBufferSel) dmaBufferPtr = dmaBuffer2;
  // else dmaBufferPtr = dmaBuffer1;
  if (dmaBufferSel) dmaBufferPtr = m_TestDmaBuffer[1];
  else dmaBufferPtr = m_TestDmaBuffer[0];
  
  
  dmaBufferSel = !dmaBufferSel; // Toggle buffer selection
  //  pushImageDMA() will clip the image block at screen boundaries before initiating DMA
  tft->pushImageDMA(x, y, w, h, bitmap, dmaBufferPtr); // Initiate DMA - blocking only if last DMA is not complete
  // The DMA transfer of image block to the TFT is now in progress...
  // Serial.println("\n\n DMA in progress...!\n");
  // Serial.print("Width = "); Serial.print(w); Serial.print(", height = "); Serial.println(h);
#else
  // Non-DMA blocking alternative
  tft->pushImage(x, y, w, h, bitmap);  // Blocking, so only returns when image block is drawn
#endif
  // Return 1 to decode next block.
  return 1;
}
bool tft_output2(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap){
    if (y >= tft->height())
        return 0;
    tft->pushImage(x, y, w, h, bitmap);
    return 1;
}
void setup(){
  m_TestDmaBuffer[0] = (uint16_t  *)heap_caps_malloc(DMA_BUFFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_32BIT);
  m_TestDmaBuffer[1] = (uint16_t  *)heap_caps_malloc(DMA_BUFFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_32BIT);
  Serial.begin(115200);
  Serial.println("\n\n Testing TJpg_Decoder library");
  // Initialise the TFT
  tft->begin();
#ifdef USE_DMA
  tft->initDMA(); // To use SPI DMA you must call initDMA() to setup the DMA engine
#else
  tft->init();
#endif
  TJpgDec.setJpgScale(1);
  tft->setRotation(4);
  TJpgDec.setSwapBytes(true);
  tft->setTextColor(TFT_WHITE, TFT_BLACK);
  tft->fillScreen(TFT_BLACK);
  // TJpgDec.setCallback(tft_output2);


  // The jpeg image can be scaled down by a factor of 1, 2, 4, or 8
  TJpgDec.setJpgScale(1);

  // The colour byte order can be swapped by the decoder
  // using TJpgDec.setSwapBytes(true); or by the TFT_eSPI library:
  tft->setSwapBytes(true);

  // The decoder must be given the exact name of the rendering function above
  TJpgDec.setCallback(tft_output);
}

void loop(){
  // Time recorded for test purposes
  uint32_t dt = millis();
  const uint8_t *Animate_value; //指向关键帧的指针
  uint32_t Animate_size;        //指向关键帧大小的指针
  if (millis() - Amimate_reflash_Time > 30){
    Amimate_reflash_Time = millis();
    imgAnim(&Animate_value, &Animate_size);
    // 必须先使用startWrite，以便TFT芯片选择保持低的DMA和SPI通道设置保持配置
    tft->startWrite();
    // 在左上角的0,0处绘制图像——在这个草图中，DMA请求在回调tft_output()中处理
    TJpgDec.drawJpg(0, 0, Animate_value, Animate_size);
    // 必须使用endWrite来释放TFT芯片选择和释放SPI通道
    tft->endWrite();
  }
  dt = millis() - dt;
  Serial.print(dt); Serial.println(" ms");
  // Show a contrasting colour for demo of draw speed
  // tft->fillScreen(TFT_RED);
}

void loop2(void)
{
  const uint8_t *Animate_value; //指向关键帧的指针
  uint32_t Animate_size;        //指向关键帧大小的指针
  if (millis() - Amimate_reflash_Time > 30){
    Amimate_reflash_Time = millis();
    imgAnim(&Animate_value, &Animate_size);
    // 必须先使用startWrite，以便TFT芯片选择保持低的DMA和SPI通道设置保持配置
    tft->startWrite();
    // 在左上角的0,0处绘制图像——在这个草图中，DMA请求在回调tft_output()中处理
    TJpgDec.drawJpg(0, 0, Animate_value, Animate_size);
    // 必须使用endWrite来释放TFT芯片选择和释放SPI通道
    tft->endWrite();
  }
}

void release_player()
{
  tf_sd_file.close();
  delete player_docoder;
  player_docoder = NULL;
}

bool video_start(char *file_name)
{
  setCpuFrequencyMhz(240);
  tf_sd_file = tf.open(file_name);
  player_docoder = new MjpegPlayDocoder(&tf_sd_file, false);
  while(tf_sd_file.available()) {
      // 播放一帧数据
    player_docoder->video_play_screen();
  }
  return true;
}

void taskCore0(void *pvParameters) {
  while (1) {
    Serial.println(xPortGetCoreID());
    Serial.print("Task1 is running in the core 0!");
    // 核心0的任务逻辑
    vTaskDelay(1000 / portTICK_PERIOD_MS);
  }
}

void taskCore1(void *pvParameters) {
  while (1) {
    Serial.println(xPortGetCoreID());
    Serial.print("Task2 is running in the core 1!");
    // 核心1的任务逻辑
    vTaskDelay(1000 / portTICK_PERIOD_MS);
  }
}
JPEGDEC jpeg;
static int JPEGDraw(JPEGDRAW *pDraw)
{
  // if (pDraw->y >= tft->height())
  //     return 0;
    tft->pushImage(pDraw->x, pDraw->y, pDraw->iWidth, pDraw->iHeight, pDraw->pPixels);
    return 1;
} /* JPEGDraw() */

static void * jpegOpen(const char *filename, int32_t *size) {
  static File myfile;
  myfile = SD_MMC.open(filename);
  *size = myfile.size();
  return &myfile;
}
static void * jpegOpenLFS(const char *filename, int32_t *size) {
  static File myfile;
  myfile = LittleFS.open(filename, FILE_READ);
  if (myfile) {
      *size = myfile.size();
      return &myfile;
  } else {
     return NULL;
  }
}           
static void jpegClose(void *handle) {
  File *pFile = (File *)handle;
  if (pFile) pFile->close();
}
static int32_t jpegRead(JPEGFILE *handle, uint8_t *buffer, int32_t length) {
  File *pFile = (File *)handle->fHandle;
  if (!pFile) return 0;
  return pFile->read(buffer, length);
}
static int32_t jpegSeek(JPEGFILE *handle, int32_t position) {
  File *pFile = (File *)handle->fHandle;
  if (!pFile) return 0;
  return pFile->seek(position);
}
uint8_t *pBuffer;
int iWidth, iHeight, iFileSize;
void setupStub(void)
{
  tft->init();
  tft->setRotation(4);
  tft->fillScreen(TFT_BLACK);
}
void loopStub(void)
{
    if (jpeg.openFLASH((uint8_t *)catTest_0, sizeof(catTest_0), JPEGDraw)) {
      jpeg.setPixelType(RGB565_BIG_ENDIAN); // The SPI LCD wants the 16-bit pixels in big-endian order
      jpeg.decode(0,0,JPEG_AUTO_ROTATE);
      jpeg.close();
    }
  // if(jpeg.open("/image/aptApt.jpg", jpegOpen, jpegClose, jpegRead, jpegSeek, JPEGDraw)) {
  //   jpeg.setPixelType(RGB565_BIG_ENDIAN); // The SPI LCD wants the 16-bit pixels in big-endian order
  //   jpeg.decode(0,0,JPEG_AUTO_ROTATE);
  //   jpeg.close();
  // }
  // if(jpeg.openRAM(pBuffer, iFileSize, JPEGDraw)) {
  //   jpeg.setPixelType(RGB565_BIG_ENDIAN); // The SPI LCD wants the 16-bit pixels in big-endian order
  //   jpeg.decode(0,0,JPEG_AUTO_ROTATE);
  //   jpeg.close();
  // }
}
extern MCU_Buffer g_mcu_buf[2];  // 真正的双缓冲
extern volatile uint8_t g_buf_idx; // 当前写入缓冲区索引
extern QueueHandle_t xRenderQueue;     // 渲染指令队列
void vRenderTask(void *pvParameters) {
    uint8_t buf_idx;
    while(1) {
        Serial.print("Task0 is running in the core 0!");
        Serial.println(xPortGetCoreID());
        // 等待渲染指令
        if(xQueueReceive(xRenderQueue, &buf_idx, portMAX_DELAY) == pdPASS) {
            // 等待数据有效（防止内存访问冲突）
            // while(g_mcu_buf[buf_idx].valid == 0) { 
            //     taskYIELD(); 
            // }
            
            // Serial.print("Task0 is running in the core 0!");
            // Serial.println(xPortGetCoreID());
            // 渲染到屏幕
            // tft->pushImage( g_mcu_buf[buf_idx].x, g_mcu_buf[buf_idx].y,
            //                 g_mcu_buf[buf_idx].mcu_width, g_mcu_buf[buf_idx].mcu_height,
            //                 g_mcu_buf[buf_idx].pixels);
            // 标记缓冲区可重用
            g_mcu_buf[buf_idx].valid = 0;
        }
    }
}
void setup_stub(void)
{
  tf.init(); // SD卡初始化
  lv_fs_fatfs_init();
  tft->init();
  tft->setRotation(4);
//   tft->writecommand(ST7796_DISPON); //Display on
  Serial.begin(115200);


  tft->setCursor(0, 0, 4);

  // Set the font colour to be white with a black background
  tft->setTextColor(TFT_WHITE, TFT_BLACK);

  // // We can now plot text on screen using the "print" class
  tft->drawString("WhiteGPX Screen text",0,0);

  // 双核任务配置
  // xTaskCreatePinnedToCore(taskCore0, "TaskCore0", 4096, NULL, 1, NULL, 0);
  // xTaskCreatePinnedToCore(taskCore1, "TaskCore1", 4096, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(vRenderTask, "TaskCore0", 4096, NULL, 1, NULL, 0);
  while(1) {
    video_start("/movie/dayByDay.mjpeg");
    release_player();
    // Wait before drawing again
  }

  #if defined(CONFIG_IDF_TARGET_ESP32S3)
  Serial.println("CONFIG_IDF_TARGET_ESP32S3 = y");
  #else
  Serial.println("CONFIG_IDF_TARGET_ESP32S3 = n");
  #endif

  #if defined(CONFIG_IDF_TARGET_ESP32)
  Serial.println("CONFIG_IDF_TARGET_ESP32 = y");
  #else
  Serial.println("CONFIG_IDF_TARGET_ESP32 = n");
  #endif

  #if defined(USE_HSPI_PORT)
  Serial.println("USE_HSPI_PORT = y");
  #else
  Serial.println("USE_HSPI_PORT = n");
  #endif

  #if defined(USE_FSPI_PORT)
  Serial.println("USE_FSPI_PORT = y");
  #else
  Serial.println("USE_FSPI_PORT = n");
  #endif

  #if defined (ESP32)
  Serial.println("define ESP32");
  #endif
  
  tft->getSetup(user); //

Serial.print("\n[code]\n");

Serial.print ("TFT_eSPI ver = "); Serial.println(user.version);
printProcessorName();
#if defined (ESP32) || defined (ESP8266)
  if (user.esp < 0x32F000 || user.esp > 0x32FFFF) { Serial.print("Frequency    = "); Serial.print(ESP.getCpuFreqMHz());Serial.println("MHz"); }
#endif
#ifdef ESP8266
  Serial.print("Voltage      = "); Serial.print(ESP.getVcc() / 918.0); Serial.println("V"); // 918 empirically determined
#endif
Serial.print("Transactions = "); Serial.println((user.trans  ==  1) ? "Yes" : "No");
Serial.print("Interface    = "); Serial.println((user.serial ==  1) ? "SPI" : "Parallel");
#ifdef ESP8266
if (user.serial ==  1){ Serial.print("SPI overlap  = "); Serial.println((user.overlap == 1) ? "Yes\n" : "No\n"); }
#endif
if (user.tft_driver != 0xE9D) // For ePaper displays the size is defined in the sketch
{
  Serial.print("Display driver = "); Serial.println(user.tft_driver, HEX); // Hexadecimal code
  Serial.print("Display width  = "); Serial.println(user.tft_width);  // Rotation 0 width and height
  Serial.print("Display height = "); Serial.println(user.tft_height);
  Serial.println();
}
else if (user.tft_driver == 0xE9D) Serial.println("Display driver = ePaper\n");

if (user.r0_x_offset  != 0)  { Serial.print("R0 x offset = "); Serial.println(user.r0_x_offset); } // Offsets, not all used yet
if (user.r0_y_offset  != 0)  { Serial.print("R0 y offset = "); Serial.println(user.r0_y_offset); }
if (user.r1_x_offset  != 0)  { Serial.print("R1 x offset = "); Serial.println(user.r1_x_offset); }
if (user.r1_y_offset  != 0)  { Serial.print("R1 y offset = "); Serial.println(user.r1_y_offset); }
if (user.r2_x_offset  != 0)  { Serial.print("R2 x offset = "); Serial.println(user.r2_x_offset); }
if (user.r2_y_offset  != 0)  { Serial.print("R2 y offset = "); Serial.println(user.r2_y_offset); }
if (user.r3_x_offset  != 0)  { Serial.print("R3 x offset = "); Serial.println(user.r3_x_offset); }
if (user.r3_y_offset  != 0)  { Serial.print("R3 y offset = "); Serial.println(user.r3_y_offset); }

if (user.pin_tft_mosi != -1) { Serial.print("MOSI    = "); Serial.print("GPIO "); Serial.println(getPinName(user.pin_tft_mosi)); }
if (user.pin_tft_miso != -1) { Serial.print("MISO    = "); Serial.print("GPIO "); Serial.println(getPinName(user.pin_tft_miso)); }
if (user.pin_tft_clk  != -1) { Serial.print("SCK     = "); Serial.print("GPIO "); Serial.println(getPinName(user.pin_tft_clk)); }

#ifdef ESP8266
if (user.overlap == true)
{
  Serial.println("Overlap selected, following pins MUST be used:");

                             Serial.println("MOSI     = SD1 (GPIO 8)");
                             Serial.println("MISO     = SD0 (GPIO 7)");
                             Serial.println("SCK      = CLK (GPIO 6)");
                             Serial.println("TFT_CS   = D3  (GPIO 0)\n");

  Serial.println("TFT_DC and TFT_RST pins can be user defined");
}
#endif
String pinNameRef = "GPIO ";
#ifdef ESP8266
  pinNameRef = "PIN_D";
#endif

if (user.esp == 0x32F) {
  Serial.println("\n>>>>> Note: STM32 pin references above D15 may not reflect board markings <<<<<");
  pinNameRef = "D";
}
if (user.pin_tft_cs != -1) { Serial.print("TFT_CS   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_cs)); }
if (user.pin_tft_dc != -1) { Serial.print("TFT_DC   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_dc)); }
if (user.pin_tft_rst!= -1) { Serial.print("TFT_RST  = " + pinNameRef); Serial.println(getPinName(user.pin_tft_rst)); }

if (user.pin_tch_cs != -1) { Serial.print("TOUCH_CS = " + pinNameRef); Serial.println(getPinName(user.pin_tch_cs)); }

if (user.pin_tft_wr != -1) { Serial.print("TFT_WR   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_wr)); }
if (user.pin_tft_rd != -1) { Serial.print("TFT_RD   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_rd)); }

if (user.pin_tft_d0 != -1) { Serial.print("\nTFT_D0   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d0)); }
if (user.pin_tft_d1 != -1) { Serial.print("TFT_D1   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d1)); }
if (user.pin_tft_d2 != -1) { Serial.print("TFT_D2   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d2)); }
if (user.pin_tft_d3 != -1) { Serial.print("TFT_D3   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d3)); }
if (user.pin_tft_d4 != -1) { Serial.print("TFT_D4   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d4)); }
if (user.pin_tft_d5 != -1) { Serial.print("TFT_D5   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d5)); }
if (user.pin_tft_d6 != -1) { Serial.print("TFT_D6   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d6)); }
if (user.pin_tft_d7 != -1) { Serial.print("TFT_D7   = " + pinNameRef); Serial.println(getPinName(user.pin_tft_d7)); }

#if defined (TFT_BL)
  Serial.print("\nTFT_BL           = " + pinNameRef); Serial.println(getPinName(user.pin_tft_led));
  #if defined (TFT_BACKLIGHT_ON)
    Serial.print("TFT_BACKLIGHT_ON = "); Serial.println(user.pin_tft_led_on == HIGH ? "HIGH" : "LOW");
  #endif
#endif

Serial.println();

uint16_t fonts = tft->fontsLoaded();
if (fonts & (1 << 1))        Serial.print("Font GLCD   loaded\n");
if (fonts & (1 << 2))        Serial.print("Font 2      loaded\n");
if (fonts & (1 << 4))        Serial.print("Font 4      loaded\n");
if (fonts & (1 << 6))        Serial.print("Font 6      loaded\n");
if (fonts & (1 << 7))        Serial.print("Font 7      loaded\n");
if (fonts & (1 << 9))        Serial.print("Font 8N     loaded\n");
else
if (fonts & (1 << 8))        Serial.print("Font 8      loaded\n");
if (fonts & (1 << 15))       Serial.print("Smooth font enabled\n");
Serial.print("\n");

if (user.serial==1)        { Serial.print("Display SPI frequency = "); Serial.println(user.tft_spi_freq/10.0); }
if (user.pin_tch_cs != -1) { Serial.print("Touch SPI frequency   = "); Serial.println(user.tch_spi_freq/10.0); }

Serial.println("[/code]");

delay(3000);
  
}

void loop_stub() {
  
  // Fill screen with grey so we can see the effect of printing with and without 
  // a background colour defined
  tft->fillScreen(TFT_GREY);
  
  // Set "cursor" at top left corner of display (0,0) and select font 2
  // (cursor will move to next line automatically during printing with 'tft->println'
  //  or stay on the line is there is room for the text with tft->print)
  tft->setCursor(0, 0, 2);
  // Set the font colour to be white with a black background, set text size multiplier to 1
  tft->setTextColor(TFT_WHITE,TFT_BLACK);  tft->setTextSize(1);
  // We can now plot text on screen using the "print" class
  tft->println("Hello World!");
  
  // Set the font colour to be yellow with no background, set to font 7
  tft->setTextColor(TFT_YELLOW); tft->setTextFont(7);
  tft->println(1234.56);
  
  // Set the font colour to be red with black background, set to font 4
  tft->setTextColor(TFT_RED,TFT_BLACK);    tft->setTextFont(4);
  //tft->println(3735928559L, HEX); // Should print DEADBEEF

  // Set the font colour to be green with black background, set to font 4
  tft->setTextColor(TFT_GREEN,TFT_BLACK);
  tft->setTextFont(4);
  tft->println("Groop");
  tft->println("I implore thee,");

  // Change to font 2
  tft->setTextFont(2);
  tft->println("my foonting turlingdromes.");
  tft->println("And hooptiously drangle me");
  tft->println("with crinkly bindlewurdles,");
  // This next line is deliberately made too long for the display width to test
  // automatic text wrapping onto the next line
  tft->println("Or I will rend thee in the gobberwarts with my blurglecruncheon, see if I don't!");
  
  // Test some print formatting functions
  float fnumber = 123.45;
   // Set the font colour to be blue with no background, set to font 4
  tft->setTextColor(TFT_BLUE);    tft->setTextFont(4);
  tft->print("Float = "); tft->println(fnumber);           // Print floating point number
  tft->print("Binary = "); tft->println((int)fnumber, BIN); // Print as integer value in binary
  tft->print("Hexadecimal = "); tft->println((int)fnumber, HEX); // Print as integer number in Hexadecimal
  while(1)
  {
    Serial.println("loop");
    delay(1000);
  }
}


void printProcessorName(void)
{
  Serial.print("Processor    = ");
  if ( user.esp == 0x8266) Serial.println("ESP8266");
  if ( user.esp == 0x32)   Serial.println("ESP32");
  if ( user.esp == 0x32F)  Serial.println("STM32");
  if ( user.esp == 0x2040) Serial.println("RP2040");
  if ( user.esp == 0x0000) Serial.println("Generic");
}

// Get pin name
int8_t getPinName(int8_t pin)
{
  // For ESP32 and RP2040 pin labels on boards use the GPIO number
  if (user.esp == 0x32 || user.esp == 0x2040) return pin;

  if (user.esp == 0x8266) {
    // For ESP8266 the pin labels are not the same as the GPIO number
    // These are for the NodeMCU pin definitions:
    //        GPIO       Dxx
    if (pin == 16) return 0;
    if (pin ==  5) return 1;
    if (pin ==  4) return 2;
    if (pin ==  0) return 3;
    if (pin ==  2) return 4;
    if (pin == 14) return 5;
    if (pin == 12) return 6;
    if (pin == 13) return 7;
    if (pin == 15) return 8;
    if (pin ==  3) return 9;
    if (pin ==  1) return 10;
    if (pin ==  9) return 11;
    if (pin == 10) return 12;
  }

  if (user.esp == 0x32F) return pin;

  return -1; // Invalid pin
}
