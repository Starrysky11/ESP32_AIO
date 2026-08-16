#include <TFT_eSPI.h>
#include <SPI.h>
#include <TJpg_Decoder.h>
#include <Arduino.h>
#include "catTest.h"  //引入gif生成的.h文件

typedef unsigned char uint8_t;
typedef unsigned int uint32_t;
// LCD屏幕相关设置是什么屏幕什么驱动
// 引脚需配置tft_espi库中的 User_Setup.h文件
TFT_eSPI tft = TFT_eSPI();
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
bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap){
    if (y >= tft.height())
        return 0;
    tft.pushImage(x, y, w, h, bitmap);
    return 1;
}

void setup(){
    Serial.begin(115200);
    tft.begin();
    tft.invertDisplay(1); //反转所有显示颜色1反转0正常
    tft.setRotation(0);
    tft.fillScreen(0x0000);
    TJpgDec.setJpgScale(1);
    TJpgDec.setSwapBytes(true);
    TJpgDec.setCallback(tft_output);
    tft.fillScreen(TFT_BLACK);
}

void loop(){
    const uint8_t *Animate_value; //指向关键帧的指针
    uint32_t Animate_size;        //指向关键帧大小的指针
    if (millis() - Amimate_reflash_Time > 30){
    Amimate_reflash_Time = millis();
    imgAnim(&Animate_value, &Animate_size);
    TJpgDec.drawJpg(0, 0, Animate_value, Animate_size);
    }
}