#pragma once
#include <Arduino.h>
#include "config.h"
#if CONFIG_BOARD_PROFILE == 1
#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "ES3C35P requires ESP32S3 Dev Module; select 16 MB flash and OPI PSRAM."
#endif
#include <LovyanGFX.hpp>
#include <driver/spi_master.h>
using lgfx::MC_DATUM;
using lgfx::TL_DATUM;
// Render in PSRAM, then flush native-portrait stripes. Rotation is done by the
// framebuffer, not ST77922's unsupported MADCTL MV axis-swap bit.
class NavigatorDisplay : public lgfx::LGFX_Sprite {
 public:
  bool init();
  bool present();
  bool saveMapBackground();
  bool restoreMapBackground();
  using lgfx::LGFX_Sprite::textWidth;
  int32_t textWidth(const char *s,uint8_t font){
    const lgfx::IFont *selected=&lgfx::fonts::Font0;
    if(font==4)selected=&lgfx::fonts::Font4;else if(font==2)selected=&lgfx::fonts::Font2;
    return lgfx::LGFX_Sprite::textWidth(s,selected);
  }
 private:
  bool command(uint8_t cmd,const void *data=nullptr,size_t length=0);
  spi_device_handle_t lcd_=nullptr;
  uint8_t *stripe_=nullptr;
  uint8_t *mapBackground_=nullptr;
  bool ready_=false;
};
#else
#include <TFT_eSPI.h>
class NavigatorDisplay : public TFT_eSPI {
 public:
  bool init(){TFT_eSPI::init();return true;}
  bool present(){return true;}
  bool saveMapBackground(){return false;}
  bool restoreMapBackground(){return false;}
};
#endif
