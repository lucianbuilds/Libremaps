#include "DrivingDashboard.h"
#include <cassert>
#include <iostream>
int main(){
  DrivingTrip trip;
  assert(!isfinite(trip.averageKmph()));
  trip.sample(0,36);trip.sample(1000,36);
  assert(fabs(trip.meters-10)<0.001&&trip.movingMs==1000&&trip.peakKmph==36);
  assert(fabs(trip.averageKmph()-36)<0.001);
  trip.pause();trip.sample(2000,72);assert(trip.meters==10);
  trip.sample(3000,NAN);trip.sample(4000,72);assert(trip.meters==10);
  trip.sample(10000,72);assert(trip.meters==10); // No bridging a stale-fix gap.
  trip.sample(11000,0);trip.sample(12000,0);assert(trip.meters==10);
  trip.reset();assert(trip.meters==0&&trip.movingMs==0&&trip.peakKmph==0);
  trip.sample(UINT32_MAX-499,36);trip.sample(500,36);
  assert(fabs(trip.meters-10)<0.001); // millis rollover.
  for(auto dimensions:{DrivingDashboard::Layout{480,320},DrivingDashboard::Layout{320,480},DrivingDashboard::Layout{480,296},DrivingDashboard::Layout{320,456}}){
    assert(dimensions.contentHeight()>150&&dimensions.columnWidth()>140);
    assert(dimensions.bottomAction(0,dimensions.footer())==-1);
    for(int col=0;col<4;++col){int x=8+col*(dimensions.width-16)/4+10;assert(dimensions.bottomAction(x,dimensions.footer()+20)==col);}
    assert(dimensions.bottomAction(20,dimensions.height-10)==-1);
    assert(dimensions.bottomAction(20,dimensions.footer()-1)==-1);
  }
  assert(DrivingDashboard::next(0,-1)==5&&DrivingDashboard::next(5,1)==0);
  std::cout<<"Driving trip / dashboard layout checks passed\n";
}
