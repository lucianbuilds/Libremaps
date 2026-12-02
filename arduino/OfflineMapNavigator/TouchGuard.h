#pragma once
#include <stdint.h>

// Debounce the whole gesture, not individual widgets. Short release glitches
// never re-arm a held finger, and navigation requires a fresh clean release.
class TouchGuard {
 public:
  struct State {bool down=false,pressed=false,released=false;};
  State update(bool rawDown,bool valid,uint32_t now){
    State out;
    if(!valid){lock(now);return out;}
    if(!rawDown){
      pressing_=false;
      if(!releasing_){releasing_=true;releaseAt_=now;}
      if(uint32_t(now-releaseAt_)>=90){
        out.released=held_;held_=false;blocked_=false;
      }
    }else{
      releasing_=false;
      if(!held_&&!blocked_){
        if(!pressing_){pressing_=true;pressAt_=now;}
        if(uint32_t(now-pressAt_)>=25){
          held_=true;pressing_=false;
          if(!hasAction_||uint32_t(now-actionAt_)>=160){out.pressed=true;actionAt_=now;hasAction_=true;}
          else blocked_=true;
        }
      }
    }
    out.down=held_&&!blocked_;return out;
  }
  void lock(uint32_t now){
    held_=false;pressing_=false;releasing_=false;blocked_=true;
    actionAt_=now;hasAction_=true;
  }
  bool down()const{return held_;}
  bool engaged()const{return held_||pressing_;}
 private:
  bool held_=false,blocked_=false,pressing_=false,releasing_=false,hasAction_=false;
  uint32_t pressAt_=0,releaseAt_=0,actionAt_=0;
};
