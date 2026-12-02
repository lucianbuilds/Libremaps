#include "OfflineRouter.h"
#include "BackcountryTools.h"
#include "BackgroundService.h"
#include "config.h"
#include "RoutingMemory.h"
#include <algorithm>
#include <cstring>
#include <cstdlib>
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_heap_caps.h>
#endif
namespace {
void *routeMemory(size_t size){
#if defined(ARDUINO_ARCH_ESP32)
  return heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
  return malloc(size);
#endif
}
uint64_t freeRouteMemory(){
#if defined(ARDUINO_ARCH_ESP32)
  return heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
  return UINT64_MAX;
#endif
}
uint32_t u32(const uint8_t *b){return uint32_t(b[0])|uint32_t(b[1])<<8|uint32_t(b[2])<<16|uint32_t(b[3])<<24;}
bool validPoint(const GeoPoint &p){return p.latE6>=-90000000&&p.latE6<=90000000&&p.lonE6>=-180000000&&p.lonE6<=180000000;}
}
void OfflineRouter::freeSearch(){loadFile_.close();free(scratch_);scratch_=nullptr;free(graph_);graph_=nullptr;
  searchBytes_=0;
  nodes_=nullptr;edges_=nullptr;bans_=nullptr;names_=nullptr;cost_=nullptr;parent_=heap_=nullptr;position_=nullptr;heapCount_=0;}
void OfflineRouter::clear(){freeSearch();free(path_);path_=nullptr;free(keptNames_);keptNames_=nullptr;
  pathCount_=cueCount_=explored_=0;state_=State::Empty;error_[0]=0;}
void OfflineRouter::fail(const char *message){snprintf(error_,sizeof(error_),"%s",message);freeSearch();
  free(path_);path_=nullptr;free(keptNames_);keptNames_=nullptr;pathCount_=cueCount_=0;state_=State::Failed;}
bool OfflineRouter::begin(const GeoPoint &start,const GeoPoint &finish,bool driving){
  if(!beginAsync(start,finish,driving))return false;
  while(state_==State::Loading)step();
  return state_==State::Searching;
}
bool OfflineRouter::beginAsync(const GeoPoint &start,const GeoPoint &finish,bool driving){
  clear();
  if(!validPoint(start)||!validPoint(finish)){fail("Invalid routing coordinates");return false;}
  File file=card_.open(driving?"/routing/driving.rng":"/routing/walking.rng",FILE_READ);
  if(!file){fail(driving?"Add /routing/driving.rng to SD":"Add /routing/walking.rng to SD");return false;}
  uint8_t header[32];
  if(file.read(header,32)!=32||memcmp(header,"RNG1",4)||u32(header+4)!=1||u32(header+24)!=(driving?1u:2u)){
    fail("Invalid routing pack / wrong travel mode");return false;}
  nodeCount_=u32(header+8);edgeCount_=u32(header+12);banCount_=u32(header+16);nameBytes_=u32(header+20);
  const uint64_t bytes=uint64_t(nodeCount_)*16+uint64_t(edgeCount_)*16+uint64_t(banCount_)*8+nameBytes_;
  const uint64_t scratchBytes=(uint64_t(edgeCount_)+1)*16;
  if(nodeCount_<2||nodeCount_>120000||edgeCount_<1||edgeCount_>240000||banCount_>500000||
      !nameBytes_||nameBytes_>256*1024||bytes+scratchBytes>CONFIG_ROUTER_MEMORY_BYTES||file.size()!=bytes+32){
    fail("Routing region too large or damaged; use a smaller extract");return false;}
  if(!RoutingMemory::canAllocate(0,bytes+scratchBytes,freeRouteMemory())){
    fail("Not enough free PSRAM; routing preserves UI headroom");return false;}
  searchBytes_=bytes+scratchBytes;
  graph_=(uint8_t*)routeMemory((size_t)bytes);scratch_=(uint8_t*)routeMemory((size_t)scratchBytes);
  if(!graph_||!scratch_){fail("Not enough PSRAM for this routing region");return false;}
  loadFile_=file;loadStart_=start;loadFinish_=finish;loadDriving_=driving;
  loadCursor_=nextEdge_=0;loadBytes_=uint32_t(bytes);loadHash_=2166136261UL;expectedHash_=u32(header+28);
  loadPhase_=LoadPhase::Read;startOffset_=endOffset_=INFINITY;state_=State::Loading;return true;
}
const char *OfflineRouter::loadingStage()const{
  switch(loadPhase_){
    case LoadPhase::Read:return "Reading road data from SD";
    case LoadPhase::Nodes:return "Finding nearby road/path nodes";
    case LoadPhase::Edges:return "Checking roads and paths";
    case LoadPhase::Bans:return "Checking turn restrictions";
    default:return "Preparing route search";
  }
}
uint8_t OfflineRouter::loadingPercent()const{
  if(state_!=State::Loading)return state_==State::Searching||state_==State::Ready?100:0;
  switch(loadPhase_){
    case LoadPhase::Read:return uint8_t(uint64_t(loadCursor_)*60/loadBytes_);
    case LoadPhase::Nodes:return 60+uint8_t(uint64_t(loadCursor_)*15/nodeCount_);
    case LoadPhase::Edges:return 75+uint8_t(uint64_t(loadCursor_)*10/edgeCount_);
    case LoadPhase::Bans:return 85+(banCount_?uint8_t(uint64_t(loadCursor_)*10/banCount_):10);
    default:return 95+uint8_t(uint64_t(loadCursor_)*5/(edgeCount_+1));
  }
}
void OfflineRouter::loadStep(){
  BackgroundService::run();
  if(loadPhase_==LoadPhase::Read){
    const size_t chunk=std::min<size_t>(4096,loadBytes_-loadCursor_);
    const size_t got=loadFile_.read(graph_+loadCursor_,chunk);
    if(!got||got>chunk){fail("Routing SD read failed");return;}
    for(size_t j=0;j<got;++j){loadHash_^=graph_[loadCursor_+j];loadHash_*=16777619UL;}
    loadCursor_+=uint32_t(got);if(loadCursor_<loadBytes_)return;
    loadFile_.close();if(loadHash_!=expectedHash_){fail("Routing pack checksum failed");return;}
    nodes_=(Node*)graph_;edges_=(Edge*)(graph_+nodeCount_*16);bans_=(Ban*)((uint8_t*)edges_+edgeCount_*16);
    names_=(char*)((uint8_t*)bans_+banCount_*8);
    if(names_[0]||names_[nameBytes_-1]){fail("Invalid routing names");return;}
    loadCursor_=0;loadPhase_=LoadPhase::Nodes;return;
  }
  if(loadPhase_==LoadPhase::Nodes){
    const uint32_t end=std::min(nodeCount_,loadCursor_+128);
    for(;loadCursor_<end;++loadCursor_){const uint32_t n=loadCursor_;const auto &node=nodes_[n];
      if(!validPoint(point(n))||node.first!=nextEdge_||node.count>64||uint64_t(nextEdge_)+node.count>edgeCount_){fail("Invalid routing junction");return;}
      nextEdge_+=node.count;
      // Start must have an outgoing edge. A one-way dead end may still be a goal.
      const float a=Backcountry::distanceMeters(loadStart_,point(n)),b=Backcountry::distanceMeters(loadFinish_,point(n));
      if(node.count&&a<startOffset_){startOffset_=a;start_=n;}
      if(b<endOffset_){endOffset_=b;goal_=n;}
    }
    if(loadCursor_<nodeCount_)return;
    if(nextEdge_!=edgeCount_){fail("Invalid routing edge count");return;}
    if(startOffset_>(loadDriving_?100:200)||endOffset_>(loadDriving_?100:200)){
      fail("No nearby routable road/path; check coverage and mode");return;}
    if(start_==goal_){fail("Already at nearest route node; use destination pin");return;}
    loadCursor_=0;loadPhase_=LoadPhase::Edges;return;
  }
  if(loadPhase_==LoadPhase::Edges){
    const uint32_t end=std::min(edgeCount_,loadCursor_+256);
    for(;loadCursor_<end;++loadCursor_){const auto &edge=edges_[loadCursor_];
      if(edge.to>=nodeCount_||!isfinite(edge.meters)||edge.meters<=0||edge.meters>200000||edge.flags>1||edge.name>=nameBytes_||
        !memchr(names_+edge.name,0,std::min<uint32_t>(64,nameBytes_-edge.name))){fail("Invalid routing edge");return;}
    }
    if(loadCursor_<edgeCount_)return;
    loadCursor_=0;loadPhase_=LoadPhase::Bans;return;
  }
  if(loadPhase_==LoadPhase::Bans){
    const uint32_t end=std::min(banCount_,loadCursor_+256);
    for(;loadCursor_<end;++loadCursor_){const uint32_t b=loadCursor_;
      if(bans_[b].from>=edgeCount_||bans_[b].to>=edgeCount_||
      (b&&(bans_[b].from<bans_[b-1].from||(bans_[b].from==bans_[b-1].from&&bans_[b].to<=bans_[b-1].to)))){
      fail("Invalid routing turn restriction");return;}
    }
    if(loadCursor_<banCount_)return;
    cost_=(float*)scratch_;parent_=(uint32_t*)(cost_+edgeCount_+1);
    heap_=(uint32_t*)(parent_+edgeCount_+1);position_=(int32_t*)(heap_+edgeCount_+1);
    loadCursor_=0;loadPhase_=LoadPhase::Initialize;return;
  }
  const uint32_t end=std::min(edgeCount_+1,loadCursor_+512);
  for(;loadCursor_<end;++loadCursor_){cost_[loadCursor_]=INFINITY;parent_[loadCursor_]=kNone;position_[loadCursor_]=-1;}
  if(loadCursor_>edgeCount_){cost_[0]=0;push(0);state_=State::Searching;}
}
bool OfflineRouter::forbidden(uint32_t incoming,uint32_t outgoing)const{
  if(!incoming)return false;const Ban key{incoming-1,outgoing};uint32_t lo=0,hi=banCount_;
  while(lo<hi){const uint32_t mid=lo+(hi-lo)/2;const auto &b=bans_[mid];
    if(b.from<key.from||(b.from==key.from&&b.to<key.to))lo=mid+1;else hi=mid;}
  return lo<banCount_&&bans_[lo].from==key.from&&bans_[lo].to==key.to;
}
void OfflineRouter::push(uint32_t s){
  int32_t p=position_[s];if(p==-2)return;
  if(p<0){p=heapCount_++;heap_[p]=s;position_[s]=p;}
  while(p>0){const uint32_t up=(p-1)/2,other=heap_[up];if(cost_[other]<=cost_[s])break;
    heap_[p]=other;position_[other]=p;p=up;heap_[p]=s;position_[s]=p;}
}
uint32_t OfflineRouter::pop(){
  const uint32_t result=heap_[0],last=heap_[--heapCount_];position_[result]=-2;
  if(heapCount_){uint32_t p=0;heap_[0]=last;position_[last]=0;
    while(2*p+1<heapCount_){uint32_t c=2*p+1;if(c+1<heapCount_&&cost_[heap_[c+1]]<cost_[heap_[c]])++c;
      if(cost_[last]<=cost_[heap_[c]])break;heap_[p]=heap_[c];position_[heap_[p]]=p;p=c;heap_[p]=last;position_[last]=p;}}
  return result;
}
void OfflineRouter::step(uint16_t expansions){
  if(state_==State::Loading){loadStep();return;}
  if(state_!=State::Searching)return;
  while(expansions--&&heapCount_){BackgroundService::run();const uint32_t s=pop();++explored_;
    const uint32_t node=s?edges_[s-1].to:start_;if(node==goal_){finish(s);return;}
    const auto &n=nodes_[node];for(uint32_t e=n.first;e<n.first+n.count;++e){const uint32_t next=e+1;
      if(position_[next]==-2||forbidden(s,e))continue;
      const float g=cost_[s]+edges_[e].meters;if(g<cost_[next]){cost_[next]=g;parent_[next]=s;push(next);}}
  }
  if(!heapCount_)fail("No connected route in this offline region");
}
void OfflineRouter::finish(uint32_t state){
  uint32_t length=1;for(uint32_t s=state;s;s=parent_[s]){
    if(s>edgeCount_||parent_[s]==kNone||++length>kMaxPath){fail("Route exceeds device path limit");return;}}
  const uint64_t geometryBytes=uint64_t(length)*sizeof(Vertex)+nameBytes_;
  if(!RoutingMemory::canAllocate(searchBytes_,geometryBytes,freeRouteMemory())){
    fail("Route geometry exceeds memory budget / UI reserve");return;}
  path_=(Vertex*)routeMemory(length*sizeof(Vertex));keptNames_=(char*)routeMemory(nameBytes_);
  if(!path_||!keptNames_){fail("Not enough PSRAM for route geometry");return;}
  memcpy(keptNames_,names_,nameBytes_);pathCount_=length;
  uint32_t s=state;
  for(uint32_t i=length-1;i>0;--i){const auto &e=edges_[s-1];path_[i]={point(e.to),cost_[s],e.name};s=parent_[s];}
  path_[0]={point(start_),0,path_[1].name};cueCount_=0;
  // Decisions are generated at graph junctions/name changes, not every curve.
  s=state;
  for(uint32_t i=length-1;i>1;--i){
    const uint32_t prev=parent_[s];const auto &out=edges_[s-1],&in=edges_[prev-1];
    Turn turn=Turn::Continue;bool cue=false;const auto &junction=nodes_[in.to];
    // Out-degree is not junction degree: a one-way approach can have only two
    // exits and still require a same-name turn. Conversely a bend's reverse
    // edge is not a second forward choice. Count physical alternatives even
    // when signed restrictions make our selected turn mandatory.
    const uint32_t beforeState=parent_[prev];
    const uint32_t backNode=beforeState?edges_[beforeState-1].to:start_;
    bool otherExit=false;
    for(uint32_t e=junction.first;e<junction.first+junction.count;++e)
      if(e!=s-1&&edges_[e].to!=backNode){otherExit=true;break;}
    uint32_t before=i-2,after=i;
    while(before&&path_[i-1].meters-path_[before].meters<15)--before;
    while(after+1<length&&path_[after].meters-path_[i-1].meters<15)++after;
    const float angle=Backcountry::relativeBearing(Backcountry::bearingDegrees(path_[i-1].point,path_[after].point),
                         Backcountry::bearingDegrees(path_[before].point,path_[i-1].point));
    if(!(in.flags&1)&&(out.flags&1)){turn=Turn::EnterRoundabout;cue=true;}
    else if((in.flags&1)&&!(out.flags&1)){turn=Turn::ExitRoundabout;cue=true;}
    else if(!(in.flags&1)&&(otherExit||in.name!=out.name)&&fabsf(angle)>=28){
      turn=fabsf(angle)>155?Turn::UTurn:angle<0?Turn::Left:Turn::Right;cue=true;}
    if(cue){if(cueCount_+1>=kMaxCues){fail("Too many maneuvers; choose a shorter route");return;}
      cues_[cueCount_++]={i-1,turn};}
    s=prev;
  }
  std::reverse(cues_,cues_+cueCount_);cues_[cueCount_++]={length-1,Turn::End};
  freeSearch();state_=State::Ready;
}
OfflineRouter::Fix OfflineRouter::project(const GeoPoint &p,float hint,float course)const{
  Fix result;if(state_!=State::Ready||!validPoint(p))return result;
  float nearest=INFINITY,score=INFINITY;
  for(uint8_t pass=0;pass<2;++pass){
    for(uint32_t i=1;i<pathCount_;++i){if((i&255)==0)BackgroundService::run();float fraction,off;GeoPoint point;
      Backcountry::projectToSegment(p,path_[i-1].point,path_[i].point,fraction,point,off);
      const float progress=path_[i-1].meters+fraction*(path_[i].meters-path_[i-1].meters);
      if(!pass){nearest=std::min(nearest,off);continue;}if(off>nearest+12)continue;
      float candidate=off*2;
      if(isfinite(hint)){candidate+=fabsf(progress-hint)*0.08f;if(progress<hint-30)candidate+=60;}
      if(isfinite(course))candidate+=20*(1-cosf(float(Backcountry::relativeBearing(Backcountry::bearingDegrees(path_[i-1].point,path_[i].point),course)*DEG_TO_RAD)));
      if(candidate<score){score=candidate;result.valid=true;result.progress=progress;result.off=off;}
    }
  }
  if(!result.valid)return result;result.remaining=std::max(0.0f,distance()-result.progress);
  while(result.cue+1<cueCount_&&path_[cues_[result.cue].vertex].meters<result.progress-8)++result.cue;
  result.toTurn=std::max(0.0f,path_[cues_[result.cue].vertex].meters-result.progress);return result;
}
const char *OfflineRouter::cueName(uint16_t index)const{
  if(!cueCount_||!keptNames_||!path_)return "";const uint32_t v=std::min(cue(index).vertex+1,pathCount_-1);return keptNames_+path_[v].name;
}
const char *OfflineRouter::turnText(Turn turn){
  switch(turn){case Turn::Left:return "Turn left";case Turn::Right:return "Turn right";case Turn::UTurn:return "Make a U-turn";
    case Turn::EnterRoundabout:return "Enter roundabout";case Turn::ExitRoundabout:return "Exit roundabout";
    case Turn::End:return "Route ends";default:return "Continue";}
}
const char *OfflineRouter::voiceFile(Turn turn){
  switch(turn){case Turn::Left:return "/audio/turn_left.wav";case Turn::Right:return "/audio/turn_right.wav";case Turn::UTurn:return "/audio/u_turn.wav";
    case Turn::EnterRoundabout:return "/audio/roundabout.wav";case Turn::ExitRoundabout:return "/audio/exit_roundabout.wav";
    case Turn::End:return "/audio/route_ends.wav";default:return "/audio/continue.wav";}
}
