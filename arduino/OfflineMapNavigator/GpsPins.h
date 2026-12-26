#pragma once
#include "config.h"
namespace GpsPins {
inline bool allowed(int pin,bool output){
#if CONFIG_BOARD_PROFILE == 1
  if(pin!=43&&pin!=44&&pin!=45&&pin!=46)return false;
#else
  if(pin!=25&&pin!=26&&pin!=27&&pin!=32&&pin!=33&&
     !( !output&&(pin==34||pin==35||pin==36||pin==39)))return false;
#endif
  return pin!=CONFIG_COMPASS_SDA_PIN&&pin!=CONFIG_COMPASS_SCL_PIN&&
    pin!=CONFIG_LOCATE_BUTTON_PIN&&pin!=CONFIG_BACK_BUTTON_PIN&&pin!=CONFIG_HOME_BUTTON_PIN&&
    pin!=CONFIG_USB_POWER_DETECT_PIN&&pin!=CONFIG_CHARGE_DETECT_PIN&&pin!=CONFIG_BATTERY_ADC_PIN;
}
inline bool pair(int rx,int tx){return allowed(rx,false)&&(tx==-1||allowed(tx,true))&&rx!=tx;}
inline bool separate(int rx,int tx,int otherRx,int otherTx){
  return rx!=otherRx&&rx!=otherTx&&(tx<0||(tx!=otherRx&&tx!=otherTx));
}
inline bool radioPair(int rx,int tx,int gpsRx,int gpsTx){
#if CONFIG_BOARD_PROFILE == 1
  // GPIO43 emits the ESP32-S3 ROM boot console as an OUTPUT. Do not wire
  // another push-pull radio TX to it, even if it could be remapped after boot.
  if(rx==43)return false;
#endif
  return pair(rx,tx)&&tx>=0&&separate(rx,tx,gpsRx,gpsTx);
}
}
