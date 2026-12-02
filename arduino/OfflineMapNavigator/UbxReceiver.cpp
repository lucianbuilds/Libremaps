#include "UbxReceiver.h"
#include "config.h"
#include <cstring>
namespace {
uint32_t u32(const uint8_t *p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
int32_t i32(const uint8_t *p){const uint32_t bits=u32(p);int32_t result;memcpy(&result,&bits,sizeof(result));return result;}
int u16(const uint8_t *p){return p[0]|int(p[1])<<8;}
int32_t e6(int32_t e7){return (int32_t)((int64_t(e7)+(e7>=0?5:-5))/10);}
}
void UbxReceiver::reset(){state_=0;seenPvt_=pending_=false;sample_={};}
bool UbxReceiver::take(Sample &sample){if(!pending_)return false;sample=sample_;pending_=false;return true;}
bool UbxReceiver::encode(uint8_t byte){
  const uint32_t now=millis();
  if(state_&&uint32_t(now-lastByte_)>250UL)state_=0;
  lastByte_=now;
  if(state_==0){if(byte==0xB5)state_=1;return false;}
  if(state_==1){state_=byte==0x62?2:byte==0xB5?1:0;return false;}
  if(state_>=2&&state_<=6){a_+=byte;b_+=a_;}
  switch(state_){
    case 2:cls_=byte;a_=b_=byte;state_=3;break;
    case 3:id_=byte;state_=4;break;
    case 4:length_=byte;state_=5;break;
    case 5:
      length_|=uint16_t(byte)<<8;offset_=0;
      // Unknown packets are skipped without allocating their declared size.
      if(length_>1024){state_=0;break;}
      state_=length_?6:7;break;
    case 6:
      if(length_<=sizeof(payload_))payload_[offset_]=byte;
      if(++offset_==length_)state_=7;break;
    case 7:receivedA_=byte;state_=8;break;
    case 8:{
      const bool valid=receivedA_==a_&&byte==b_;state_=0;
      if(valid&&cls_==1&&id_==7&&length_==92)decode();
      if(valid&&hook_&&length_<=sizeof(payload_))hook_(cls_,id_,payload_,length_,context_);
      return valid;
    }
  }
  return false;
}
void UbxReceiver::decode(){
  const uint32_t tow=u32(payload_);
  if(tow>=604800000UL)return;
  if(seenPvt_&&tow==lastTow_)return; // Repeated epochs cannot keep a fix fresh.
  lastTow_=tow;seenPvt_=true;pending_=true;
  sample_={};sample_.receivedAt=millis();
  const int32_t lon=i32(payload_+24),lat=i32(payload_+28);
  const uint8_t fix=payload_[20];
  sample_.positionValid=(fix==2||fix==3||fix==4)&&(payload_[21]&1)&&
    !(payload_[78]&1)&&lat>=-900000000&&lat<=900000000&&
    lon>=-1800000000&&lon<=1800000000;
  sample_.point={e6(lat),e6(lon)};
  sample_.satellites=payload_[23];
  sample_.pdop=u16(payload_+76)*0.01f;
  if(sample_.pdop<=0)sample_.pdop=NAN;
  const float speed=i32(payload_+60)*0.0036f;
  if(speed>=0&&speed<=CONFIG_GPS_MAX_SPEED_MPS*3.6f)sample_.speedKmph=speed;
  const float course=i32(payload_+64)*0.00001f;
  if(course>=0&&course<=360)sample_.course=course==360?0:course;
  const float altitude=i32(payload_+36)*0.001f;
  if(fix!=2&&altitude>=-12000&&altitude<=12000)sample_.altitude=altitude;
  sample_.year=u16(payload_+4);sample_.month=payload_[6];sample_.day=payload_[7];
  sample_.hour=payload_[8];sample_.minute=payload_[9];sample_.second=payload_[10];
  const bool leap=sample_.year%4==0&&(sample_.year%100!=0||sample_.year%400==0);
  const int days[]={31,28+(int)leap,31,30,31,30,31,31,30,31,30,31};
  // Leap-second minutes are unavailable rather than silently normalized.
  sample_.utcValid=(payload_[11]&7)==7&&sample_.year>=1980&&sample_.year<=2099&&
    sample_.month>=1&&sample_.month<=12&&sample_.day>=1&&sample_.day<=days[sample_.month-1]&&
    sample_.hour<24&&sample_.minute<60&&sample_.second<60;
}
