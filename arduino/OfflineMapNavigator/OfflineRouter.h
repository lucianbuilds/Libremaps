#pragma once
#include <FS.h>
#include <math.h>
#include "MapTypes.h"

// RNG1 is an offline, directed OSM graph, independent of map drawing packs.
// Search state is an ARRIVAL EDGE, not just a junction, so turn restrictions
// remain correct when a junction is reached from different directions.
class OfflineRouter {
 public:
  enum class State : uint8_t { Empty, Loading, Searching, Ready, Failed };
  enum class Turn : uint8_t { Continue, Left, Right, UTurn, EnterRoundabout, ExitRoundabout, End };
  struct Vertex { GeoPoint point; float meters; uint32_t name; };
  struct Cue { uint32_t vertex; Turn turn; };
  struct Fix { bool valid=false; float off=0,progress=0,remaining=0,toTurn=0; uint16_t cue=0; };
  explicit OfflineRouter(fs::FS &card):card_(card){}
  ~OfflineRouter(){clear();}
  bool begin(const GeoPoint &start,const GeoPoint &finish,bool driving);
  // UI uses this entry point, then step(): at most one 4 KiB read or bounded
  // validation batch per call. clear() cancels loading and closes the SD file.
  bool beginAsync(const GeoPoint &start,const GeoPoint &finish,bool driving);
  bool busy()const{return state_==State::Loading||state_==State::Searching;}
  const char *loadingStage()const;
  uint8_t loadingPercent()const;
  void step(uint16_t expansions=96);
  void clear();
  State state()const{return state_;}
  const char *error()const{return error_;}
  uint32_t explored()const{return explored_;}
  uint32_t searchMemoryBytes()const{return uint32_t(searchBytes_);}
  const Vertex *vertices()const{return path_;}
  uint32_t count()const{return pathCount_;}
  float distance()const{return pathCount_?path_[pathCount_-1].meters:0;}
  float startOffset()const{return startOffset_;}
  float endOffset()const{return endOffset_;}
  Fix project(const GeoPoint &point,float progressHint=NAN,float course=NAN)const;
  const Cue &cue(uint16_t index)const{
    static constexpr Cue empty{0,Turn::Continue};
    return cueCount_?cues_[index<cueCount_?index:cueCount_-1]:empty;
  }
  const char *cueName(uint16_t index)const;
  static const char *turnText(Turn turn);
  static const char *voiceFile(Turn turn);
 private:
  struct Node { int32_t lat,lon; uint32_t first,count; };
  struct Edge { uint32_t to; float meters; uint32_t name,flags; };
  struct Ban { uint32_t from,to; };
  static constexpr uint32_t kNone=0xffffffffUL,kMaxPath=16000,kMaxCues=384;
  fs::FS &card_; State state_=State::Empty;
  uint8_t *graph_=nullptr; Node *nodes_=nullptr; Edge *edges_=nullptr; Ban *bans_=nullptr;
  char *names_=nullptr,*keptNames_=nullptr; uint32_t nodeCount_=0,edgeCount_=0,banCount_=0,nameBytes_=0;
  uint8_t *scratch_=nullptr; float *cost_=nullptr; uint32_t *parent_=nullptr,*heap_=nullptr; int32_t *position_=nullptr;
  uint32_t heapCount_=0,start_=0,goal_=0,explored_=0; float startOffset_=0,endOffset_=0;
  uint64_t searchBytes_=0;
  enum class LoadPhase : uint8_t { Read, Nodes, Edges, Bans, Initialize };
  LoadPhase loadPhase_=LoadPhase::Read;
  File loadFile_;
  GeoPoint loadStart_{},loadFinish_{};
  bool loadDriving_=false;
  uint32_t loadCursor_=0,loadBytes_=0,loadHash_=0,expectedHash_=0,nextEdge_=0;
  Vertex *path_=nullptr; uint32_t pathCount_=0; Cue cues_[kMaxCues]{}; uint16_t cueCount_=0;
  char error_[88]{};
  void fail(const char *message);
  void freeSearch();
  void loadStep();
  bool forbidden(uint32_t incoming,uint32_t outgoing)const;
  void push(uint32_t state);
  uint32_t pop();
  void finish(uint32_t state);
  GeoPoint point(uint32_t node)const{return {nodes_[node].lat,nodes_[node].lon};}
};
