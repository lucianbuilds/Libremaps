#include "GpsBaudScanner.h"

uint32_t GpsBaudScanner::start(uint32_t now,uint32_t configured,bool enabled,uint32_t windowMs){
  rates_[0]=configured?configured:9600;
  count_=1;index_=0;beganAt_=now;window_=windowMs?windowMs:1;
  enabled_=enabled;locked_=false;
  const uint32_t defaults[]={9600,4800,38400,57600,115200,19200};
  for(uint32_t rate:defaults)if(rate!=rates_[0])rates_[count_++]=rate;
  return rates_[0];
}
uint32_t GpsBaudScanner::poll(uint32_t now,bool checksummedProtocolReceived){
  if(checksummedProtocolReceived)locked_=true;
  if(!enabled_||locked_||uint32_t(now-beganAt_)<window_)return 0;
  index_=(index_+1)%count_;beganAt_=now;
  return rates_[index_];
}
