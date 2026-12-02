#pragma once
#include <Arduino.h>
#include "MapTypes.h"
#include "config.h"

// A plausibility gate, not an accuracy estimator. Distinct received fixes only;
// polling an unchanged fix must never advance a pending confirmation sequence.
class GpsFixFilter {
  static_assert(CONFIG_GPS_CONFIRM_FIXES>=2&&CONFIG_GPS_CONFIRM_FIXES<=255,
                "GPS confirmation count must be between 2 and 255");
  static_assert(CONFIG_GPS_CONFIRM_INTERVAL_MS>0&&CONFIG_GPS_REACQUIRE_MS>CONFIG_GPS_STALE_MS,
                "GPS confirmation timing must be positive and reacquire longer than stale time");
  static_assert(CONFIG_GPS_MAX_SPEED_MPS>0&&CONFIG_GPS_SPEED_MARGIN_MPS>=0&&CONFIG_GPS_JUMP_SLACK_METERS>0,
                "GPS plausibility speed/slack must be positive");
 public:
  enum class Decision : uint8_t { Invalid, Trusted, Pending, Reacquired };
  Decision sample(const GeoPoint &point,uint32_t receivedAt,float speedMps=NAN);
  // Last trusted sample age; callers must also reject a latest Pending/Invalid
  // decision before using it as a current live navigation position.
  bool fresh(uint32_t now) const {
    return trusted_&&uint32_t(now-trustedAt_)<CONFIG_GPS_STALE_MS;
  }
  uint32_t age(uint32_t now) const { return trusted_?uint32_t(now-trustedAt_):UINT32_MAX; }
  uint32_t rejectedCount() const { return rejected_; }
  bool hasTrustedFix() const { return trusted_; }
 private:
  bool trusted_=false,pending_=false;
  GeoPoint trustedPoint_{},pendingPoint_{};
  uint32_t trustedAt_=0,pendingAt_=0,confirmedAt_=0;
  uint32_t rejected_=0;
  uint8_t confirmations_=0;
  float trustedSpeed_=NAN,pendingSpeed_=NAN;
  bool plausible(const GeoPoint &a,const GeoPoint &b,uint32_t elapsed,float firstSpeed,float secondSpeed) const;
  void trust(const GeoPoint &point,uint32_t at,float speed);
};
