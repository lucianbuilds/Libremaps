// TFT_eSPI configuration: ESP32-WROOM DevKit + Hosyond 3.5" ST7796U IPS.
//
// Install TFT_eSPI from Arduino Library Manager, then replace its
// User_Setup.h with this file before compiling OfflineMapNavigator.ino.
// Typical location on Windows:
//   Documents\Arduino\libraries\TFT_eSPI\User_Setup.h
//
// FT6336U touch uses I2C in CapacitiveTouch.cpp, not TFT_eSPI's XPT2046 code.
// Display and module SD slot share VSPI; the sketch uses getSPIinstance().

#define USER_SETUP_INFO "ESP32 DevKit + Hosyond 3.5-inch ST7796U capacitive"

#define ST7796_DRIVER

#define TFT_WIDTH  320
#define TFT_HEIGHT 480

#define TFT_MOSI 23
#define TFT_MISO 19
#define TFT_SCLK 18
#define TFT_CS   27
#define TFT_DC   26
#define TFT_RST  33

#define TFT_RGB_ORDER TFT_BGR
// The manufacturer's MSP3526 IPS initialization ends with INVON (0x21).
#define TFT_INVERSION_ON

#define SPI_FREQUENCY       27000000
#define SPI_READ_FREQUENCY  10000000
#define SUPPORT_TRANSACTIONS

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define SMOOTH_FONT
