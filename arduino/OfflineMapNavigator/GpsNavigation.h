#pragma once
#include <TinyGPSPlus.h>
#include "GpsFixFilter.h"
#include "GpsMotionFilter.h"
#include "UbxReceiver.h"
#include "GatewayGps.h"

// Converts parsed receiver fields into one coherent, trusted navigation sample.
// Receiving bytes never mutates this snapshot: poll() belongs to the main loop.
class GpsNavigation {
 public:
  struct Update {
    bool received=false,rejectionChanged=false,reacquired=false,trackGap=false;
    GeoPoint point{};
  };
  struct Utc {
    int year=0,month=0,day=0,hour=0,minute=0,second=0;
  };
  explicit GpsNavigation(TinyGPSPlus &receiver,UbxReceiver *ubx=nullptr):receiver_(receiver),ubx_(ubx){}
  Update poll();
  void reset(){filter_=GpsFixFilter{};motion_=GpsMotionFilter{};rejected_=false;utcValid_=binary_=false;}
  void useGateway(GatewayGps *gateway){
    gateway_=gateway;reset();
    if(receiver_.location.isUpdated()){receiver_.location.lat();receiver_.location.lng();}
  }
  bool gatewaySource()const{return gateway_!=nullptr;}
  bool live() const { return !rejected_&&filter_.fresh(millis())&&(!gateway_||gateway_->live(millis())); }
  bool rejected() const { return rejected_; }
  uint32_t age() const { return filter_.age(millis()); }
  uint32_t rejectedCount() const { return filter_.rejectedCount(); }
  const GeoPoint &position() const { return position_; }
  float speedKmph() const;
  float courseDegrees() const;
  float altitudeMeters() const;
  float hdop() const;
  float pdop() const;
  bool binarySource() const {return binary_;}
  bool driftHeld() const {return motion_.held();}
  int satellites() const;
  bool utc(Utc &value) const;
  uint32_t utcTimeValue() const; // HHMMSS00, or zero when UTC is unavailable.
  uint32_t utcDateValue() const; // DDMMYY, or zero when UTC is unavailable.
  uint32_t utcEpoch() const; // Real UTC epoch seconds, never HHMMSS00.
 private:
  float receiverSpeedKmph();
  TinyGPSPlus &receiver_;
  UbxReceiver *ubx_=nullptr;
  GatewayGps *gateway_=nullptr;
  bool binary_=false;
  float pdop_=NAN;
  GpsFixFilter filter_;
  GpsMotionFilter motion_;
  GeoPoint position_{};
  bool rejected_=false;
  float speed_=NAN,course_=NAN,altitude_=NAN;
  uint32_t speedAt_=0,courseAt_=0,altitudeAt_=0;
  float hdop_=NAN;
  int satellites_=-1;
  uint32_t hdopAt_=0,satellitesAt_=0,dateAt_=0,timeAt_=0;
  Utc utc_{};
  bool utcValid_=false;
};
