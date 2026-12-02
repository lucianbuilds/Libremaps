#include "CapacitiveTouch.h"

// FT6336U: 7-bit I2C address 0x38, status at 0x02, first point at 0x03.
// Frame decoding follows the FocalTech register layout used by Espressif's
// esp_lcd_touch_ft6336u driver. No touch-calibration ADC values are involved.
bool CapacitiveTouch::registers(uint8_t start,uint8_t *bytes,size_t size) {
  wire_.beginTransmission(0x38);
  if(wire_.write(start)!=1 || wire_.endTransmission(false)!=0)return false;
  if(wire_.requestFrom(uint8_t(0x38),size)!=size)return false;
  for(size_t i=0;i<size;++i){const int value=wire_.read();if(value<0)return false;bytes[i]=(uint8_t)value;}
  return true;
}
bool CapacitiveTouch::begin(int sda,int scl) {
  healthy_=false;
  ready_=wire_.begin(sda,scl,100000);
  wire_.setTimeOut(20);
  if(!ready_)return false;
  delay(300); // Module power-on reset; CTP_RST stays on its onboard pull-up.
  uint8_t id=0;
  healthy_=registers(0xA3,&id,1)&&id==0x64;
  lastProbe_=millis();
  return healthy_;
}
CapacitiveTouch::Result CapacitiveTouch::read(uint16_t &x,uint16_t &y,uint8_t rotation,
                                            bool swapAxes,bool invertX,bool invertY) {
  uint8_t frame[5];
  if(!ready_)return Result::Invalid;
  if(!healthy_){
    if(uint32_t(millis()-lastProbe_)<1000)return Result::Invalid;
    lastProbe_=millis();
    uint8_t id=0;
    if(!registers(0xA3,&id,1)||id!=0x64)return Result::Invalid;
  }
  if(!registers(0x02,frame,sizeof(frame))){
    healthy_=false;lastProbe_=millis();return Result::Invalid;
  }
  healthy_=true;
  return decode(frame,sizeof(frame),x,y,rotation,swapAxes,invertX,invertY);
}
CapacitiveTouch::Result CapacitiveTouch::decode(const uint8_t *frame,size_t size,
    uint16_t &x,uint16_t &y,uint8_t rotation,bool swapAxes,bool invertX,bool invertY) {
  if(!frame||size<5)return Result::Invalid;
  const uint8_t contacts=frame[0]&0x0f;
  if(!contacts)return Result::Released;
  // Multiple contacts cancel one-finger gestures, rather than pretending to
  // release a tap or jumping to an arbitrary second contact.
  if(contacts!=1)return Result::Invalid;
  const uint8_t event=frame[1]>>6;
  if(event==1)return Result::Released;
  if(event==3)return Result::Invalid;
  uint16_t px=((frame[1]&0x0f)<<8)|frame[2];
  uint16_t py=((frame[3]&0x0f)<<8)|frame[4];
  if(swapAxes){const uint16_t temporary=px;px=py;py=temporary;}
  if(px>=320||py>=480)return Result::Invalid;
  if(invertX)px=319-px;
  if(invertY)py=479-py;
  switch(rotation&3){
    case 0:x=px;y=py;break;
    case 1:x=py;y=319-px;break;
    case 2:x=319-px;y=479-py;break;
    default:x=479-py;y=px;break;
  }
  return Result::Pressed;
}
