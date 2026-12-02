#include "S3CapacitiveTouch.h"
#include "config.h"
bool S3CapacitiveTouch::registers(uint16_t reg,uint8_t *bytes,size_t size){
  wire_.beginTransmission(0x55);
  if(wire_.write(uint8_t(reg>>8))!=1||wire_.write(uint8_t(reg))!=1||wire_.endTransmission(false)!=0)return false;
  if(wire_.requestFrom(uint8_t(0x55),size)!=size)return false;
  for(size_t i=0;i<size;++i){int value=wire_.read();if(value<0)return false;bytes[i]=(uint8_t)value;}
  return true;
}
bool S3CapacitiveTouch::probe(){
  uint8_t count=0;lastProbe_=millis();
  healthy_=registers(0x0009,&count,1)&&count>=1&&count<=5;
  if(healthy_)points_=count;
  return healthy_;
}
bool S3CapacitiveTouch::begin(int sda,int scl){
  healthy_=false;ready_=wire_.begin(sda,scl,100000);wire_.setTimeOut(20);
  if(!ready_)return false;
#if defined(ARDUINO_ARCH_ESP32) && CONFIG_BOARD_PROFILE == 1
  pinMode(CONFIG_TOUCH_RESET_PIN,OUTPUT);digitalWrite(CONFIG_TOUCH_RESET_PIN,LOW);delay(10);
  digitalWrite(CONFIG_TOUCH_RESET_PIN,HIGH);
#endif
  delay(100);return probe();
}
S3CapacitiveTouch::Result S3CapacitiveTouch::read(uint16_t &x,uint16_t &y,uint8_t rotation,bool swap,bool invertX,bool invertY){
  if(!ready_)return Result::Invalid;
  if(!healthy_&&(uint32_t(millis()-lastProbe_)<1000||!probe()))return Result::Invalid;
  uint8_t info=0,points[35];
  if(!registers(0x0010,&info,1)){healthy_=false;lastProbe_=millis();return Result::Invalid;}
  if(!(info&8))return Result::Released;
  if(!registers(0x0014,points,points_*7)){healthy_=false;lastProbe_=millis();return Result::Invalid;}
  return decode(points,points_*7,points_,x,y,rotation,swap,invertX,invertY);
}
S3CapacitiveTouch::Result S3CapacitiveTouch::decode(const uint8_t *points,size_t size,uint8_t count,
    uint16_t &x,uint16_t &y,uint8_t rotation,bool swap,bool invertX,bool invertY){
  if(!points||count<1||count>5||size<size_t(count)*7)return Result::Invalid;
  const uint8_t *point=nullptr;
  for(uint8_t i=0;i<count;++i)if(points[i*7]&0x80){if(point)return Result::Invalid;point=points+i*7;}
  if(!point)return Result::Released;
  const uint16_t px=((point[0]&0x3f)<<8)|point[1],py=((point[2]&0x3f)<<8)|point[3];
  if(px>=320||py>=480)return Result::Invalid;
  const uint8_t frame[]={1,uint8_t(px>>8),uint8_t(px),uint8_t(py>>8),uint8_t(py)};
  return CapacitiveTouch::decode(frame,sizeof(frame),x,y,rotation,swap,invertX,invertY);
}
