#pragma once
#include <FS.h>
#include <stdint.h>
#include <math.h>
#include "MapTypes.h"
#include "DrivingDashboard.h"
#include "OfflineRouter.h"

namespace Drive {
float angle(float a,float b);
bool valid(const GeoPoint &p);
float distance(const GeoPoint&a,const GeoPoint&b);
float bearing(const GeoPoint&a,const GeoPoint&b);
bool approaching(float meters,float bearing,float course,float speed,bool enabled);
struct Projection {float off=0,along=0,fraction=0;};
Projection project(const GeoPoint&p,const GeoPoint&a,const GeoPoint&b);
bool replace(fs::FS &card,const char *temporary,const char *target);

enum class Widget:uint8_t {Speed,Camera,Trip,Peak,Average,Limit,Course,Profile,Count};
const char *widgetName(Widget w);
struct DashboardConfig {
  uint8_t widgets[4]{0,1,2,5};uint8_t layout=0,favorites=63;
  void sanitize();
  unsigned cycle(unsigned current,int direction)const;
  void favorite(unsigned screen){favorites^=1u<<screen;if(!favorites)favorites=1;}
};
class Profiles {
 public:
  enum class Mode:uint8_t {Manual,Auto,City,Highway,Night};
  enum class Kind:uint8_t {None,City,Highway,Night};
  Mode mode=Mode::Manual;Kind active=Kind::None;
  bool poll(uint32_t now,float kmph,int localHour);
  float alertMeters()const{return active==Kind::Highway?450:250;}
  float zoom()const{return active==Kind::Highway?12:active==Kind::Night?6:4;}
  uint8_t brightness()const{return active==Kind::Night?24:active==Kind::Highway?255:200;}
  const char *name()const;
 private:
  bool highway_=false,timing_=false;uint32_t changeAt_=0;
};

struct TripRecord {
  uint32_t id=0,startUnix=0,durationMs=0,movingMs=0,samples=0,stops=0,cameras=0;
  float meters=0,peak=0;char label[24]{};
};
static_assert(sizeof(TripRecord)==60,"Trip record layout");
class Journal {
 public:
  TripRecord records[32]{};unsigned count=0;bool recording=false,failed=false;
  TripRecord current;DrivingTrip trip;
  bool begin(fs::FS &card,uint32_t now,uint32_t utc);
  bool finish(fs::FS &card,uint32_t now);
  bool load(fs::FS &card);
  void observe(uint32_t now,const GeoPoint&p,float kmph,float course);
  void pause(){trip.pause();}
  void cameraEvent(){if(recording)++current.cameras;}
  static void path(uint32_t id,char *buffer,size_t capacity);
 private:
  File trace_;uint32_t started_=0,lastWrite_=0,stopAt_=0;bool wrote_=false,stopping_=false,stopped_=true;
  void fail();
};

class Replay {
 public:
  struct Sample{uint32_t ms=0;GeoPoint point{};float speed=NAN,course=NAN;};
  Sample sample;bool active=false,paused=false,demo=false,failed=false,ended=false;
  uint8_t rate=1;uint32_t duration=0;
  bool begin(fs::FS &card,uint32_t id,uint32_t now);
  void startDemo(const GeoPoint &center,uint32_t now);
  void stop();void pause(uint32_t now);void faster(uint32_t now);
  bool poll(uint32_t now);
 private:
  File file_;Sample next_;bool haveNext_=false;char line_[128]{};unsigned used_=0;
  uint32_t anchor_=0,elapsed_=0;GeoPoint center_{};
  bool readNext();uint32_t clock(uint32_t now)const;
};

struct Fence {GeoPoint point{};float radius=250;char label[32]{};};
static_assert(sizeof(Fence)==44,"Fence record layout");
class Geofences {
 public:
  Fence fences[32]{};unsigned count=0;bool enabled=true,failed=false;
  float newRadius=250;
  bool load(fs::FS &card);bool save(fs::FS &card);
  bool add(fs::FS &card,const GeoPoint&p,const char *name);
  bool remove(fs::FS &card,unsigned index);
  int evaluate(const GeoPoint&p);void gap();
 private:
  bool inside_[32]{};uint8_t consecutive_[32]{};
};

struct SpeedSegment {GeoPoint a{},b{};float limit=0;uint32_t flags=0;char name[32]{};};
static_assert(sizeof(SpeedSegment)==56,"Speed segment layout");
class SpeedLimits {
 public:
  bool missing=true,failed=false,busy=false,ambiguous=false;float matched=NAN;char road[32]{};
  void poll(fs::FS &card,uint32_t now,const GeoPoint&p,float course,float speed);
  void pause();float limit(const GeoPoint&p,float course)const;
 private:
  File file_;uint32_t last_=0,remaining_=0;bool started_=false;
  GeoPoint origin_{},published_{};float course_=NAN,publishedCourse_=NAN,best_=1e9,second_=1e9,candidate_=NAN;
  char name_[32]{};
};
class SpeedWarning {
 public:
  bool over=false;
  bool poll(uint32_t now,float speed,float limit);
 private:
  bool timing_=false,announced_=false;uint32_t since_=0;
};

class DataHealth {
 public:
  enum class State:uint8_t {Idle,Missing,Checking,Good,Bad};
  State state=State::Idle;uint32_t files=0,checked=0,records=0,sourceUnix=0,generatedUnix=0;
  GeoPoint southwest{},northeast{};char error[96]{};
  bool begin(fs::FS &card);void poll(fs::FS &card);void cancel();
 private:
  File index_,tile_;uint32_t expected_=0,crc_=0xffffffff,bytes_=0,actualRecords_=0;
  void fail(const char *why);
};

class Timeline {
 public:
  struct Entry {float meters=0,off=0;unsigned camera=0;bool speed=false;char name[32]{};};
  Entry entries[8]{};unsigned count=0;bool busy=false;
  void begin(const OfflineRouter &route,float progress);
  void begin(const OfflineRouter::Vertex *vertices,uint32_t count,float progress);
  // Caller supplies one camera at a time; each step evaluates 32 route segments.
  void camera(const GeoPoint&p,unsigned index,bool speed,const char *name);
  bool step();
 private:
  const OfflineRouter::Vertex *vertices_=nullptr;uint32_t size_=0,first_=0,cursor_=0;
  float progress_=0,best_=1e9,along_=0;GeoPoint camera_{};Entry candidate_{};
};
}
