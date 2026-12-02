#pragma once
#include <stdint.h>
#include <stddef.h>
#include "MapTypes.h"
#include "GatewayGps.h"

// UART streaming API client for a SEPARATE node running Meshtastic firmware.
// No LoRa driver, region changes, channel keys, automatic GPS publishing,
// radio configuration writes or offline-message retransmission live here.
class MeshtasticClient {
 public:
  static constexpr uint32_t Broadcast=0xffffffffUL;
  static constexpr uint16_t MaxPayload=233;
  static constexpr uint8_t MaxNodes=32,MaxMessages=32;
  enum class Link:uint8_t {Off,Syncing,Ready,NoRadio};
  enum class Delivery:uint8_t {Received,Submitted,Queued,AckReported,Verified,Failed,Unconfirmed};
  struct Message {
    uint32_t uid=0,id=0,from=0,to=0,time=0,receivedAt=0;
    uint8_t channel=0,reason=0;Delivery delivery=Delivery::Received;
    bool outgoing=false,unread=false,restored=false;
    char text[MaxPayload+1]{};
  };
  struct Node {
    uint32_t id=0,lastHeard=0,positionTime=0,updatedAt=0;
    GeoPoint point{};bool hasPosition=false;
    char name[40]{},shortName[8]{};
  };
  struct Channel {bool known=false,enabled=false;char name[24]{};};
  using Write=bool (*)(const uint8_t*,size_t,void*);
  using MessageHook=void (*)(const Message&,void*);
  void attach(Write write,void *context){write_=write;context_=context;}
  void setMessageHook(MessageHook hook,void *context){hook_=hook;hookContext_=context;}
  bool connect(uint32_t now,uint32_t randomSeed);
  void disconnect();
  // ingest is safe in BackgroundService: framing/queue only, no app state/SD.
  void ingest(uint8_t byte,uint32_t now);
  void poll(uint32_t now);
  bool sendText(uint32_t destination,uint8_t channel,const char *text,uint32_t epoch,uint32_t now);
  void markRead(uint32_t uid);
  void restore(const Message &message);
  Link link()const{return link_;}
  uint32_t localId()const{return localId_;}
  uint32_t generation()const{return generation_;}
  uint32_t droppedFrames()const{return dropped_;}
  uint32_t malformedFrames()const{return malformed_;}
  uint32_t lastFrameAt()const{return lastFrameAt_;}
  uint8_t nodeCount()const{return nodeCount_;}
  uint8_t messageCount()const{return messageCount_;}
  uint8_t unreadCount()const;
  const Message *message(uint8_t index)const{return index<messageCount_?&messages_[index]:nullptr;}
  const Message *findMessage(uint32_t uid)const;
  const Node *node(uint8_t index)const{return index<nodeCount_?&nodes_[index]:nullptr;}
  const Node *findNode(uint32_t id)const;
  const Channel &channel(uint8_t index)const{return channels_[index<8?index:0];}
  const char *error()const{return error_;}
  GatewayGps &gatewayGps(){return gatewayGps_;}
  static const char *deliveryLabel(Delivery delivery);
 private:
  static constexpr uint16_t MaxFrame=512;
  static constexpr uint8_t QueueFrames=16;
  struct Frame {uint16_t size=0;uint32_t receivedAt=0;uint8_t bytes[MaxFrame];};
  Frame frames_[QueueFrames];uint8_t queueHead_=0,queueCount_=0;
  uint8_t frame_[MaxFrame]{};uint16_t frameUsed_=0,frameLength_=0;uint8_t frameState_=0;
  uint32_t byteAt_=0,dropped_=0,malformed_=0,handledDrops_=0;
  Node nodes_[MaxNodes]{};uint8_t nodeCount_=0;
  Message messages_[MaxMessages]{};uint8_t messageCount_=0;
  Channel channels_[8]{};
  Write write_=nullptr;void *context_=nullptr;MessageHook hook_=nullptr;void *hookContext_=nullptr;
  Link link_=Link::Off;uint32_t nonce_=0,sequence_=0,localId_=0,generation_=0,uid_=0;
  uint32_t requestAt_=0,lastFrameAt_=0,lastHeartbeat_=0,lastSendAt_=0;
  bool sent_=false,configComplete_=false,needSync_=false;uint8_t attempts_=0;
  char error_[88]{};
  GatewayGps gatewayGps_;uint32_t gatewayIdentity_=0;
  bool transmit(const uint8_t *bytes,size_t size);
  bool requestConfig(uint32_t now);
  bool fromRadio(const uint8_t *bytes,size_t size,uint32_t now,uint32_t frameAt);
  bool meshPacket(const uint8_t *bytes,size_t size,uint32_t now,uint32_t frameAt);
  bool nodeInfo(const uint8_t *bytes,size_t size,uint32_t now);
  bool channelInfo(const uint8_t *bytes,size_t size);
  bool queueStatus(const uint8_t *bytes,size_t size);
  Node &retainNode(uint32_t id,uint32_t now);
  Message &retainMessage(const Message &message,bool imported=false);
  void changed(Message &message);
  void note(const char *message);
};
