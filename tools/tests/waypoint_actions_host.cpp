#include "NavigationData.h"
#include <cassert>
#include <string>
#include <iostream>
int main(){
  fs::FS card;NavigationData nav(card);assert(nav.loadWaypoints());
  GeoPoint a{37800000,-122250000},b{37801000,-122250000},moved{37802000,-122260000};
  assert(nav.saveWaypoint(NavigationData::WaypointType::Camp,a,"Alpha",1));
  assert(nav.saveWaypoint(NavigationData::WaypointType::Water,b,"Lake",2));
  const auto original=card.bytes("/waypoints/saved.csv");
  assert(nav.editWaypoint(0,"Renamed",&moved,true));
  assert(nav.waypointCount==2&&nav.waypoints[0].favorite&&nav.waypoints[0].point.latE6==moved.latE6&&std::string(nav.waypoints[0].label)=="Renamed");
  NavigationData reload(card);assert(reload.loadWaypoints()&&reload.waypoints[0].favorite);
  const auto state=card.bytes("/waypoints/.state.bin");
  card.failNextWrite=0;assert(!reload.editWaypoint(0,"Failed",nullptr,false));assert(card.bytes("/waypoints/.state.bin")==state);
  assert(reload.loadWaypoints()&&std::string(reload.waypoints[0].label)=="Renamed");
  card.failRenameTarget="/waypoints/.state.bin";assert(!reload.editWaypoint(0,"Failed rename",nullptr,false));assert(card.bytes("/waypoints/.state.bin")==state);
  assert(reload.removeWaypoint(0,true));assert(card.exists("/waypoints/.hidden.bin")&&reload.waypointCount==1&&std::string(reload.waypoints[0].label)=="Lake");
  NavigationData hidden(card);assert(hidden.loadWaypoints()&&hidden.waypointCount==1);assert(hidden.removeWaypoint(0,false));
  assert(hidden.waypointCount==0&&hidden.loadWaypoints()&&hidden.waypointCount==0);
  assert(hidden.setHome(a,"Home",3));assert(hidden.editWaypoint(0,"Favorite home",&moved,true));assert(hidden.homeValid&&hidden.home.favorite&&hidden.home.point.latE6==moved.latE6);
  assert(hidden.removeWaypoint(0,true)&&!hidden.homeValid&&hidden.waypointCount==0);
  assert(hidden.loadWaypoints()&&!hidden.homeValid&&hidden.waypointCount==0);
  assert(hidden.setHome(b,"New home",4));assert(hidden.loadWaypoints()&&hidden.homeValid&&std::string(hidden.home.label)=="New home");
  assert(hidden.removeWaypoint(0,true));
  if(!hidden.setHome(b,"New home",4)){std::cerr<<"recreate home failed: "<<hidden.lastError<<"\n";assert(false);}
  bool loadedHome=hidden.loadWaypoints();if(!loadedHome||!hidden.homeValid)std::cerr<<"home reload "<<loadedHome<<" valid "<<hidden.homeValid<<" id "<<hidden.home.recordId<<" raw="<<card.bytes("/waypoints/home.csv")<<" error="<<hidden.lastError<<"\n";
  assert(loadedHome&&hidden.homeValid);
  assert(card.bytes("/waypoints/saved.csv")==original);
  fs::FS duplicates;NavigationData dup(duplicates);assert(dup.loadWaypoints());
  assert(dup.saveWaypoint(NavigationData::WaypointType::Camp,a,"Same",1)&&dup.saveWaypoint(NavigationData::WaypointType::Camp,a,"Same",1));
  assert(dup.removeWaypoint(0,true)&&dup.waypointCount==1&&dup.loadWaypoints()&&dup.waypointCount==1);
  std::cout<<"Waypoint rename / move / favorite / delete / hidden archive checks passed\n";
}
