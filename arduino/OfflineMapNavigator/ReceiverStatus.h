#pragma once
#include <stdint.h>
#include <math.h>
namespace ReceiverStatus {
enum class State:uint8_t {Disconnected,Unrecognized,NoFix,Locked,Rejected};
inline State classify(uint32_t now,bool byteSeen,uint32_t byteAt,bool messageSeen,uint32_t messageAt,bool fix,bool rejected){
  if(!byteSeen||uint32_t(now-byteAt)>5000)return State::Disconnected;
  if(!messageSeen||uint32_t(now-messageAt)>5000)return State::Unrecognized;
  if(rejected)return State::Rejected;return fix?State::Locked:State::NoFix;
}
inline const char *label(State state){switch(state){case State::Disconnected:return "GPS disconnected";case State::Unrecognized:return "GPS data?";case State::NoFix:return "GPS no fix";case State::Rejected:return "GPS check";default:return "GPS locked";}}
inline unsigned bars(State state,int satellites,float hdop){
  if(state!=State::Locked||satellites<0||!isfinite(hdop))return 0;
  return satellites>=12&&hdop<=1.5?4:satellites>=8&&hdop<=2.5?3:satellites>=5&&hdop<=5?2:1;
}
}
