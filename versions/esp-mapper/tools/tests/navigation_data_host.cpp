// Build the real NavigationData.cpp with /Itools/tests/host_support. The fake
// card injects byte-short writes and failed renames; navigation logic is real.
#include <iostream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "NavigationData.h"
#include "BackgroundService.h"
#include "BackcountryTools.h"

namespace {
int checks = 0;
void require(bool condition, const char *message) {
  ++checks;
  if (!condition) throw std::runtime_error(message);
}
bool equal(const GeoPoint &a, const GeoPoint &b) {
  return a.latE6 == b.latE6 && a.lonE6 == b.lonE6;
}

void persistenceTests() {
  fs::FS card; NavigationData nav(card);
  const GeoPoint a{37000100,-122000100}, b{37000200,-122000200};
  require(nav.setHome(a,"Trailhead",1), "initial home save");
  const std::string original = card.bytes("/waypoints/home.csv");
  card.failNextWrite = 8;
  require(!nav.setHome(b,"Camp",2), "short home write reports failure");
  require(card.bytes("/waypoints/home.csv") == original, "short write cannot erase home");
  require(equal(nav.home.point,a), "failed home save preserves RAM home");
  card.failRenameTarget = "/waypoints/home.csv";
  require(!nav.setHome(b,"Camp",2), "failed home publish reports failure");
  require(card.bytes("/waypoints/home.csv") == original, "failed publish rolls back home");
  require(card.rename("/waypoints/home.csv","/waypoints/home.csv.bak"), "simulate power loss after backup rename");
  card.put("/waypoints/home.csv.tmp","Home,unfinished");
  NavigationData restarted(card); restarted.loadWaypoints();
  require(restarted.homeValid && equal(restarted.home.point,a), "startup restores committed home backup");
  require(card.bytes("/waypoints/home.csv") == original, "home recovery restores original bytes");
  require(restarted.setHome(b,"Camp",2), "home update leaves previous committed backup");
  std::string corruptHome = card.bytes("/waypoints/home.csv");
  corruptHome[10] = corruptHome[10] == '3' ? '4' : '3';
  card.put("/waypoints/home.csv",corruptHome);
  NavigationData fallback(card); fallback.loadWaypoints();
  require(fallback.homeValid && equal(fallback.home.point,a), "corrupt home falls back to checked previous version");
  require(card.exists("/waypoints/home.csv.damaged_0"), "corrupt home bytes remain recoverable");
  card.failRenameTarget = "/waypoints/home.csv";
  require(!fallback.setHome(b,"Camp",2), "failed new save after CRC recovery still reports failure");
  NavigationData stillSaved(card); stillSaved.loadWaypoints();
  require(stillSaved.homeValid && equal(stillSaved.home.point,a), "publish failure cannot lose recovered good home");

  require(nav.saveWaypoint(NavigationData::WaypointType::Water,a,"Creek",3), "save typed waypoint");
  const std::string places = card.bytes(CONFIG_WAYPOINT_PATH);
  card.failNextWrite = 5;
  require(!nav.saveWaypoint(NavigationData::WaypointType::Camp,b,"Camp",4), "short waypoint copy reports failure");
  require(card.bytes(CONFIG_WAYPOINT_PATH) == places, "waypoint transaction keeps all previous places");
  require(nav.saveWaypoint(NavigationData::WaypointType::Camp,b,"Camp",4), "waypoint save after failed transaction");
  NavigationData loaded(card); loaded.loadWaypoints();
  require(loaded.waypointCount == 3, "typed waypoints and separate home reload");

  fs::FS legacy; legacy.put(CONFIG_WAYPOINT_PATH,"Old camp,37000100,-122000100,123\n");
  NavigationData old(legacy); old.loadWaypoints();
  require(old.waypointCount == 1 && equal(old.waypoints[0].point,a), "legacy waypoint format remains readable");
  require(old.saveWaypoint(NavigationData::WaypointType::Hazard,b,"Cliff",124), "append checked row beside legacy data");
  require(legacy.bytes(CONFIG_WAYPOINT_PATH).find("Old camp,") == 0, "transaction preserves legacy bytes");

  require(nav.saveWeatherNote("Rain after noon"), "initial weather save");
  card.failNextWrite = 3;
  require(!nav.saveWeatherNote("Storm all day"), "short weather write reports failure");
  require(card.bytes("/notes/weather.txt") == "Rain after noon", "short write cannot erase weather note");
  card.failRenameTarget = "/notes/weather.txt";
  require(!nav.saveWeatherNote("Storm all day"), "weather publish failure reports failure");
  char note[80]; require(nav.readWeatherNote(note,sizeof(note)) && !strcmp(note,"Rain after noon"),
                        "weather rollback remains readable");
}

void trackRecoveryTests() {
  fs::FS card;
  card.put(CONFIG_TRACK_LOG_PATH,"37000000,-122000000,1\n37000100,-122000000,2\n37000200,-122000000,3");
  NavigationData nav(card); nav.loadBreadcrumbs();
  require(nav.sourceBreadcrumbCount == 2, "unterminated power-loss tail is never a navigation point");
  require(nav.breadcrumbs[1].point.latE6 == 37000100, "last fully committed point retained");
  const std::string damaged = card.bytes(CONFIG_TRACK_LOG_PATH);
  require(nav.appendBreadcrumb({37000300,-122000000},4), "append repairs interrupted tail");
  require(card.bytes(std::string(CONFIG_TRACK_LOG_PATH)+".bak") == damaged, "damaged source preserved as backup");
  require(nav.breadcrumbs[2].breakBefore, "recovery marks unknown path as a break");
  NavigationData restarted(card); restarted.loadBreadcrumbs();
  require(restarted.sourceBreadcrumbCount == 3, "repaired checked track reloads");
  require(!restarted.beginBacktrack({37000300,-122000000},2), "backtrack refuses an invented connector after loss");

  fs::FS quotaCard; NavigationData quota(quotaCard);
  require(quota.appendBreadcrumb({37000000,-122000000},1), "first checked track point");
  quotaCard.failNextWrite = 9;
  require(!quota.appendBreadcrumb({37000100,-122000000},2), "partial append reports failure");
  require(quota.sourceBreadcrumbCount == 1, "partial append never reaches display data");
  require(quota.appendBreadcrumb({37000200,-122000000},3), "next append recovers partial write");
  NavigationData checked(quotaCard); checked.loadBreadcrumbs();
  require(checked.sourceBreadcrumbCount == 2 && checked.breadcrumbs[1].breakBefore,
          "partial write recovery cannot glue two CSV rows");

  std::string corrupt = quotaCard.bytes(CONFIG_TRACK_LOG_PATH);
  corrupt[1] = corrupt[1] == '7' ? '8' : '7';
  quotaCard.put(CONFIG_TRACK_LOG_PATH,corrupt);
  NavigationData corruptNav(quotaCard); corruptNav.loadBreadcrumbs();
  require(corruptNav.sourceBreadcrumbCount == 1, "CRC rejects changed coordinate bytes");

  fs::FS readOnlyRecovery;
  readOnlyRecovery.put(std::string(CONFIG_TRACK_LOG_PATH)+".bak",
      "37000000,-122000000,1\n37000100,-122000000,2\n");
  readOnlyRecovery.failRenameTarget = CONFIG_TRACK_LOG_PATH;
  NavigationData backupNav(readOnlyRecovery); backupNav.loadBreadcrumbs();
  require(backupNav.sourceBreadcrumbCount == 2, "failed filename recovery can still read committed backup");
  require(backupNav.beginBacktrack({37000100,-122000000},2) &&
          equal(backupNav.backtrackTarget(),{37000000,-122000000}),
          "readable backup remains usable for guidance when restore rename fails");
}

void fullBacktrackTests() {
  fs::FS card; NavigationData nav(card); std::vector<GeoPoint> actual;
  for (int i=0;i<1200;++i) {
    const GeoPoint point{37000000+i*60,-122000000+(i%2 ? 120:0)};
    actual.push_back(point);
    require(nav.appendBreadcrumb(point,(uint32_t)i+1,100.0f+i*0.01f), "record full switchback track");
  }
  require(nav.sourceBreadcrumbCount == actual.size(), "all source records counted");
  require(nav.breadcrumbCount <= NavigationData::MAX_BREADCRUMBS, "display cache stays bounded");
  require(equal(nav.breadcrumbs[0].point,actual.front()) &&
          equal(nav.breadcrumbs[nav.breadcrumbCount-1].point,actual.back()), "display cache keeps both endpoints");
  NavigationData reloaded(card); reloaded.loadBreadcrumbs();
  require(reloaded.sourceBreadcrumbCount == 1200, "all full records survive restart");
  require(reloaded.beginBacktrack(actual.back(),2), "begin full source backtrack");
  require(equal(reloaded.backtrackTarget(),actual[1198]), "first reverse target is the original prior point");
  require(fabs(reloaded.backtrackRemaining(actual.back())-reloaded.trackDistanceMeters)<0.5f,
          "initial remaining uses full source distance");
  for (int i=1198;i>0;--i) {
    require(equal(reloaded.backtrackTarget(),actual[i]), "reverse target follows every SD record, including omitted switchbacks");
    reloaded.updateBacktrack(actual[i],2);
  }
  require(equal(reloaded.backtrackTarget(),actual[0]), "reverse target reaches exact start");
  reloaded.updateBacktrack(actual[0],2);
  require(!reloaded.backtrackActive, "arrival at start completes backtrack");
  require(reloaded.beginBacktrack(actual.back(),2), "backtrack can restart from saved full source");
  File truncated = card.open(CONFIG_TRACK_LOG_PATH,FILE_WRITE); truncated.close();
  require(reloaded.updateBacktrack(actual[1198],2) && !reloaded.backtrackActive && reloaded.lastError[0],
          "active backtrack stops with an error when its source is truncated");
}

void gpxTests() {
  fs::FS card;
  card.put(CONFIG_ROUTE_PATH,"<?xml version='1.0'?><gpx><rte>"
    "<rtept lon='-122' lat='37'><ele>100</ele></rtept>"
    "<rtept lat='37' lon='-121.99'><ele>110</ele></rtept>"
    "<rtept lat='37' lon='-122'><ele>100</ele></rtept></rte></gpx>");
  NavigationData nav(card); require(nav.loadRoute(), "single quote and reordered GPX attrs load");
  const float turn = nav.route[1].cumulativeMeters;
  const GeoPoint returning{37000000,-121990100};
  const auto projection = nav.projectRoute(returning,turn,270);
  require(projection.valid && projection.traveledMeters>turn, "heading and continuity choose returning leg");
  require(projection.offRouteMeters<0.2f, "ambiguous progress does not inflate physical off-route distance");
  card.put(CONFIG_ROUTE_PATH,"<gpx><trk><trkseg><trkpt lat='37' lon='-122'/></trkseg>"
    "<trkseg><trkpt lat='38' lon='-122'/></trkseg></trk></gpx>");
  require(!nav.loadRoute(), "GPX without connected segments is rejected");

  std::ostringstream gpx; gpx << std::fixed << std::setprecision(6) << "<gpx><trk><trkseg>";
  for(int i=0;i<1000;++i)gpx << "<trkpt lat='37' lon='" << -122.0+i*0.0001 << "'/>";
  gpx << "</trkseg></trk></gpx>"; card.put(CONFIG_ROUTE_PATH,gpx.str());
  unsigned serviced=0;
  BackgroundService::setHook([](void *raw){++*static_cast<unsigned *>(raw);advanceMillis(3);},&serviced);
  require(nav.loadRoute() && nav.sourceRoutePointCount==1000 && nav.routeCount==384,
          "large GPX is streamed into a bounded display cache");
  BackgroundService::setHook(nullptr);
  require(serviced>1000,"full GPX load must service GPS throughout both passes");
  require(nav.route[0].point.lonE6==-122000000 && nav.route[383].point.lonE6==-121900100,
          "GPX thinning preserves final and first original coordinates");
  // Every other original point is a tight switchback. A thinned display line
  // cannot be used as an authoritative route corridor.
  std::ostringstream winding;winding<<std::fixed<<std::setprecision(6)<<"<gpx><trk><trkseg>";
  std::vector<GeoPoint> originals;
  for(int i=0;i<1000;++i){const GeoPoint p{37000000+(i%2)*1000,-122000000+i*100};originals.push_back(p);
    winding<<"<trkpt lat='"<<p.latE6/1e6<<"' lon='"<<p.lonE6/1e6<<"'/>";}
  winding<<"</trkseg></trk></gpx>";card.put(CONFIG_ROUTE_PATH,winding.str());
  require(nav.loadRoute(),"full winding route loads");
  struct Capture {std::vector<GeoPoint> *points;size_t seen=0;bool exact=true;} capture{&originals};
  auto visitor=[](const GeoPoint &a,const GeoPoint &b,void *context){
    auto &c=*static_cast<Capture *>(context);
    c.exact=c.exact&&c.seen+1<c.points->size()&&equal(a,(*c.points)[c.seen])&&equal(b,(*c.points)[c.seen+1]);
    ++c.seen;return true;
  };
  require(nav.visitRouteSegments(36000000,-123000000,38000000,-121000000,visitor,&capture)&&capture.seen==999&&capture.exact,
          "render streams every original segment exactly once across block seams");
  for(int i:{1,63,64,65,501,998}){
    const auto p=nav.projectRoute(originals[i],nav.routeDistanceMeters*i/999);
    require(p.valid&&!p.dataError&&p.offRouteMeters<0.2f,"omitted original switchback/block seam remains on route");
  }
  for(int i:{20,200,500,900}){
    GeoPoint query=originals[i];query.latE6+=1800;
    float nearest=INFINITY;
    for(size_t j=1;j<originals.size();++j){float fraction,distance;GeoPoint on;
      Backcountry::projectToSegment(query,originals[j-1],originals[j],fraction,on,distance);nearest=std::min(nearest,distance);}
    const auto p=nav.projectRoute(query);
    require(p.valid&&fabsf(p.offRouteMeters-nearest)<0.05f,"spatial skipping agrees with all-original brute-force guidance");
  }
  std::string broken=card.bytes(CONFIG_ROUTE_INDEX_PATH);broken[29]^=1;card.put(CONFIG_ROUTE_INDEX_PATH,broken);
  const auto unavailable=nav.projectRoute(originals[501]);
  require(!unavailable.valid&&unavailable.dataError,"corrupted block metadata disables guidance");
  card.failNextWrite=3;require(!nav.loadRoute(),"partial derived route write fails closed");
  require(nav.routeCount==0,"failed load cannot leave simplified fallback active");
  require(nav.loadRoute(),"route can be rebuilt after interrupted index write");
  std::string damaged=card.bytes(CONFIG_ROUTE_INDEX_PATH);
  damaged[24+7*(24+65*21)+24+45*21+1]^=1;card.put(CONFIG_ROUTE_INDEX_PATH,damaged);
  const auto invalidRecord=nav.projectRoute(originals[501]);
  require(!invalidRecord.valid&&invalidRecord.dataError,"corrupted original point disables guidance");
  for(int count:{2,64,65,66,129,130}){
    std::ostringstream small;small<<std::fixed<<std::setprecision(6)<<"<gpx><rte>";
    for(int i=0;i<count;++i)small<<"<rtept lat='37' lon='"<<-122.0+i*0.0001<<"'/>";
    small<<"</rte></gpx>";card.put(CONFIG_ROUTE_PATH,small.str());
    require(nav.loadRoute(),"partial/full/overlap-only final route blocks load");
    const auto last=nav.projectRoute({37000000,-122000000+(count-1)*100});
    require(last.valid&&last.remainingMeters<0.05f,"last block preserves exact destination distance");
  }
  card.put(CONFIG_ROUTE_PATH,"<gpx><rte><rtept lat='0' lon='179.99'/><rtept lat='0' lon='-179.99'/></rte></gpx>");
  require(nav.loadRoute(),"dateline route loads");
  const auto across=nav.projectRoute({0,179995000});
  require(across.valid&&across.offRouteMeters<0.2f&&across.remainingMeters>1500&&across.remainingMeters<1800,
          "dateline original route projection uses short crossing");
  size_t crossings=0;
  auto countSegment=[](const GeoPoint &,const GeoPoint &,void *context){++*static_cast<size_t *>(context);return true;};
  require(nav.visitRouteSegments(-100,-179996000,100,-179994000,countSegment,&crossings)&&crossings==1,
          "dateline block cannot be pruned from a narrow western viewport");
}
} // namespace

void bookmarkTests() {
  fs::FS card;NavigationData nav(card);NavigationData::MapBookmark bookmarks[2];
  const GeoPoint center{37800000,-122270000};
  require(nav.saveMapBookmark(center,7.5f,"Home"),"first bookmark save");
  const std::string original=card.bytes(CONFIG_BOOKMARK_PATH);
  card.failNextWrite=3;
  require(!nav.saveMapBookmark(center,4,"Trailhead"),"short bookmark write must fail");
  require(card.bytes(CONFIG_BOOKMARK_PATH)==original,"short write destroyed old bookmarks");
  card.failRenameTarget=CONFIG_BOOKMARK_PATH;
  require(!nav.saveMapBookmark(center,4,"Trailhead"),"failed bookmark publish must fail");
  require(nav.loadMapBookmarks(bookmarks,2)==1&&std::string(bookmarks[0].name)=="Home","bookmark publish rollback failed");
  require(nav.saveMapBookmark(center,4,"Trailhead"),"second bookmark save");
  require(nav.saveMapBookmark(center,2,"Camp, one\nnight"),"sanitized bookmark save");
  require(nav.loadMapBookmarks(bookmarks,2)==2&&std::string(bookmarks[0].name)=="Trailhead"&&
          std::string(bookmarks[1].name)=="Camp  one night","latest bookmark cache/CSV sanitization");
  require(card.rename(CONFIG_BOOKMARK_PATH,"/bookmarks/moved.csv"),"simulate missing bookmark live");
  require(nav.loadMapBookmarks(bookmarks,2)==2,"bookmark backup recovery");
  require(!nav.saveMapBookmark(center,NAN,"Invalid"),"NaN bookmark scale");
  require(!nav.saveMapBookmark({91000000,0},4,"Invalid"),"invalid bookmark coordinates");
  card.put(CONFIG_BOOKMARK_PATH,"Legacy,37800000,-122270000,7.5\n"
    "Bad lat,91000000,-122270000,7.5\nBad scale,37800000,-122270000,nan\n"
    "Partial,37800000,-122270000,7.5");
  require(nav.loadMapBookmarks(bookmarks,2)==1&&std::string(bookmarks[0].name)=="Legacy","legacy/invalid/incomplete bookmark records");
  require(nav.loadMapBookmarks(nullptr,2)==0&&nav.loadMapBookmarks(bookmarks,0)==0,"empty bookmark cache arguments");
}

void restartContinuityTests(){
  fs::FS card;NavigationData first(card);
  const GeoPoint a{37000000,-122000000},b{37000100,-122000000},c{37000200,-122000000};
  require(first.appendBreadcrumb(a,1,100)&&first.appendBreadcrumb(b,2,110),"record continuous pre-restart trail");
  NavigationData restarted(card);
  require(restarted.loadBreadcrumbs(),"load previous session without changing bytes");
  require(restarted.beginBacktrack(b,2),"restart preserves original trail for Backtrack before appending");
  restarted.backtrackActive=false;
  const auto oldBytes=card.bytes(CONFIG_TRACK_LOG_PATH);
  require(restarted.appendBreadcrumb(c,3,1000),"resume recording after restart");
  require(card.bytes(CONFIG_TRACK_LOG_PATH).find(oldBytes)==0,"restart append preserves original records");
  require(restarted.breadcrumbs[2].breakBefore,"restart marks first newly recorded point as a gap");
  require(restarted.trackAscentMeters==10,"unknown restart altitude jump does not count as recorded ascent");
  NavigationData reloaded(card);require(reloaded.loadBreadcrumbs(),"reload segmented trail");
  require(reloaded.breadcrumbs[2].breakBefore&&!reloaded.beginBacktrack(c,2),"saved restart gap prevents full-trail backtrack");
  require(!reloaded.beginBacktrack(a,2),"one-point latest segment is not a recorded return trail even from far away");
}
void segmentedBacktrackTests(){
  fs::FS card;NavigationData recorder(card);
  const GeoPoint oldStart{37000000,-122000000},oldEnd{37001000,-122000000};
  require(recorder.appendBreadcrumb(oldStart,1)&&recorder.appendBreadcrumb(oldEnd,2),"record older segment");
  const float olderDistance=recorder.trackDistanceMeters;
  std::vector<GeoPoint> latest;float expected=0;
  for(int i=0;i<600;++i){
    const GeoPoint point{37100000+i*60,-122000000+(i%2?120:0)};
    if(i)expected+=NavigationData::distanceMeters(latest.back(),point);
    latest.push_back(point);
    require(recorder.appendBreadcrumb(point,i+3,NAN,i==0),"record latest continuous segment after explicit gap");
  }
  const auto original=card.bytes(CONFIG_TRACK_LOG_PATH);
  NavigationData nav(card);require(nav.loadBreadcrumbs(),"reload segmented trail");
  require(nav.sourceBreadcrumbCount==602&&nav.breadcrumbCount<602,"segmented track exceeds display cache");
  require(nav.backtrackSegmentOnly()&&fabs(nav.backtrackSegmentStartDistance()-olderDistance)<0.01f,"latest segment boundary survives full-source reload");
  require(nav.beginBacktrack(latest.back(),2),"latest segment can be followed despite earlier gap");
  require(fabs(nav.backtrackRemaining(latest.back())-expected)<0.5f,"remaining distance excludes older trail and unknown connector");
  for(int i=598;i>=0;--i){
    require(equal(nav.backtrackTarget(),latest[i]),"segmented guidance retains every original switchback");
    require(nav.backtrackActive,"guidance remains active before latest segment boundary");
    nav.updateBacktrack(latest[i],2);
  }
  require(!nav.backtrackActive&&std::string(nav.lastError).find("gap")!=std::string::npos,"segment boundary stops with an explicit gap warning");
  require(equal(nav.backtrackTarget(),latest.front()),"gap stop never targets the older segment");
  require(nav.backtrackRemaining(latest.front())==0,"stopped guidance has no false remaining distance");
  require(card.bytes(CONFIG_TRACK_LOG_PATH)==original,"segmented Backtrack does not rewrite saved trail");
  require(fabs(nav.trackDistanceMeters-(olderDistance+expected))<0.5f,"full recorded statistics still include both observed segments");
}
int main() {
  try {
    persistenceTests(); trackRecoveryTests(); fullBacktrackTests(); gpxTests();bookmarkTests();restartContinuityTests();segmentedBacktrackTests();
    // available() can remain positive after a real SD read error. No parser may
    // spin forever, mistake this for an interrupted tail, or rewrite good files.
    const std::string gpx="<gpx><!-- comment --><trk><trkseg><trkpt lat='37' lon='-122'><ele>20</ele></trkpt>"
      "<trkpt lat='37.001' lon='-122.001'><ele>30</ele></trkpt></trkseg></trk></gpx>";
    fs::FS card;NavigationData nav(card);card.put(CONFIG_ROUTE_PATH,gpx);
    require(nav.loadRoute(),"read-fault baseline route loads");
    const std::string index=card.bytes(CONFIG_ROUTE_INDEX_PATH);
    for(size_t cut=0;cut<gpx.size()+10;++cut){
      card.failReadAfter=cut;
      require(!nav.loadRoute()&&nav.routeCount==0,"SD read failure anywhere in GPX must disable guidance");
      require(card.bytes(CONFIG_ROUTE_PATH)==gpx&&card.bytes(CONFIG_ROUTE_INDEX_PATH)==index,
              "failed GPX read preserves source and last committed index");
    }
    card.failReadAfter=std::numeric_limits<size_t>::max();require(nav.loadRoute(),"GPX reload recovers after SD read fault");
    const std::string track="37000000,-122000000,1,20,1\n37001000,-122000000,2,30,0\n";
    card.put(CONFIG_TRACK_LOG_PATH,track);
    for(size_t cut:{size_t(0),size_t(5),track.size()-2}){
      card.failReadAfter=cut;
      require(!nav.loadBreadcrumbs()&&!nav.breadcrumbCount&&!nav.sourceBreadcrumbCount,
              "failed track read clears unsafe partial guidance");
      card.failReadAfter=std::numeric_limits<size_t>::max();
      require(!nav.appendBreadcrumb({37002000,-122000000},3,40),"recording blocked until full track reload after read error");
      require(card.bytes(CONFIG_TRACK_LOG_PATH)==track&&!card.exists("/tracks/current.csv.bak"),
              "SD read error cannot trigger tail-repair truncation");
    }
    require(nav.loadBreadcrumbs()&&nav.sourceBreadcrumbCount==2,"track reload after read error");
    require(nav.appendBreadcrumb({37002000,-122000000},3,40),"recording resumes after successful reload");
    require(nav.setHome({37000000,-122000000},"Home",1),"read-fault home baseline");
    const std::string home=card.bytes("/waypoints/home.csv");
    card.failReadAfter=3;
    require(!nav.setHome({37001000,-122000000},"Other",2),"home save refuses unreadable existing home");
    require(card.bytes("/waypoints/home.csv")==home,"home read error does not replace good home");
    card.failReadAfter=std::numeric_limits<size_t>::max();
    require(nav.saveWaypoint(NavigationData::WaypointType::Water,{37000000,-122000000},"Water",1),"read-fault waypoint baseline");
    const auto waypoints=card.bytes(CONFIG_WAYPOINT_PATH);card.failReadAfter=2;
    require(!nav.loadWaypoints()&&nav.waypointCount==0,"waypoint read errors reject partial lists");
    require(card.bytes(CONFIG_WAYPOINT_PATH)==waypoints,"waypoint read errors preserve files");
    card.failReadAfter=std::numeric_limits<size_t>::max();require(nav.loadWaypoints(),"waypoint reload after read error");
    require(nav.saveMapBookmark({37000000,-122000000},5,"Map"),"read-fault bookmark baseline");
    NavigationData::MapBookmark bookmark[2];card.failReadAfter=2;
    require(nav.loadMapBookmarks(bookmark,2)==0,"bookmark read error cannot show partial list");
    card.failReadAfter=std::numeric_limits<size_t>::max();require(nav.saveWeatherNote("Clear skies"),"read-fault weather baseline");
    char note[80];card.failReadAfter=2;
    require(!nav.readWeatherNote(note,sizeof(note))&&!note[0],"weather read error cannot expose partial note");
    std::cout << "NavigationData: " << checks << " checks passed\n"; return 0;
  } catch(const std::exception &error) {
    std::cerr << "NavigationData failed after " << checks << " checks: " << error.what() << "\n"; return 1;
  }
}
