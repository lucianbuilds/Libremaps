#include "DriveTools.h"
#include "BackgroundService.h"
#include <TinyGPSPlus.h>
#include <cstring>
#include <cstdio>
#include <algorithm>

namespace Drive {
float angle(float a,float b){float d=fmodf(a-b+540,360)-180;return fabsf(d);}
bool valid(const GeoPoint&p){return p.latE6>=-90000000&&p.latE6<=90000000&&p.lonE6>=-180000000&&p.lonE6<180000000;}
float distance(const GeoPoint&a,const GeoPoint&b){return TinyGPSPlus::distanceBetween(a.latE6/1e6,a.lonE6/1e6,b.latE6/1e6,b.lonE6/1e6);}
float bearing(const GeoPoint&a,const GeoPoint&b){return TinyGPSPlus::courseTo(a.latE6/1e6,a.lonE6/1e6,b.latE6/1e6,b.lonE6/1e6);}
bool approaching(float d,float b,float c,float speed,bool enabled){
  if(!enabled||!isfinite(c)||!isfinite(speed)||speed<5||d<=50)return true;
  const float difference=angle(b,c);return difference<=100&&fabsf(d*sinf(difference*0.01745329252f))<=75;
}
Projection project(const GeoPoint&p,const GeoPoint&a,const GeoPoint&b){
  const float scale=cosf(p.latE6*0.00000001745329252f);
  auto dx=[&](int32_t lon){double d=(double(lon)-p.lonE6)/1e6;while(d>180)d-=360;while(d< -180)d+=360;return float(d*111195*scale);};
  const float ax=dx(a.lonE6),ay=(double(a.latE6)-p.latE6)*0.111195;
  const float bx=dx(b.lonE6),by=(double(b.latE6)-p.latE6)*0.111195;
  const float x=bx-ax,y=by-ay,length=x*x+y*y;
  const float f=length>0?fmaxf(0,fminf(1,-(ax*x+ay*y)/length)):0;
  return {hypotf(ax+f*x,ay+f*y),f*sqrtf(length),f};
}
bool replace(fs::FS &card,const char *tmp,const char *target){
  char backup[112];snprintf(backup,sizeof(backup),"%s.bak",target);
  if(card.exists(backup)&&!card.exists(target)&&!card.rename(backup,target))return false;
  if(card.exists(backup)&&!card.remove(backup))return false;
  const bool existed=card.exists(target);
  if(existed&&!card.rename(target,backup))return false;
  if(!card.rename(tmp,target)){if(existed)card.rename(backup,target);return false;}
  if(existed)card.remove(backup);return true;
}
const char *widgetName(Widget w){static const char *names[]={"Speed","Nearest camera","Trip distance","Peak speed","Moving average","Mapped limit","GPS course","Profile"};return (unsigned)w<8?names[(unsigned)w]:"Unknown";}
void DashboardConfig::sanitize(){layout=layout%3;favorites&=63;if(!favorites)favorites=1;for(auto &w:widgets)if(w>=8)w=0;}
unsigned DashboardConfig::cycle(unsigned s,int direction)const{for(unsigned n=0;n<6;++n){s=(s+6+(direction<0?-1:1))%6;if(favorites&(1u<<s))return s;}return 0;}
const char *Profiles::name()const{static const char *names[]={"Manual","City","Highway","Night"};return names[(unsigned)active];}
bool Profiles::poll(uint32_t now,float speed,int hour){
  const bool wantsHighway=isfinite(speed)?(highway_?speed>60:speed>=75):highway_;
  if(wantsHighway!=highway_){if(!timing_){timing_=true;changeAt_=now;}else if(now-changeAt_>=8000){highway_=wantsHighway;timing_=false;}}else timing_=false;
  Kind next=Kind::None;
  switch(mode){case Mode::Auto:next=(hour>=0&&(hour>=18||hour<6))||(hour<0&&active==Kind::Night)?Kind::Night:highway_?Kind::Highway:Kind::City;break;
    case Mode::City:next=Kind::City;break;case Mode::Highway:next=Kind::Highway;break;case Mode::Night:next=Kind::Night;break;default:break;}
  if(next==active)return false;active=next;return true;
}
namespace {
bool read(File &f,void *p,size_t n){return f.read((uint8_t*)p,n)==n;}
bool write(File &f,const void*p,size_t n){return f.write((const uint8_t*)p,n)==n;}
uint32_t crc32(uint32_t crc,const uint8_t*p,size_t n){for(size_t i=0;i<n;++i){crc^=p[i];for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&uint32_t(-int(crc&1)));}return crc;}
bool header(File &f,const char *magic){char h[8];return f&&read(f,h,8)&&!memcmp(h,magic,8);}
}
void Journal::path(uint32_t id,char *p,size_t capacity){snprintf(p,capacity,"/drive/trips/%08lx.csv",(unsigned long)id);}
void Journal::fail(){failed=true;recording=false;trace_=File();trip.pause();}
bool Journal::begin(fs::FS &card,uint32_t now,uint32_t utc){
  if(recording)return false;failed=false;current={};trip.reset();
  if(!card.mkdir("/drive")&&!card.exists("/drive"))return false;
  if(!card.mkdir("/drive/trips")&&!card.exists("/drive/trips"))return false;
  char p[64];current.id=utc?utc:now;
  unsigned attempts=0;do{path(current.id++,p,sizeof(p));}while(card.exists(p)&&++attempts<64);--current.id;
  if(card.exists(p)){failed=true;return false;}
  trace_=card.open(p,FILE_WRITE);if(!trace_||!write(trace_,"#FMTRACE1\n",10)){fail();return false;}
  current.startUnix=utc;snprintf(current.label,sizeof(current.label),"Drive %08lx",(unsigned long)current.id);
  started_=now;wrote_=stopping_=false;stopped_=true;recording=true;return true;
}
void Journal::observe(uint32_t now,const GeoPoint&p,float speed,float course){
  if(!recording)return;if(!valid(p)||!isfinite(speed)||speed<0){trip.pause();return;}
  trip.sample(now,speed);
  if(speed>=5){stopped_=stopping_=false;}
  else if(speed<3&&!stopped_){if(!stopping_){stopping_=true;stopAt_=now;}else if(now-stopAt_>=10000){++current.stops;stopped_=true;}}
  if(wrote_&&now-lastWrite_<1000)return;
  char row[112];const int n=snprintf(row,sizeof(row),"%lu,%ld,%ld,%.3f,%.3f\n",(unsigned long)(now-started_),(long)p.latE6,(long)p.lonE6,speed,course);
  if(n<0||n>=(int)sizeof(row)||!write(trace_,row,n)){fail();return;}
  ++current.samples;lastWrite_=now;wrote_=true;trace_.flush();
}
bool Journal::finish(fs::FS &card,uint32_t now){
  if(!recording)return false;trace_=File();recording=false;current.durationMs=now-started_;
  current.movingMs=(uint32_t)std::min<uint64_t>(trip.movingMs,UINT32_MAX);current.meters=trip.meters;current.peak=trip.peakKmph;
  const char *p="/drive/journal.bin";
  if(!card.exists(p)&&card.exists("/drive/journal.bin.bak")&&!card.rename("/drive/journal.bin.bak",p)){fail();return false;}
  File old=card.open(p);size_t retained=0;
  if(old){if(!header(old,"FMTRIP01")){fail();return false;}retained=(old.size()-8)/sizeof(TripRecord)*sizeof(TripRecord);}
  File f=card.open("/drive/journal.tmp",FILE_WRITE);if(!f||!write(f,"FMTRIP01",8)){fail();return false;}
  uint8_t buffer[512];size_t copied=0;
  while(copied<retained){BackgroundService::run();const size_t n=std::min(sizeof(buffer),retained-copied);if(!read(old,buffer,n)||!write(f,buffer,n)){fail();return false;}copied+=n;}
  if(!write(f,&current,sizeof(current))){fail();return false;}f.flush();const bool complete=f.size()==8+retained+sizeof(current);f.close();old.close();
  if(!complete||!replace(card,"/drive/journal.tmp",p)){fail();return false;}return load(card);
}
bool Journal::load(fs::FS &card){
  count=0;failed=false;if(!card.exists("/drive/journal.bin")&&card.exists("/drive/journal.bin.bak")&&!card.rename("/drive/journal.bin.bak","/drive/journal.bin")){failed=true;return false;}
  File f=card.open("/drive/journal.bin");if(!f)return true;
  if(!header(f,"FMTRIP01")){failed=true;return false;}
  failed=(f.size()-8)%sizeof(TripRecord)!=0; // Keep complete history readable after an interrupted legacy append.
  const uint32_t total=(f.size()-8)/sizeof(TripRecord);count=std::min<uint32_t>(total,32);
  for(unsigned i=0;i<count;++i){if(!f.seek(8+(total-1-i)*sizeof(TripRecord))||!read(f,&records[i],sizeof(TripRecord))||!isfinite(records[i].meters)||records[i].meters<0||!isfinite(records[i].peak)||records[i].peak<0){count=0;failed=true;return false;}records[i].label[23]=0;}
  return true;
}
uint32_t Replay::clock(uint32_t now)const{return elapsed_+(paused?0:(now-anchor_)*rate);}
void Replay::stop(){file_=File();active=paused=demo=haveNext_=ended=failed=false;used_=0;}
void Replay::pause(uint32_t now){if(!active)return;elapsed_=clock(now);anchor_=now;paused=!paused;}
void Replay::faster(uint32_t now){elapsed_=clock(now);anchor_=now;rate=rate==4?1:rate*2;}
bool Replay::begin(fs::FS &card,uint32_t id,uint32_t now){
  stop();failed=false;rate=1;char p[64];Journal::path(id,p,sizeof(p));file_=card.open(p);char h[10];
  if(!file_||!read(file_,h,10)||memcmp(h,"#FMTRACE1\n",10)){failed=true;file_=File();return false;}
  active=true;anchor_=now;elapsed_=0;sample={};return true;
}
void Replay::startDemo(const GeoPoint &center,uint32_t now){stop();failed=false;active=demo=true;rate=1;anchor_=now;elapsed_=0;center_=center;sample={};}
bool Replay::readNext(){
  // Bound CSV parsing work even if a damaged card never supplies a newline.
  for(unsigned n=0;n<128&&file_.available();++n){uint8_t c;if(!read(file_,&c,1)){failed=true;active=false;return false;}
    if(c=='\r')continue;
    if(c=='\n'){
      line_[used_]=0;unsigned long ms;long lat,lon;float speed,course;int consumed=0;
      if(sscanf(line_,"%lu,%ld,%ld,%f,%f%n",&ms,&lat,&lon,&speed,&course,&consumed)!=5||line_[consumed]||ms>86400000UL||!valid({(int32_t)lat,(int32_t)lon})||!isfinite(speed)||speed<0||speed>300||(isfinite(course)&&(course<0||course>=360))||(haveNext_&&ms<next_.ms)||ms<sample.ms){failed=true;active=false;return false;}
      next_={(uint32_t)ms,{(int32_t)lat,(int32_t)lon},speed,course};used_=0;haveNext_=true;return true;
    }
    if(used_>=sizeof(line_)-1){failed=true;active=false;return false;}line_[used_++]=(char)c;
  }
  if(!file_.available()&&used_){failed=true;active=false;}
  return false;
}
bool Replay::poll(uint32_t now){
  if(!active||paused)return false;const uint32_t elapsed=clock(now);
  if(demo){
    const uint32_t t=elapsed%60000;if(sample.ms==elapsed)return false;
    const float phase=t*0.000104719755f;sample.ms=elapsed;sample.speed=36;sample.course=fmodf(t*0.006f+90,360);
    sample.point.latE6=center_.latE6+(int32_t)(1800*cosf(phase));
    sample.point.lonE6=center_.lonE6+(int32_t)(1800*sinf(phase)/fmaxf(.2f,cosf(center_.latE6*0.00000001745329252f)));
    sample.point.latE6=std::max(-89999999,std::min(89999999,(int)sample.point.latE6));
    if(sample.point.lonE6>=180000000)sample.point.lonE6-=360000000;if(sample.point.lonE6< -180000000)sample.point.lonE6+=360000000;
    return true;
  }
  if(!haveNext_){
    if(!file_.available()){ended=true;active=false;file_=File();return false;}
    if(!readNext())return false;
  }
  if(elapsed<next_.ms)return false;sample=next_;haveNext_=false;duration=sample.ms;return true;
}
bool Geofences::load(fs::FS &card){
  count=0;failed=false;gap();for(auto &inside:inside_)inside=false;
  if(!card.exists("/drive/geofences.bin")&&card.exists("/drive/geofences.bin.bak")&&!card.rename("/drive/geofences.bin.bak","/drive/geofences.bin")){failed=true;return false;}
  File f=card.open("/drive/geofences.bin");if(!f)return true;
  if(!header(f,"FMFENC01")||(f.size()-8)%sizeof(Fence)||(f.size()-8)/sizeof(Fence)>32){failed=true;return false;}
  count=(f.size()-8)/sizeof(Fence);
  for(unsigned i=0;i<count;++i)if(!read(f,&fences[i],sizeof(Fence))||!valid(fences[i].point)||!isfinite(fences[i].radius)||fences[i].radius<25||fences[i].radius>10000){count=0;failed=true;return false;}
  for(unsigned i=0;i<count;++i)fences[i].label[31]=0;return true;
}
bool Geofences::save(fs::FS &card){
  card.mkdir("/drive");File f=card.open("/drive/geofences.tmp",FILE_WRITE);
  bool good=f&&write(f,"FMFENC01",8)&&write(f,fences,count*sizeof(Fence));f.close();
  failed=!good||!replace(card,"/drive/geofences.tmp","/drive/geofences.bin");return !failed;
}
bool Geofences::add(fs::FS &card,const GeoPoint&p,const char *name){
  if(count>=32||!valid(p))return false;Fence f;f.point=p;f.radius=newRadius;snprintf(f.label,sizeof(f.label),"%s",name);fences[count++]=f;
  if(!save(card)){--count;return false;}inside_[count-1]=false;consecutive_[count-1]=0;return true;
}
bool Geofences::remove(fs::FS &card,unsigned index){
  if(index>=count)return false;const Fence removed=fences[index];for(unsigned i=index;i+1<count;++i)fences[i]=fences[i+1];--count;
  if(!save(card)){for(unsigned i=count;i>index;--i)fences[i]=fences[i-1];fences[index]=removed;++count;return false;}gap();for(auto &v:inside_)v=false;return true;
}
void Geofences::gap(){for(auto &n:consecutive_)n=0;}
int Geofences::evaluate(const GeoPoint&p){
  if(!enabled||!valid(p))return -1;int event=-1;
  for(unsigned i=0;i<count;++i){const float d=distance(p,fences[i].point);
    if(d>fences[i].radius+fmaxf(50,fences[i].radius*.2f)){inside_[i]=false;consecutive_[i]=0;}
    else if(d<=fences[i].radius&&!inside_[i]){if(consecutive_[i]<2)++consecutive_[i];if(consecutive_[i]>=2&&event<0){inside_[i]=true;event=i;}}
    else if(d>fences[i].radius)consecutive_[i]=0;
  }return event;
}
void SpeedLimits::pause(){file_=File();busy=false;matched=NAN;}
float SpeedLimits::limit(const GeoPoint&p,float course)const{
  if(failed||missing||ambiguous||!isfinite(matched)||distance(p,published_)>35||(isfinite(publishedCourse_)&&(!isfinite(course)||angle(course,publishedCourse_)>45)))return NAN;return matched;
}
void SpeedLimits::poll(fs::FS &card,uint32_t now,const GeoPoint&p,float course,float speed){
  if(!busy){
    // A missing file takes about 60 ms to look for, so ask again only every ten minutes.
    if(started_&&now-last_<(missing?600000UL:1000UL))return;started_=true;last_=now;failed=false;
    file_=card.open("/drive/speed-limits.bin");missing=!file_;if(missing){matched=NAN;return;}
    if(!header(file_,"FMSPD001")||!read(file_,&remaining_,4)||remaining_>4096||file_.size()!=12+remaining_*sizeof(SpeedSegment)){failed=true;pause();return;}
    origin_=p;course_=isfinite(speed)&&speed>=3?course:NAN;best_=second_=1e9;candidate_=NAN;name_[0]=0;busy=true;
  }
  if(distance(p,origin_)>35){pause();last_=now-1000;return;}
  for(unsigned i=0;i<32&&remaining_;++i,--remaining_){
    SpeedSegment s;if(!read(file_,&s,sizeof(s))||!valid(s.a)||!valid(s.b)||!isfinite(s.limit)||s.limit<5||s.limit>160||s.flags>1){failed=true;pause();return;}
    if((i&7)==0)BackgroundService::run();
    const auto projected=project(origin_,s.a,s.b);if(projected.off>30)continue;
    const float heading=bearing(s.a,s.b);
    if(isfinite(course_)){const float difference=angle(course_,heading);if(s.flags?difference>35:fminf(difference,180-difference)>35)continue;}
    else if(s.flags)continue;
    if(projected.off<best_){if(isfinite(candidate_)&&fabsf(candidate_-s.limit)>.1f)second_=best_;best_=projected.off;candidate_=s.limit;memcpy(name_,s.name,32);}
    else if(isfinite(candidate_)&&fabsf(candidate_-s.limit)>.1f)second_=fminf(second_,projected.off);
  }
  if(!remaining_){busy=false;file_=File();ambiguous=second_<=best_+10;matched=ambiguous?NAN:candidate_;published_=origin_;publishedCourse_=course_;memcpy(road,name_,32);road[31]=0;}
}
bool SpeedWarning::poll(uint32_t now,float speed,float limit){
  if(!isfinite(speed)||!isfinite(limit)){over=false;timing_=false;return false;}
  over=speed>limit+5;
  if(speed<limit+2){announced_=false;timing_=false;}
  if(!over){timing_=false;return false;}
  if(!timing_){timing_=true;since_=now;}
  if(!announced_&&now-since_>=3000){announced_=true;return true;}return false;
}
void DataHealth::fail(const char *why){state=State::Bad;snprintf(error,sizeof(error),"%s",why);index_=tile_=File();}
void DataHealth::cancel(){index_=tile_=File();if(state==State::Checking)state=State::Idle;}
bool DataHealth::begin(fs::FS &card){
  cancel();error[0]=0;checked=actualRecords_=0;index_=card.open("/drive/camera-health.bin");if(!index_){state=State::Missing;return false;}
  if(!header(index_,"FMDATA01")||!read(index_,&sourceUnix,4)||!read(index_,&generatedUnix,4)||!read(index_,&files,4)||!read(index_,&records,4)||!read(index_,&southwest,8)||!read(index_,&northeast,8)||files>10000||records>10000000||index_.size()!=40+files*88||!valid(southwest)||!valid(northeast)){
    fail("Invalid camera health index");return false;}
  state=State::Checking;return true;
}
void DataHealth::poll(fs::FS &card){
  if(state!=State::Checking)return;
  if(!tile_){
    if(checked==files){if(actualRecords_!=records){fail("Camera record count mismatch");return;}state=State::Good;index_=File();return;}
    char path[80];uint32_t length;
    if(!read(index_,path,80)||!memchr(path,0,80)||strstr(path,"..")||(strncmp(path,"/cameras/v1/",12)&&strncmp(path,"/speed-cameras/v1/",18))||!read(index_,&length,4)||!read(index_,&expected_,4)||length<8||(length-8)%48){fail("Invalid indexed tile");return;}
    tile_=card.open(path);if(!tile_||tile_.size()!=length){fail("Camera tile missing / wrong size");return;}
    actualRecords_+=(length-8)/48;
    crc_=0xffffffff;bytes_=0;
  }
  uint8_t buffer[512];const size_t wanted=std::min<size_t>(sizeof(buffer),tile_.available());
  if(wanted){const size_t n=tile_.read(buffer,wanted);if(n!=wanted){fail("Camera tile read failed");return;}
    if(bytes_==0&&(n<8||memcmp(buffer,"FLCAM001",8))){fail("Invalid camera tile magic");return;}
    crc_=crc32(crc_,buffer,n);bytes_+=n;
  }
  if(!tile_.available()){if((crc_^0xffffffff)!=expected_){fail("Camera tile CRC mismatch");return;}tile_=File();++checked;}
}
void Timeline::begin(const OfflineRouter &route,float progress){
  begin(route.vertices(),route.count(),progress);
}
void Timeline::begin(const OfflineRouter::Vertex *vertices,uint32_t count_,float progress){
  vertices_=vertices;size_=vertices?count_:0;progress_=fmaxf(0,progress);count=0;busy=false;first_=0;
  while(first_+1<size_&&vertices_[first_+1].meters<progress_)++first_;
}
void Timeline::camera(const GeoPoint&p,unsigned index,bool speed,const char *name){
  camera_=p;candidate_={};candidate_.camera=index;candidate_.speed=speed;snprintf(candidate_.name,32,"%s",name);cursor_=first_;best_=1e9;along_=0;busy=vertices_&&size_>1;
}
bool Timeline::step(){
  if(!busy)return true;
  for(unsigned batch=0;batch<32&&cursor_+1<size_;++batch,++cursor_){
    if(vertices_[cursor_].meters>progress_+1500){cursor_=size_;break;}
    const auto p=project(camera_,vertices_[cursor_].point,vertices_[cursor_+1].point);
    const float along=vertices_[cursor_].meters+p.fraction*(vertices_[cursor_+1].meters-vertices_[cursor_].meters);
    if(along>=progress_&&p.off<best_){best_=p.off;along_=along;}
  }
  if(cursor_+1<size_)return false;
  busy=false;if(best_<=40){candidate_.meters=along_;candidate_.off=best_;unsigned index=0;while(index<count&&entries[index].meters<=along_)++index;
    if(index<8){const unsigned next=std::min(8u,count+1);for(unsigned i=next-1;i>index;--i)entries[i]=entries[i-1];entries[index]=candidate_;count=next;}}
  return true;
}
}
