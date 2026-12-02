#pragma once
#include <stdint.h>
#include <math.h>
// Explicit consent boundary shared by visual guidance and voice. Destination
// selection, map gestures, boot and GPX previews never call start().
class NavigationSession {
 public:
  enum class Mode:uint8_t {Driving,Walking,Gpx,Backtrack};
  void start(Mode mode){stop();mode_=mode;active_=true;}
  void stop(){active_=false;cue_=0xffff;stage_=0;offSpoken_=false;}
  bool active()const{return active_;}
  bool road()const{return active_&&(mode_==Mode::Driving||mode_==Mode::Walking);}
  Mode mode()const{return mode_;}
  bool immediate()const{return stage_==2;}
  bool prompt(uint16_t cue,float distance,float speedMps,bool fresh,bool offRoute){
    if(!active_||!fresh||offRoute||!isfinite(distance)||distance<0)return false;
    const float early=mode_==Mode::Driving?fmaxf(90,fminf(350,speedMps*12)):35;
    const float near=mode_==Mode::Driving?fmaxf(20,fminf(80,speedMps*3)):12;
    const uint8_t stage=distance<=near?2:distance<=early?1:0;
    if(cue!=cue_){cue_=cue;stage_=0;}
    if(stage>stage_){stage_=stage;return true;}return false;
  }
  bool offRoutePrompt(bool fresh,bool off){
    if(!active_||!fresh)return false;
    if(!off){offSpoken_=false;return false;}
    if(offSpoken_)return false;offSpoken_=true;return true;
  }
 private:
  bool active_=false,offSpoken_=false;Mode mode_=Mode::Driving;
  uint16_t cue_=0xffff;uint8_t stage_=0;
};
