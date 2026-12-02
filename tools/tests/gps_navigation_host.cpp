#include "GpsNavigation.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

static unsigned checks=0;
#define require(value) do { ++checks; assert(value); } while (0)
static std::string sentence(const std::string &body){
  unsigned checksum=0;for(char c:body)checksum^=(unsigned char)c;
  char tail[8];snprintf(tail,sizeof(tail),"*%02X\r\n",checksum);
  return "$"+body+tail;
}
static void feed(TinyGPSPlus &gps,const std::string &body){for(char c:sentence(body))gps.encode(c);}
static void fixes(TinyGPSPlus &gps,const char *latitude,const char *altitude="100.0",
                  const char *speed="0.0",const char *course="0.0"){
  feed(gps,std::string("GPRMC,120000.000,A,")+latitude+",N,12200.000,W,"+speed+","+course+",041026,,,A");
  feed(gps,std::string("GPGGA,120000.000,")+latitude+",N,12200.000,W,1,08,0.8,"+altitude+",M,0.0,M,,");
}
int main(){
  hostMillis=1000;TinyGPSPlus raw;GpsNavigation nav(raw);
  require(!nav.poll().received&&!nav.live());
  fixes(raw,"3700.000");const auto initial=nav.poll();
  require(initial.received&&!initial.rejectionChanged&&!initial.reacquired&&nav.live());
  require(initial.point.latE6==37000000&&initial.point.lonE6==-122000000);
  require(nav.position().latE6==37000000&&nav.speedKmph()==0&&nav.courseDegrees()==0&&nav.altitudeMeters()==100);
  require(!raw.location.isUpdated()&&!nav.poll().received); // Consume each update once.
  GpsNavigation::Utc utc;
  require(nav.utc(utc)&&utc.year==2026&&utc.month==10&&utc.day==4&&utc.hour==12);
  require(nav.utcTimeValue()==12000000&&nav.utcDateValue()==41026);
  require(nav.satellites()==8&&fabs(nav.hdop()-0.8f)<0.001f);

  advanceMillis(1000);fixes(raw,"3710.000","2000.0","0.0","180.0");
  // Mimic a cooperative receive call during rendering: raw parser has new
  // fields, but none of them may leak into the trusted navigation snapshot.
  require(nav.position().latE6==37000000&&nav.altitudeMeters()==100&&nav.courseDegrees()==0);
  const auto spike=nav.poll();
  require(spike.received&&spike.rejectionChanged&&nav.rejected()&&!nav.live());
  require(nav.utcTimeValue()==0&&nav.utcDateValue()==0);
  require(nav.position().latE6==37000000&&nav.age()==1000);
  require(isnan(nav.speedKmph())&&isnan(nav.courseDegrees())&&isnan(nav.altitudeMeters()));
  require(!nav.utc(utc)&&nav.satellites()==-1&&isnan(nav.hdop()));
  const auto rejected=nav.rejectedCount();
  for(int i=0;i<10;++i)require(!nav.poll().received&&nav.rejectedCount()==rejected);

  advanceMillis(1000);fixes(raw,"3700.001","105.0");const auto returned=nav.poll();
  require(returned.received&&returned.rejectionChanged&&!returned.reacquired&&nav.live());
  require(nav.position().latE6==37000000&&nav.driftHeld()&&nav.altitudeMeters()==105);
  advanceMillis(CONFIG_GPS_SPEED_STALE_MS+10);
  feed(raw,"GPGGA,120003.000,3700.002,N,12200.000,W,1,08,0.8,110.0,M,0.0,M,,");
  require(nav.poll().received&&nav.live()&&isnan(nav.speedKmph())&&nav.altitudeMeters()==110);
  advanceMillis(CONFIG_GPS_STALE_MS);
  require(!nav.poll().received&&!nav.live()&&isnan(nav.altitudeMeters()));
  require(!nav.utc(utc)&&nav.satellites()==-1&&isnan(nav.hdop()));

  fixes(raw,"3700.003","115.0","2.0","360.0");nav.poll();
  require(nav.live()&&nav.courseDegrees()==0&&fabs(nav.speedKmph()-3.704f)<0.001f);
  const GeoPoint before=nav.position();
  std::string bad=sentence("GPRMC,120004.000,A,3710.000,N,12200.000,W,0.0,180.0,041026,,,A");
  bad[bad.size()-4]=bad[bad.size()-4]=='0'?'1':'0'; // Corrupt checksum, not body.
  for(char c:bad)raw.encode(c);
  require(!nav.poll().received&&nav.position().latE6==before.latE6&&raw.failedChecksum()==1);
  advanceMillis(1000);fixes(raw,"9100.000");
  require(nav.poll().rejectionChanged&&nav.rejected()&&!nav.live()&&nav.position().latE6==before.latE6);

  advanceMillis(1000);fixes(raw,"3710.000","2000.0");
  require(!nav.poll().reacquired&&nav.rejected());
  advanceMillis(1000);fixes(raw,"3710.001","2001.0");
  require(!nav.poll().reacquired&&nav.rejected());
  advanceMillis(1000);fixes(raw,"3710.002","2002.0");
  const auto recovered=nav.poll();
  require(recovered.reacquired&&recovered.rejectionChanged&&nav.live());
  require(nav.position().latE6>37166000&&nav.altitudeMeters()==2002);
  advanceMillis(CONFIG_GPS_STALE_MS);
  feed(raw,"GPRMC,120010.000,V,,,,,,,041026,,,N");
  require(!nav.poll().received&&!nav.live()); // Invalid-fix sentences cannot refresh trust.

  // GGA-only receivers may retain a formerly valid RMC date forever. Do not
  // publish that old date as today's sunrise/sunset, or old GGA health values.
  fixes(raw,"3710.003");nav.poll();require(nav.utc(utc));
  advanceMillis(CONFIG_GPS_STALE_MS+1);
  feed(raw,"GPGGA,120020.000,3710.003,N,12200.000,W,1,08,0.8,2002.0,M,0.0,M,,");
  require(nav.poll().received&&nav.live()&&!nav.utc(utc));
  require(nav.utcTimeValue()==0&&nav.utcDateValue()==0);
  require(nav.satellites()==8&&isfinite(nav.hdop()));
  advanceMillis(CONFIG_GPS_STALE_MS+1);
  feed(raw,"GPRMC,120030.000,A,3710.003,N,12200.000,W,0.0,0.0,041026,,,A");
  require(nav.poll().received&&nav.utc(utc)&&nav.satellites()==-1&&isnan(nav.hdop()));
  feed(raw,"GPRMC,120030.000,A,3710.003,N,12200.000,W,0.0,0.0,310226,,,A");
  nav.poll();require(!nav.utc(utc)); // Parser validity does not validate the calendar.
  feed(raw,"GPRMC,120030.000,A,3710.003,N,12200.000,W,0.0,0.0,290224,,,A");
  nav.poll();require(nav.utc(utc)&&utc.day==29&&utc.month==2&&utc.year==2024);
  require(nav.utcDateValue()==290224&&nav.utcTimeValue()==12003000);
  feed(raw,"GPRMC,246000.000,A,3710.003,N,12200.000,W,0.0,0.0,041026,,,A");
  nav.poll();require(!nav.utc(utc));
  // Recovery at the same coordinate still represents an unknown traveled
  // path after a long outage, not just a large geographic jump.
  advanceMillis(CONFIG_TRACK_MAX_FIX_GAP_MS);fixes(raw,"3710.003");
  const auto longOutage=nav.poll();
  require(longOutage.received&&longOutage.trackGap&&!longOutage.reacquired&&nav.live());
  advanceMillis(1000);fixes(raw,"3710.003");require(!nav.poll().trackGap);
  advanceMillis(CONFIG_TRACK_MAX_FIX_GAP_MS-1);fixes(raw,"3710.003");
  require(!nav.poll().trackGap); // The configured boundary is exact.
  printf("GPS navigation / real TinyGPSPlus parser: %u checks passed\n",checks);
}
