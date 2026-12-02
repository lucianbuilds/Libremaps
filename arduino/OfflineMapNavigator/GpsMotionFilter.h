#pragma once
#include "MapTypes.h"
#include "BackcountryTools.h"
#include "config.h"

// Stationary deadband after plausibility checks, shared by NMEA and UBX.
// Unknown speed never freezes a fix; real slow movement can leave the deadband
// after three spaced, consistent fixes. This is not an accuracy estimate.
class GpsMotionFilter {
 public:
  GeoPoint sample(const GeoPoint &point,float speedKmph,uint32_t at,bool reset=false){
    held_=false;
    if(!valid_||reset||uint32_t(at-lastAt_)>=CONFIG_TRACK_MAX_FIX_GAP_MS){
      anchor_=point;valid_=true;pending_=0;lastAt_=at;return point;
    }
    lastAt_=at;
    if(!isfinite(speedKmph)||speedKmph>=CONFIG_GPS_STATIONARY_SPEED_KMPH){anchor_=point;pending_=0;return point;}
    if(Backcountry::distanceMeters(anchor_,point)<=CONFIG_GPS_STATIONARY_DEADBAND_METERS){pending_=0;held_=true;return anchor_;}
    if(!pending_||Backcountry::distanceMeters(candidate_,point)>CONFIG_GPS_STATIONARY_DEADBAND_METERS/2){
      candidate_=point;pending_=1;candidateAt_=at;
    }else if(uint32_t(at-candidateAt_)>=CONFIG_GPS_CONFIRM_INTERVAL_MS){
      candidateAt_=at;if(pending_<3)++pending_;
    }
    if(pending_>=3){anchor_=point;pending_=0;return point;}
    held_=true;return anchor_;
  }
  bool held()const{return held_;}
 private:
  GeoPoint anchor_{},candidate_{};
  uint32_t lastAt_=0,candidateAt_=0;
  uint8_t pending_=0;
  bool valid_=false,held_=false;
};
