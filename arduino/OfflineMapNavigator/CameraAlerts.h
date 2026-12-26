#pragma once
#include <FS.h>
#include <TinyGPSPlus.h>
#include <math.h>
#include <cstring>
#include "BackgroundService.h"
#include "DriveTools.h"

// Reads Flockalert FLCAM001 tiles on the display's existing SD filesystem.
// Two namespaces make camera type explicit rather than guessing from names.
class CameraAlerts {
 public:
  struct Camera { double lat=0,lon=0; char name[32]{}; bool speed=false; };
  Camera visible[64]{};
  unsigned count=0;
  double meters[64]{};
  int nearest=-1,pending=-1,warning=-1;
  bool eligible[64]{};
  bool failed=false,overflow=false,available=false;
  uint32_t generation=0;
  static constexpr double AlertMeters=250,ClearMeters=400,MapMeters=1000;
  static double distance(double lat,double lon,const Camera &c){return TinyGPSPlus::distanceBetween(lat,lon,c.lat,c.lon);}
  // Call after camera files on the card have changed.
  void refresh(){pause();started_=false;rootsAt_=0;for(auto &m:missing_)m.at=0;}
  void pause(){file_=File();scanning_=false;count=0;available=false;nearest=pending=warning=-1;}
  void evaluate(double lat,double lon,float course=NAN,float speed=NAN,bool directional=false,float radius=250){
    const Camera center{lat_,lon_,{},false};
    if((scanning_||available)&&distance(lat,lon,center)>200){
      // Discard an obsolete neighborhood before it can publish or speak.
      pause();started_=false;++generation;
    }
    rearm(lat,lon);nearest=pending=warning=-1;
    for(unsigned i=0;i<count;++i){
      meters[i]=distance(lat,lon,visible[i]);
      const float b=TinyGPSPlus::courseTo(lat,lon,visible[i].lat,visible[i].lon);
      eligible[i]=Drive::approaching(meters[i],b,course,speed,directional);
      if(nearest<0||meters[i]<meters[nearest])nearest=(int)i;
      if(meters[i]<=radius&&eligible[i]){
        if(warning<0||meters[i]<meters[warning])warning=(int)i;
        if(!heard(visible[i])&&(pending<0||meters[i]<meters[pending]))pending=(int)i;
      }
    }
  }
  // Each call opens at most one tile and processes at most 32 records.
  bool poll(fs::FS &card,double lat,double lon,uint32_t now){
    if(!scanning_){
      if(started_&&uint32_t(now-lastStart_)<3000)return false;
      // Looking for something that is not on the card takes about 60 ms, and a scan starts
      // every 3 seconds. Look for the folders once a minute, and see tileMissing() below.
      if(!rootsAt_||uint32_t(now-rootsAt_)>=kRecheckMs){roots_[0]=card.exists("/cameras/v1");roots_[1]=card.exists("/speed-cameras/v1");present_=roots_[0]||roots_[1];rootsAt_=now?now:1;return false;}
      started_=true;lastStart_=now;lat_=lat;lon_=lon;nextCount_=0;bad_=false;full_=false;lookedFor_=false;
      latTile_=(int)floor(lat*10);lonTile_=(int)floor(lon*10);
      const double scale=cos(fmin(90.0,fabs(lat)+0.2)*0.017453292519943295);
      const double latPad=MapMeters/110000,lonPad=scale<0.00001?180:fmin(180.0,MapMeters/(110000*scale));
      longitudePad_=lonPad;
      rowStart_=(int)fmax(-900.0,floor((lat-latPad)*10))-latTile_;
      rowEnd_=(int)fmin(899.0,floor((lat+latPad)*10))-latTile_;
      columnStart_=lonPad>=180?-1800:(int)floor((lon-lonPad)*10)-lonTile_;
      columnEnd_=lonPad>=180?1799:(int)floor((lon+lonPad)*10)-lonTile_;
      row_=rowStart_;column_=columnStart_;type_=roots_[0]?0:roots_[1]?1:2;scanning_=true;
    }
    if(!file_){
      if(type_==2){
        // A removed card must not turn into an apparently successful empty scan. A tile that
        // was not found counts as absent only while its folder can still be opened.
        if(lookedFor_)bad_=bad_||(roots_[0]&&!card.exists("/cameras/v1"))||(roots_[1]&&!card.exists("/speed-cameras/v1"));
        if(bad_)for(auto &m:missing_)m.at=0;
        const bool ready=present_&&!bad_;
        bool changed=failed!=bad_||overflow!=full_||available!=ready||count!=(ready?nextCount_:0);
        if(!changed&&ready)for(unsigned i=0;i<count;++i)if(!same(visible[i],next_[i])||strcmp(visible[i].name,next_[i].name)){changed=true;break;}
        if(changed)++generation;
        scanning_=false;failed=bad_;overflow=full_;available=ready;
        count=available?nextCount_:0;memcpy(visible,next_,count*sizeof(Camera));return true;
      }
      const int tileLat=latTile_+row_,tileLon=((lonTile_+column_+5400)%3600)-1800;
      if(tileLat>=-900&&tileLat<=899&&!tileMissing(tileLat,tileLon,now)){
        char path[80];snprintf(path,sizeof(path),"/%s/v1/%d/%d.bin",type_?"speed-cameras":"cameras",tileLat,tileLon);
        if(card.exists(path)){
          file_=card.open(path,FILE_READ);char magic[8];
          if(!file_||file_.size()<8||(file_.size()-8)%48||file_.read((uint8_t*)magic,8)!=8||memcmp(magic,"FLCAM001",8)){
            readFailure();return false;
          }
        }else{
          lookedFor_=true;rememberMissing(tileLat,tileLon,now);
          advance();return false;  // one slow lookup per call
        }
      }
      if(!file_){advance();return false;}
    }
    for(unsigned i=0;i<32&&file_.available();++i){
      if((i&7)==0)BackgroundService::run();
      Camera c;c.speed=type_!=0;
      if(file_.read((uint8_t*)&c.lat,8)!=8||file_.read((uint8_t*)&c.lon,8)!=8||file_.read((uint8_t*)c.name,32)!=32||
         !isfinite(c.lat)||!isfinite(c.lon)||fabs(c.lat)>90||c.lon< -180||c.lon>=180||
         (int)fmin(899.0,floor(c.lat*10))!=latTile_+row_||(int)floor(c.lon*10)!=((lonTile_+column_+5400)%3600)-1800){
        readFailure();return false;
      }
      c.name[31]=0;
      const double longitudeDelta=fabs(c.lon-lon_);
      if(fabs(c.lat-lat_)>MapMeters/110000||fmin(longitudeDelta,360-longitudeDelta)>longitudePad_)continue;
      const double d=distance(lat_,lon_,c);
      if(d<=MapMeters){
        if(nextCount_<64){nextDistance_[nextCount_]=d;next_[nextCount_++]=c;}
        else {
          full_=true;unsigned farthest=0;
          for(unsigned n=1;n<64;++n)if(nextDistance_[n]>nextDistance_[farthest])farthest=n;
          if(d<nextDistance_[farthest]){next_[farthest]=c;nextDistance_[farthest]=d;}
        }
      }
    }
    if(!file_.available()){file_=File();advance();}
    return false;
  }
  void rearm(double lat,double lon){for(auto &e:encounters_)if(e.used&&distance(lat,lon,e.camera)>e.clear)e.used=false;}
  bool heard(const Camera &c)const{for(const auto &e:encounters_)if(e.used&&same(c,e.camera))return true;return false;}
  void acknowledge(const Camera &c,float radius=250){
    if(heard(c))return;
    for(auto &e:encounters_)if(!e.used){e={true,c,fmaxf(400,radius+150)};return;}
    // Saturated encounter memory suppresses additional sounds until departure.
  }
  bool canRemember()const{for(const auto &e:encounters_)if(!e.used)return true;return false;}
 private:
  static constexpr uint32_t kRecheckMs=60000;
  struct Missing{int lat=0,lon=0,type=0;uint32_t at=0;};  // tiles that are not on the card
  Missing missing_[16]{};unsigned nextMissing_=0;
  uint32_t rootsAt_=0;bool lookedFor_=false;
  bool tileMissing(int lat,int lon,uint32_t now)const{
    for(const auto &m:missing_)if(m.at&&m.lat==lat&&m.lon==lon&&m.type==type_&&uint32_t(now-m.at)<kRecheckMs*5)return true;
    return false;
  }
  void rememberMissing(int lat,int lon,uint32_t now){missing_[nextMissing_++%16]={lat,lon,type_,now?now:1};}
  struct Encounter{bool used=false;Camera camera;float clear=400;};
  Encounter encounters_[64]{};
  Camera next_[64]{};unsigned nextCount_=0;
  double nextDistance_[64]{};
  File file_;bool scanning_=false,started_=false,bad_=false,full_=false,present_=false;
  bool roots_[2]{};
  uint32_t lastStart_=0;double lat_=0,lon_=0,longitudePad_=180;
  int latTile_=0,lonTile_=0,row_=0,column_=0,type_=0,rowStart_=0,rowEnd_=0,columnStart_=0,columnEnd_=0;
  static bool same(const Camera&a,const Camera&b){return a.lat==b.lat&&a.lon==b.lon&&a.speed==b.speed;}
  void readFailure(){bad_=failed=true;available=false;count=0;nearest=pending=warning=-1;++generation;file_=File();advance();}
  void advance(){if(++column_>columnEnd_){column_=columnStart_;if(++row_>rowEnd_){row_=rowStart_;++type_;if(type_==1&&!roots_[1])++type_;}}}
};
