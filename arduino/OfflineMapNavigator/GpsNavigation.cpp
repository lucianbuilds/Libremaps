#include "GpsNavigation.h"
#include "BackcountryTools.h"

float GpsNavigation::receiverSpeedKmph(){
  if(!receiver_.speed.isValid()||receiver_.speed.age()>=CONFIG_GPS_SPEED_STALE_MS)return NAN;
  const float value=receiver_.speed.kmph();
  return isfinite(value)&&value>=0&&value<=CONFIG_GPS_MAX_SPEED_MPS*3.6f?value:NAN;
}
float GpsNavigation::speedKmph() const {
  return live()&&uint32_t(millis()-speedAt_)<CONFIG_GPS_SPEED_STALE_MS?speed_:NAN;
}
float GpsNavigation::courseDegrees() const {
  return live()&&uint32_t(millis()-courseAt_)<CONFIG_GPS_STALE_MS?course_:NAN;
}
float GpsNavigation::altitudeMeters() const {
  return live()&&uint32_t(millis()-altitudeAt_)<CONFIG_GPS_STALE_MS?altitude_:NAN;
}
float GpsNavigation::hdop() const {
  return live()&&uint32_t(millis()-hdopAt_)<CONFIG_GPS_STALE_MS?hdop_:NAN;
}
float GpsNavigation::pdop() const {
  return live()&&uint32_t(millis()-hdopAt_)<CONFIG_GPS_STALE_MS?pdop_:NAN;
}
int GpsNavigation::satellites() const {
  return live()&&uint32_t(millis()-satellitesAt_)<CONFIG_GPS_STALE_MS?satellites_:-1;
}
bool GpsNavigation::utc(Utc &value) const {
  if(!live()||!utcValid_||uint32_t(millis()-dateAt_)>=CONFIG_GPS_STALE_MS||
     uint32_t(millis()-timeAt_)>=CONFIG_GPS_STALE_MS)return false;
  value=utc_;return true;
}
uint32_t GpsNavigation::utcTimeValue() const {
  Utc value;
  return utc(value)?(value.hour*10000UL+value.minute*100UL+value.second)*100UL:0;
}
uint32_t GpsNavigation::utcDateValue() const {
  Utc value;
  return utc(value)?value.day*10000UL+value.month*100UL+value.year%100:0;
}
uint32_t GpsNavigation::utcEpoch()const{
  Utc t;if(!utc(t))return 0;uint32_t days=0;
  auto leap=[](int y){return y%4==0&&(y%100!=0||y%400==0);};
  for(int y=1970;y<t.year;++y)days+=365+leap(y);
  const int months[]={31,28,31,30,31,30,31,31,30,31,30,31};
  for(int m=1;m<t.month;++m)days+=months[m-1]+(m==2&&leap(t.year));
  return (days+t.day-1)*86400UL+t.hour*3600UL+t.minute*60UL+t.second;
}
GpsNavigation::Update GpsNavigation::poll(){
  Update result;result.point=position_;
  if(gateway_){
    GatewayGps::Sample s;if(!gateway_->take(s))return result;
    if(!s.valid||!gateway_->live(millis())){result.rejectionChanged=rejected_;rejected_=false;utcValid_=false;return result;}
    const bool hadFix=filter_.hasTrustedFix();
    if(s.reset){filter_=GpsFixFilter{};motion_=GpsMotionFilter{};}
    const float speed=isfinite(s.speed)&&s.speed<=CONFIG_GPS_MAX_SPEED_MPS*3.6f?s.speed:NAN;
    const bool interrupted=s.gap||(filter_.hasTrustedFix()&&filter_.age(s.receivedAt)>=CONFIG_TRACK_MAX_FIX_GAP_MS);
    result.received=true;const auto decision=filter_.sample(s.point,s.receivedAt,speed/3.6f);
    const bool rejected=decision==GpsFixFilter::Decision::Pending||decision==GpsFixFilter::Decision::Invalid;
    result.rejectionChanged=rejected!=rejected_;rejected_=rejected;
    result.reacquired=decision==GpsFixFilter::Decision::Reacquired;if(rejected)return result;
    result.trackGap=hadFix&&(interrupted||result.reacquired);binary_=false;
    position_=result.point=motion_.sample(s.point,speed,s.receivedAt,result.trackGap);
    speed_=speed;if(motion_.held()&&isfinite(speed_))speed_=0;
    course_=s.course;altitude_=s.altitude;hdop_=s.hdop;pdop_=s.pdop;satellites_=s.satellites;
    speedAt_=courseAt_=altitudeAt_=hdopAt_=satellitesAt_=dateAt_=timeAt_=s.receivedAt;
    uint32_t days=s.epoch/86400UL,seconds=s.epoch%86400UL;int year=1970,month=1;
    auto leap=[](int y){return y%4==0&&(y%100!=0||y%400==0);};
    while(days>=uint32_t(365+leap(year)))days-=365+leap(year++);
    const int months[]={31,28,31,30,31,30,31,31,30,31,30,31};
    while(days>=uint32_t(months[month-1]+(month==2&&leap(year)))){days-=months[month-1]+(month==2&&leap(year));++month;}
    utc_={year,month,int(days+1),int(seconds/3600),int((seconds/60)%60),int(seconds%60)};utcValid_=true;
    return result;
  }
  UbxReceiver::Sample ubx;
  if(ubx_&&ubx_->take(ubx)){
    if(uint32_t(millis()-ubx.receivedAt)>=CONFIG_GPS_STALE_MS)return result;
    const bool interrupted=filter_.hasTrustedFix()&&filter_.age(ubx.receivedAt)>=CONFIG_TRACK_MAX_FIX_GAP_MS;
    result.received=true;
    const auto decision=filter_.sample(ubx.positionValid?ubx.point:GeoPoint{91000000,0},
                                       ubx.receivedAt,ubx.speedKmph/3.6f);
    const bool rejected=decision==GpsFixFilter::Decision::Pending||decision==GpsFixFilter::Decision::Invalid;
    result.rejectionChanged=rejected!=rejected_;rejected_=rejected;
    result.reacquired=decision==GpsFixFilter::Decision::Reacquired;
    if(rejected)return result;
    result.trackGap=interrupted||result.reacquired;
    binary_=true;position_=result.point=motion_.sample(ubx.point,ubx.speedKmph,ubx.receivedAt,result.trackGap);
    speed_=ubx.speedKmph;course_=ubx.course;altitude_=ubx.altitude;
    if(motion_.held()&&isfinite(speed_))speed_=0;
    hdop_=NAN;pdop_=ubx.pdop;satellites_=ubx.satellites;
    speedAt_=courseAt_=altitudeAt_=hdopAt_=satellitesAt_=dateAt_=timeAt_=ubx.receivedAt;
    utcValid_=ubx.utcValid;utc_={ubx.year,ubx.month,ubx.day,ubx.hour,ubx.minute,ubx.second};
    return result;
  }
  if(ubx_&&ubx_->active()){
    // Prefer coherent NAV-PVT while it is arriving. Consume mixed NMEA updates
    // so a later fallback cannot replay positions from an earlier binary epoch.
    if(receiver_.location.isUpdated()){receiver_.location.lat();receiver_.location.lng();}
    return result;
  }
  auto &location=receiver_.location;
  if(!location.isValid()||!location.isUpdated()||location.age()>=CONFIG_GPS_STALE_MS)return result;
  result.received=true;
  const uint32_t receivedAt=millis()-location.age();
  const bool interrupted=filter_.hasTrustedFix()&&filter_.age(receivedAt)>=CONFIG_TRACK_MAX_FIX_GAP_MS;
  const double latitude=location.lat(),longitude=location.lng();
  GpsFixFilter::Decision decision;
  if(isfinite(latitude)&&isfinite(longitude)&&fabs(latitude)<=90&&fabs(longitude)<=180){
    result.point={(int32_t)lround(latitude*1e6),(int32_t)lround(longitude*1e6)};
    decision=filter_.sample(result.point,receivedAt,receiverSpeedKmph()/3.6f);
  }else{
    // Count malformed receiver positions without attempting an unsafe float
    // conversion or replacing the last trusted geographic coordinate.
    decision=filter_.sample({91000000,0},receivedAt);
  }
  const bool rejected=decision==GpsFixFilter::Decision::Pending||decision==GpsFixFilter::Decision::Invalid;
  result.rejectionChanged=rejected!=rejected_;
  rejected_=rejected;result.reacquired=decision==GpsFixFilter::Decision::Reacquired;
  if(rejected)return result;
  result.trackGap=interrupted||result.reacquired;
  binary_=false;pdop_=NAN;
  position_=result.point=motion_.sample(result.point,receiverSpeedKmph(),receivedAt,result.trackGap);
  speed_=receiverSpeedKmph();speedAt_=millis()-receiver_.speed.age();
  if(motion_.held()&&isfinite(speed_))speed_=0;
  course_=receiver_.course.isValid()?receiver_.course.deg():NAN;
  courseAt_=millis()-receiver_.course.age();
  if(!isfinite(course_)||course_<0||course_>360)course_=NAN;
  else course_=Backcountry::normalizeHeading(course_);
  altitude_=receiver_.altitude.isValid()?receiver_.altitude.meters():NAN;
  altitudeAt_=millis()-receiver_.altitude.age();
  if(!isfinite(altitude_)||altitude_<-12000||altitude_>12000)altitude_=NAN;
  hdop_=receiver_.hdop.isValid()?receiver_.hdop.hdop():NAN;
  hdopAt_=millis()-receiver_.hdop.age();
  if(!isfinite(hdop_)||hdop_<=0)hdop_=NAN;
  satellites_=receiver_.satellites.isValid()&&receiver_.satellites.value()<=255?
    (int)receiver_.satellites.value():-1;
  satellitesAt_=millis()-receiver_.satellites.age();
  utcValid_=receiver_.date.isValid()&&receiver_.time.isValid();
  dateAt_=millis()-receiver_.date.age();timeAt_=millis()-receiver_.time.age();
  if(utcValid_){
    utc_={(int)receiver_.date.year(),(int)receiver_.date.month(),(int)receiver_.date.day(),
          (int)receiver_.time.hour(),(int)receiver_.time.minute(),(int)receiver_.time.second()};
    const bool leap=utc_.year%4==0&&(utc_.year%100!=0||utc_.year%400==0);
    const int days[]={31,28+(int)leap,31,30,31,30,31,31,30,31,30,31};
    utcValid_=utc_.year>=1980&&utc_.year<=2099&&utc_.month>=1&&utc_.month<=12&&
      utc_.day>=1&&utc_.day<=days[utc_.month-1]&&utc_.hour>=0&&utc_.hour<24&&
      utc_.minute>=0&&utc_.minute<60&&utc_.second>=0&&utc_.second<60;
  }
  return result;
}
