#include "NavigatorDisplay.h"
#if CONFIG_BOARD_PROFILE == 1
#include <esp_heap_caps.h>
#include <esp_err.h>
#include "BackgroundService.h"
#include "ST77922_Init.h"
#include <cstring>

namespace {
bool lcdCheck(esp_err_t result,const char *stage){
  if(result==ESP_OK)return true;
  Serial.printf("[LCD] %s failed: %s (0x%X)\n",stage,esp_err_to_name(result),(unsigned)result);
  return false;
}
}

bool NavigatorDisplay::command(uint8_t cmd,const void *data,size_t length){
  spi_transaction_t t{};
  t.cmd=0x02;t.addr=uint32_t(cmd)<<8;t.length=length*8;
  // Init-table rows always have a data array, even for commands with no payload.
  // ESP-IDF requires a null buffer to omit the MOSI data phase when length is zero.
  t.tx_buffer=length?data:nullptr;
  const esp_err_t result=spi_device_polling_transmit(lcd_,&t);
  if(result!=ESP_OK)Serial.printf("[LCD] command 0x%02X, %u bytes\n",cmd,(unsigned)length);
  return lcdCheck(result,"QSPI command");
}
bool NavigatorDisplay::init(){
  Serial.printf("[LCD] profile=ES3C35P PSRAM=%s size=%u free=%u\n",psramFound()?"yes":"no",
                (unsigned)ESP.getPsramSize(),(unsigned)ESP.getFreePsram());
  if(!psramFound()){Serial.println("Display needs OPI PSRAM enabled in Tools.");return false;}
  setPsram(true);setColorDepth(16);
  if(!createSprite(320,480)){Serial.println("Display framebuffer allocation failed");return false;}
  Serial.printf("[LCD] framebuffer OK; largest DMA block=%u bytes\n",
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL));
  stripe_=(uint8_t*)heap_caps_malloc(320*8*2,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
  if(!stripe_){Serial.println("[LCD] DMA stripe allocation failed (5120 bytes)");return false;}
  spi_bus_config_t bus{};
  bus.sclk_io_num=CONFIG_LCD_SCK;bus.data0_io_num=CONFIG_LCD_D0;bus.data1_io_num=CONFIG_LCD_D1;
  bus.data2_io_num=CONFIG_LCD_D2;bus.data3_io_num=CONFIG_LCD_D3;
  bus.data4_io_num=bus.data5_io_num=bus.data6_io_num=bus.data7_io_num=-1;
  bus.max_transfer_sz=320*8*2;
  Serial.printf("[LCD] QSPI CS=%d CLK=%d D0=%d D1=%d D2=%d D3=%d @ %u Hz\n",
                CONFIG_LCD_CS,CONFIG_LCD_SCK,CONFIG_LCD_D0,CONFIG_LCD_D1,CONFIG_LCD_D2,CONFIG_LCD_D3,CONFIG_LCD_HZ);
  if(!lcdCheck(spi_bus_initialize(SPI2_HOST,&bus,SPI_DMA_CH_AUTO),"SPI bus initialize"))return false;
  spi_device_interface_config_t device{};
  // SPI transaction cmd is only 16 bits wide: frame the 32-bit panel prefix
  // as an 8-bit opcode plus a 24-bit address (00, register, 00).
  device.command_bits=8;device.address_bits=24;device.clock_speed_hz=CONFIG_LCD_HZ;
  device.spics_io_num=CONFIG_LCD_CS;device.queue_size=1;device.flags=SPI_DEVICE_HALFDUPLEX;
  if(!lcdCheck(spi_bus_add_device(SPI2_HOST,&device,&lcd_),"SPI device attach"))return false;
  // LCD reset is shared with ESP32 EN: software reset only, never toggle EN.
  if(!command(0x01))return false;delay(120);
  for(const auto &row:kSt77922Init){
    if(!command(row.command,row.data,row.length))return false;
    if(row.delayMs)delay(row.delayMs);
  }
  const uint8_t madctl=CONFIG_LCD_MADCTL;
  if(!command(0x36,&madctl,1)||!command(CONFIG_LCD_INVERT?0x21:0x20))return false;
  Serial.println("[LCD] panel initialization complete");
  ready_=true;return true;
}
bool NavigatorDisplay::present(){
  if(!ready_)return false;
  // LGFX 16-bit sprite stores swapped RGB565 (high byte first), matching the
  // panel wire order. Copy PSRAM into a fixed internal DMA-safe stripe.
  const auto *pixels=(const uint8_t*)getBuffer();
  const uint8_t columns[]={0,0,1,0x3f};
  for(uint16_t y=0;y<480;y+=8){
    const uint16_t end=y+7;
    const uint8_t rows[]={uint8_t(y>>8),uint8_t(y),uint8_t(end>>8),uint8_t(end)};
    if(!command(0x2A,columns,4)||!command(0x2B,rows,4))return false;
    memcpy(stripe_,pixels+y*320*2,320*8*2);
    spi_transaction_t t{};t.cmd=0x32;t.addr=0x002C00;t.flags=SPI_TRANS_MODE_QIO;
    t.length=320*8*2*8;t.tx_buffer=stripe_;
    if(!lcdCheck(spi_device_polling_transmit(lcd_,&t),"pixel stripe transfer"))return false;
    BackgroundService::run();
  }
  return true;
}
bool NavigatorDisplay::saveMapBackground(){
  if(!mapBackground_)mapBackground_=(uint8_t*)heap_caps_malloc(320*480*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!mapBackground_)return false;
  memcpy(mapBackground_,getBuffer(),320*480*2);return true;
}
bool NavigatorDisplay::restoreMapBackground(){
  if(!mapBackground_)return false;
  memcpy(getBuffer(),mapBackground_,320*480*2);return true;
}
#endif
