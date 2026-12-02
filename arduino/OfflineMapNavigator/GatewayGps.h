#pragma once
#include "MapTypes.h"
#include <cstring>

// OMG1 v1 consumer, independently implemented from xiao_gateway/PROTOCOL.md.
// LOCAL wired-node data only: the caller must validate the Meshtastic envelope.
// Not a mesh position parser or an authentication/accuracy guarantee.
class GatewayGps {
 public:
  static constexpr uint32_t MaxAge=2500;
  struct Sample {
    GeoPoint point{};uint32_t receivedAt=0,epoch=0;
    float speed=NAN,course=NAN,altitude=NAN,hdop=NAN,pdop=NAN;
    int satellites=-1;bool valid=false,gap=false,reset=false;
  };
  void reset(){
    boot_=sequence_=lastEpoch_=lastCapture_=lastEmit_=lastFrame_=0;retiredCount_=0;
    seen_=candidate_=have_=false;pending_=true;gap_=resetNext_=true;sample_={};
  }
  bool live(uint32_t now)const{return have_&&sample_.valid&&uint32_t(now-sample_.receivedAt)<=MaxAge;}
  bool take(Sample &value){if(!pending_)return false;pending_=false;value=sample_;return true;}
  uint32_t rejected()const{return rejected_;}
  uint32_t reports()const{return reports_;}
  bool recentReport(uint32_t now)const{return seen_&&uint32_t(now-lastFrame_)<=5000;}
  uint32_t bootId()const{return boot_;}
  bool ingest(const uint8_t *p,size_t size,uint32_t frameAt,uint32_t now){
    if(!p||size!=64||memcmp(p,"OMG1",4)||p[4]!=1||u16(p+6)!=64||u32(p+56)||u32(p+60)!=crc(p,60))return bad();
    const uint8_t flags=p[5],quality=p[46],type=p[47];
    const uint32_t seq=u32(p+8),capture=u32(p+12),epoch=u32(p+16),boot=u32(p+48),age=u32(p+52);
    const int32_t lat=signed32(p+20),lon=signed32(p+24),alt=signed32(p+28);
    const bool fix=flags&1;
    if(!seq||!boot||((flags&2)&&(epoch<946684800UL||epoch>4102444799UL)))return bad();
    if(fix){
      if(!(flags&2)||lat<-900000000||lat>900000000||lon<-1800000000||lon>1800000000||
         quality<1||quality>5||(type!=0&&type!=2&&type!=3)||
         ((flags&4)&&u32(p+32)>1000000)||((flags&8)&&u32(p+36)>=36000000)||
         ((flags&16)&&(alt<-1200000||alt>1200000))||((flags&32)&&!u16(p+40))||
         ((flags&64)&&!u16(p+42))||((flags&128)&&u16(p+44)>255))return bad();
    }else if((flags&~2)||quality||type)return bad();
    if(boot!=boot_){
      for(uint8_t i=0;i<retiredCount_;++i)if(retired_[i]==boot)return bad();
      if(boot_){if(retiredCount_<4)retired_[retiredCount_++]=boot_;else{
        for(uint8_t i=1;i<4;++i)retired_[i-1]=retired_[i];retired_[3]=boot_;}}
      boot_=boot;sequence_=lastEpoch_=lastCapture_=0;seen_=candidate_=false;resetNext_=true;invalidate();
    }
    if(sequence_&&!forward(seq,sequence_))return bad();
    sequence_=seq;++reports_;
    // A persistence callback may service UART after its caller's poll(now)
    // began. Such locally timestamped newer frames aren't a 49-day backlog.
    const uint32_t emit=capture+age,queued=int32_t(now-frameAt)<0?0:now-frameAt;
    const uint32_t localDelta=frameAt-lastFrame_,nodeDelta=emit-lastEmit_;
    // A burst of buffered UART frames is not a run of new real-time fixes.
    // Require two advancing GPS epochs at a plausible local/node cadence.
    const bool cadence=seen_&&localDelta>=500&&localDelta<30000&&nodeDelta<30000&&
      (nodeDelta>localDelta?nodeDelta-localDelta:localDelta-nodeDelta)<=750;
    seen_=true;lastFrame_=frameAt;lastEmit_=emit;
    if(!fix||age>MaxAge||queued>MaxAge||age+queued>MaxAge){candidate_=false;invalidate();return true;}
    if(lastEpoch_&&epoch<=lastEpoch_){
      // Duplicate GPS epochs cannot refresh age, even with a new emission seq.
      if(epoch<lastEpoch_){candidate_=false;invalidate();return bad();}
      // The node can immediately re-emit its snapshot after a short config
      // refresh. Ignore it without renewing OR needlessly dropping a live fix.
      return true;
    }
    const bool utcProgress=!lastEpoch_||uint64_t(epoch-lastEpoch_)*1000<=uint64_t(nodeDelta)+2500;
    const bool captureProgress=!lastEpoch_||forward(capture,lastCapture_);
    const bool confirmed=candidate_&&cadence&&utcProgress&&captureProgress;
    lastEpoch_=epoch;lastCapture_=capture;candidate_=utcProgress&&captureProgress;
    if(!confirmed){invalidate();return true;}
    if(have_&&!forward(frameAt-age,sample_.receivedAt)){candidate_=false;invalidate();return true;}
    Sample next;next.valid=true;next.receivedAt=frameAt-age;next.epoch=epoch;
    next.point={int32_t((int64_t(lat)+(lat<0?-5:5))/10),int32_t((int64_t(lon)+(lon<0?-5:5))/10)};
    if(flags&4)next.speed=u32(p+32)/1000.0f;
    if(flags&8)next.course=u32(p+36)/100000.0f;
    if(flags&16)next.altitude=alt/100.0f;
    if(flags&32)next.hdop=u16(p+40)/100.0f;
    if(flags&64)next.pdop=u16(p+42)/100.0f;
    if(flags&128)next.satellites=u16(p+44);
    next.gap=gap_||!live(now);next.reset=resetNext_;gap_=resetNext_=false;
    sample_=next;have_=pending_=true;return true;
  }
 private:
  Sample sample_{};
  uint32_t boot_=0,sequence_=0,lastEpoch_=0,lastCapture_=0,lastEmit_=0,lastFrame_=0,rejected_=0,reports_=0,retired_[4]{};
  uint8_t retiredCount_=0;bool seen_=false,candidate_=false,have_=false,pending_=false,gap_=true,resetNext_=true;
  void invalidate(){have_=false;sample_={};pending_=true;gap_=true;}
  bool bad(){++rejected_;return false;}
  static bool forward(uint32_t a,uint32_t b){return a!=b&&uint32_t(a-b)<0x80000000UL;}
  static uint16_t u16(const uint8_t *p){return uint16_t(p[0])|uint16_t(p[1])<<8;}
  static uint32_t u32(const uint8_t *p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
  static int32_t signed32(const uint8_t *p){const uint32_t n=u32(p);return n<=0x7fffffffUL?int32_t(n):int32_t(-1-int64_t(0xffffffffUL-n));}
  static uint32_t crc(const uint8_t *p,size_t n){uint32_t v=0xffffffffUL;
    for(size_t i=0;i<n;++i){v^=p[i];for(uint8_t bit=0;bit<8;++bit)v=(v>>1)^((v&1)?0xedb88320UL:0);}return v^0xffffffffUL;}
};
