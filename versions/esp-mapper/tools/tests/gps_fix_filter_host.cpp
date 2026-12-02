#include "GpsFixFilter.h"
#include <cassert>
#include <cstdio>

using Decision=GpsFixFilter::Decision;
static unsigned checks=0;
static void require(bool value){++checks;assert(value);}
static GeoPoint north(float meters){return {37000000+(int32_t)lround(meters/0.111195f),-122000000};}
int main(){
  GpsFixFilter walking;
  require(walking.sample(north(0),1000,0)==Decision::Trusted);
  for(uint32_t second=2;second<100;++second)
    require(walking.sample(north((second-1)*1.5f),second*1000,1.5f)==Decision::Trusted);
  require(walking.fresh(99000+CONFIG_GPS_STALE_MS-1));
  require(!walking.fresh(99000+CONFIG_GPS_STALE_MS));

  GpsFixFilter spike;
  require(spike.sample(north(0),1000,0)==Decision::Trusted);
  require(spike.sample(north(500),2000,0)==Decision::Pending);
  require(spike.age(2000)==1000&&spike.rejectedCount()==1);
  require(spike.sample(north(1),3000,0)==Decision::Trusted);
  require(spike.age(3000)==0); // Return to the trusted cluster cancels the spike.

  GpsFixFilter relocate;
  relocate.sample(north(0),0,0);
  require(relocate.sample(north(500),1000,0)==Decision::Pending);
  for(unsigned i=0;i<10;++i)
    require(relocate.sample(north(500),1000,0)==Decision::Pending);
  require(relocate.sample(north(501),2000,0)==Decision::Pending);
  require(relocate.sample(north(502),3000,0)==Decision::Reacquired);
  require(relocate.age(3000)==0&&relocate.fresh(3000));

  GpsFixFilter jumping;
  jumping.sample(north(0),0,0);
  for(uint32_t second=1;second<10;++second)
    require(jumping.sample(north(second*500),second*1000,0)==Decision::Pending);
  require(!jumping.fresh(9000)); // Wildly changing candidates never confirm.

  GpsFixFilter vehicle;
  vehicle.sample(north(0),0,30);
  for(uint32_t second=1;second<10;++second)
    require(vehicle.sample(north(second*30),second*1000,30)==Decision::Trusted);
  require(vehicle.sample(north(2000),CONFIG_GPS_REACQUIRE_MS+10000,30)==Decision::Pending);
  require(vehicle.sample(north(2030),CONFIG_GPS_REACQUIRE_MS+11000,30)==Decision::Pending);
  require(vehicle.sample(north(2060),CONFIG_GPS_REACQUIRE_MS+12000,30)==Decision::Reacquired);

  GpsFixFilter speedUnknown;
  speedUnknown.sample(north(0),0);
  require(speedUnknown.sample(north(55),1000)==Decision::Trusted);
  require(speedUnknown.sample(north(1000),2000,NAN)==Decision::Pending);
  require(speedUnknown.sample(north(2000),3000,INFINITY)==Decision::Pending);
  require(speedUnknown.sample(north(3000),4000,-1)==Decision::Pending);
  require(speedUnknown.sample(north(4000),5000,1000)==Decision::Pending);

  GpsFixFilter invalid;
  require(invalid.sample({91000000,0},0)==Decision::Invalid&&!invalid.fresh(0));
  require(invalid.sample({0,181000000},1000)==Decision::Invalid);
  require(invalid.sample({-90000001,0},2000)==Decision::Invalid);
  require(invalid.rejectedCount()==3);
  require(invalid.sample(north(0),3000,0)==Decision::Trusted);

  GpsFixFilter wrap;
  require(wrap.sample(north(0),0xffffff00UL,0)==Decision::Trusted);
  require(wrap.sample(north(1),200,0)==Decision::Trusted);
  require(wrap.age(300)==100&&wrap.fresh(300));
  require(wrap.sample(north(500),1200,0)==Decision::Pending);
  require(wrap.sample(north(501),2200,0)==Decision::Pending);
  require(wrap.sample(north(502),3200,0)==Decision::Reacquired);

  GpsFixFilter dateline;
  require(dateline.sample({0,179999000},0,30)==Decision::Trusted);
  require(dateline.sample({0,-179999000},10000,30)==Decision::Trusted);
  GpsFixFilter pole;
  require(pole.sample({90000000,-180000000},0,0)==Decision::Trusted);
  require(pole.sample({90000000,180000000},1000,0)==Decision::Trusted);
  printf("GPS fix filter: %u checks passed\n",checks);
}
