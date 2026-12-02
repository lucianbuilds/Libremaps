#include "CameraAlerts.h"
#include <cassert>
#include <iostream>
#include <string>
std::string tile(double lat,double lon){
  std::string out="FLCAM001";out.append((char*)&lat,8);out.append((char*)&lon,8);out.append(32,'x');return out;
}
unsigned scan(CameraAlerts &alerts,fs::FS &card,double lat,double lon,uint32_t now){
  for(unsigned i=0;i<100;++i)if(alerts.poll(card,lat,lon,now))return i+1;
  assert(false);return 0;
}
int main(){
  fs::FS card;card.mkdir("/cameras/v1");card.mkdir("/speed-cameras/v1");
  card.put("/cameras/v1/378/-1223.bin",tile(37.8,-122.25));
  card.put("/speed-cameras/v1/378/-1223.bin",tile(37.8001,-122.25));
  CameraAlerts alerts;scan(alerts,card,37.8001,-122.25,3000);
  assert(alerts.available&&!alerts.failed&&alerts.count==2);
  assert(!alerts.visible[0].speed&&alerts.visible[1].speed&&alerts.visible[0].name[31]==0);
  alerts.evaluate(37.8001,-122.25);assert(alerts.nearest==1&&alerts.pending==1);
  const uint32_t originalGeneration=alerts.generation;
  scan(alerts,card,37.8001,-122.25,6000);assert(alerts.generation==originalGeneration);
  auto camera=alerts.visible[0];alerts.acknowledge(camera);assert(alerts.heard(camera));
  alerts.rearm(37.8001,-122.25);assert(alerts.heard(camera));
  alerts.pause();assert(alerts.count==0);assert(alerts.heard(camera));
  alerts.rearm(37.82,-122.25);assert(!alerts.heard(camera));
  card.put("/cameras/v1/378/-1223.bin","broken");scan(alerts,card,37.8,-122.25,9000);
  assert(alerts.failed&&!alerts.available&&alerts.count==0);
  fs::FS empty;CameraAlerts missing;scan(missing,empty,37.8,-122.25,3000);
  assert(!missing.available&&!missing.count);
  fs::FS edge;edge.mkdir("/cameras/v1");edge.put("/cameras/v1/0/-1800.bin",tile(0,-179.999));
  CameraAlerts dateline;scan(dateline,edge,0,179.999,3000);assert(dateline.count==1);
  fs::FS dense;dense.mkdir("/cameras/v1");std::string records="FLCAM001";
  for(int i=79;i>=0;--i)records+=tile(37.80001+i*0.00001,-122.25).substr(8);
  dense.put("/cameras/v1/378/-1223.bin",records);CameraAlerts bounded;
  scan(bounded,dense,37.8,-122.25,3000);assert(bounded.count==64&&bounded.overflow);
  bounded.evaluate(37.8,-122.25);for(unsigned i=0;i<bounded.count;++i)assert(bounded.meters[i]<73);
  assert(!bounded.poll(dense,37.8,-122.25,3001));
  fs::FS wrong;wrong.mkdir("/cameras/v1");wrong.put("/cameras/v1/378/-1223.bin",tile(38.1,-122.25));
  CameraAlerts misplaced;scan(misplaced,wrong,37.8,-122.25,3000);assert(misplaced.failed&&!misplaced.count);
  card.put("/cameras/v1/378/-1223.bin",tile(37.8,-122.25));
  CameraAlerts moved;scan(moved,card,37.8,-122.25,3000);
  moved.evaluate(37.82,-122.25);assert(moved.count==0&&moved.pending==-1);
  CameraAlerts underway;assert(!underway.poll(card,37.8,-122.25,3000));
  underway.evaluate(37.82,-122.25);assert(underway.count==0&&underway.pending==-1);
  fs::FS shortRead;shortRead.mkdir("/cameras/v1");shortRead.put("/cameras/v1/378/-1223.bin",tile(37.8,-122.25));shortRead.failReadAfter=10;
  CameraAlerts io;scan(io,shortRead,37.8,-122.25,3000);assert(io.failed&&!io.count);
  fs::FS changed;changed.mkdir("/cameras/v1");changed.put("/cameras/v1/378/-1223.bin",tile(37.81,-122.25));
  CameraAlerts immediate;assert(scan(immediate,changed,37.81,-122.25,3000)==2);assert(immediate.count==1);
  changed.put("/cameras/v1/378/-1223.bin","bad");
  assert(!immediate.poll(changed,37.81,-122.25,6000));
  assert(immediate.failed&&immediate.count==0&&immediate.pending==-1);
  fs::FS pole;pole.mkdir("/cameras/v1");pole.put("/cameras/v1/899/0.bin",tile(90,0));
  CameraAlerts polar;bool complete=false;
  for(int i=0;i<3700&&!complete;++i)complete=polar.poll(pole,90,0,3000);
  assert(complete&&polar.count==1); // All 3600 longitudes, once each.
  std::cout<<"camera alerts passed\n";
}
