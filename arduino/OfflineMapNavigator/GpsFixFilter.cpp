#include "GpsFixFilter.h"
#include "BackcountryTools.h"

namespace {
bool valid(const GeoPoint &point){
  return point.latE6>=-90000000&&point.latE6<=90000000&&
         point.lonE6>=-180000000&&point.lonE6<=180000000;
}
float boundedSpeed(float speed){
  return isfinite(speed)&&speed>=0&&speed<=CONFIG_GPS_MAX_SPEED_MPS?speed:NAN;
}
}
bool GpsFixFilter::plausible(const GeoPoint &a,const GeoPoint &b,uint32_t elapsed,
                            float firstSpeed,float secondSpeed) const {
  float allowedSpeed=CONFIG_GPS_MAX_SPEED_MPS;
  if(isfinite(firstSpeed)&&isfinite(secondSpeed))
    allowedSpeed=min(allowedSpeed,max(firstSpeed,secondSpeed)+CONFIG_GPS_SPEED_MARGIN_MPS);
  const float limit=CONFIG_GPS_JUMP_SLACK_METERS+allowedSpeed*(elapsed/1000.0f);
  return Backcountry::distanceMeters(a,b)<=limit;
}
void GpsFixFilter::trust(const GeoPoint &point,uint32_t at,float speed){
  trusted_=true;trustedPoint_=point;trustedAt_=at;trustedSpeed_=speed;
  pending_=false;confirmations_=0;
}
GpsFixFilter::Decision GpsFixFilter::sample(const GeoPoint &point,uint32_t receivedAt,float speedMps){
  if(!valid(point)){
    if(rejected_!=UINT32_MAX)++rejected_;
    pending_=false;return Decision::Invalid;
  }
  speedMps=boundedSpeed(speedMps);
  if(!trusted_){trust(point,receivedAt,speedMps);return Decision::Trusted;}
  const uint32_t elapsed=receivedAt-trustedAt_;
  const bool close=Backcountry::distanceMeters(trustedPoint_,point)<=CONFIG_GPS_JUMP_SLACK_METERS;
  if(close||(elapsed<CONFIG_GPS_REACQUIRE_MS&&plausible(trustedPoint_,point,elapsed,trustedSpeed_,speedMps))){
    trust(point,receivedAt,speedMps);return Decision::Trusted;
  }
  if(!pending_||!plausible(pendingPoint_,point,receivedAt-pendingAt_,pendingSpeed_,speedMps)){
    if(rejected_!=UINT32_MAX)++rejected_;
    pending_=true;pendingPoint_=point;pendingAt_=confirmedAt_=receivedAt;
    pendingSpeed_=speedMps;confirmations_=1;return Decision::Pending;
  }
  pendingPoint_=point;pendingAt_=receivedAt;pendingSpeed_=speedMps;
  if(uint32_t(receivedAt-confirmedAt_)>=CONFIG_GPS_CONFIRM_INTERVAL_MS){
    confirmedAt_=receivedAt;
    if(confirmations_<CONFIG_GPS_CONFIRM_FIXES)++confirmations_;
  }
  if(confirmations_>=CONFIG_GPS_CONFIRM_FIXES){
    trust(point,receivedAt,speedMps);return Decision::Reacquired;
  }
  if(rejected_!=UINT32_MAX)++rejected_;
  return Decision::Pending;
}
