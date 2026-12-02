#include "MeshtasticClient.h"
#include "MeshProto.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
using MeshProto::Reader;using MeshProto::Field;using MeshProto::Writer;
bool scalar(const Field &f,uint8_t wire=0){return MeshProto::unsigned32(f,wire);}
bool validNode(uint32_t id){return id>3&&id!=MeshtasticClient::Broadcast;}
struct Report {GeoPoint point{};uint32_t time=0;bool positioned=false;};
bool position(const uint8_t *bytes,size_t size,Report &report){
  Reader reader(bytes,size);Field f;int32_t lat=0,lon=0;bool haveLat=false,haveLon=false;uint32_t timestamp=0;
  while(reader.next(f))switch(f.number){
    case 1:if(!scalar(f,5))return false;lat=int32_t(uint32_t(f.value));haveLat=true;break;
    case 2:if(!scalar(f,5))return false;lon=int32_t(uint32_t(f.value));haveLon=true;break;
    case 4:if(!scalar(f,5))return false;report.time=uint32_t(f.value);break;
    case 7:if(!scalar(f,5))return false;timestamp=uint32_t(f.value);break;
  }
  if(!reader.good()||haveLat!=haveLon)return false;
  if(haveLat){if(lat<-900000000||lat>900000000||lon<-1800000000||lon>1800000000)return false;
    report.point={lat/10,lon/10};report.positioned=lat||lon;}
  if(timestamp)report.time=timestamp;return true;
}
bool userInfo(const uint8_t *bytes,size_t size,char *name,size_t nameSize,char *shortName,size_t shortSize){
  Reader reader(bytes,size);Field f;
  while(reader.next(f))if(f.number==2||f.number==3){if(f.wire!=2)return false;
    MeshProto::cleanText(f.bytes,f.size,f.number==2?name:shortName,f.number==2?nameSize:shortSize);}
  return reader.good();
}
}
void MeshtasticClient::note(const char *message){snprintf(error_,sizeof(error_),"%s",message);++generation_;}
bool MeshtasticClient::transmit(const uint8_t *bytes,size_t size){
  if(!write_||!size||size>MaxFrame)return false;
  uint8_t framed[MaxFrame+4]={0x94,0xc3,uint8_t(size>>8),uint8_t(size)};
  memcpy(framed+4,bytes,size);return write_(framed,size+4,context_);
}
bool MeshtasticClient::requestConfig(uint32_t now){
  // Nonce increments each retry/reconnect; an old config_complete cannot unlock
  // sending in a different radio session. These requests are local UART only.
  if(!++nonce_)++nonce_;uint8_t data[8];Writer w(data,sizeof(data));w.integer(3,nonce_);
  requestAt_=lastHeartbeat_=now;configComplete_=false;localId_=0;for(auto &c:channels_)c={};link_=Link::Syncing;++attempts_;++generation_;
  if(!transmit(data,w.size())){gatewayGps_.reset();gatewayIdentity_=0;link_=Link::NoRadio;note("Serial write failed; check the radio link");return false;}return true;
}
bool MeshtasticClient::connect(uint32_t now,uint32_t seed){
  gatewayGps_.reset();gatewayIdentity_=0;
  if(link_!=Link::Off)disconnect();nonce_=seed?seed:1;sequence_=seed^0xa5a55a5aUL;
  localId_=0;nodeCount_=0;for(auto &c:channels_)c={};
  queueCount_=queueHead_=frameState_=0;frameUsed_=frameLength_=0;
  attempts_=0;needSync_=false;handledDrops_=dropped_;lastFrameAt_=0;error_[0]=0;
  return requestConfig(now);
}
void MeshtasticClient::disconnect(){
  gatewayGps_.reset();gatewayIdentity_=0;
  if(link_!=Link::Off){uint8_t bytes[]={0x20,1};transmit(bytes,sizeof(bytes));}
  link_=Link::Off;localId_=0;configComplete_=false;needSync_=false;queueCount_=frameState_=0;
  for(uint8_t i=0;i<messageCount_;++i){auto &m=messages_[i];
    if(m.outgoing&&(m.delivery==Delivery::Submitted||m.delivery==Delivery::Queued)){m.delivery=Delivery::Unconfirmed;changed(m);}}
  ++generation_;
}
void MeshtasticClient::ingest(uint8_t byte,uint32_t now){
  if(link_==Link::Off||link_==Link::NoRadio)return;
  if(frameState_&&uint32_t(now-byteAt_)>2000){frameState_=0;frameUsed_=frameLength_=0;++malformed_;}
  byteAt_=now;
  switch(frameState_){
    case 0:if(byte==0x94)frameState_=1;break;
    case 1:frameState_=byte==0xc3?2:byte==0x94?1:0;break;
    case 2:frameLength_=uint16_t(byte)<<8;frameState_=3;break;
    case 3:
      frameLength_|=byte;frameUsed_=0;
      if(!frameLength_||frameLength_>MaxFrame){++malformed_;frameState_=byte==0x94?1:0;}else frameState_=4;break;
    case 4:
      frame_[frameUsed_++]=byte;
      if(frameUsed_==frameLength_){
        if(queueCount_<QueueFrames){auto &frame=frames_[(queueHead_+queueCount_)%QueueFrames];frame.size=frameLength_;frame.receivedAt=now;memcpy(frame.bytes,frame_,frameLength_);++queueCount_;}
        else ++dropped_;
        frameState_=0;frameUsed_=frameLength_=0;
      }break;
  }
}
void MeshtasticClient::poll(uint32_t now){
  if(link_==Link::Off||link_==Link::NoRadio)return;
  if(handledDrops_!=dropped_){handledDrops_=dropped_;needSync_=true;configComplete_=false;
    gatewayGps_.reset();gatewayIdentity_=0;
    note("Radio receive overflow; some messages may be missing");}
  // Copy before releasing a queue slot: persistence hooks can service UART
  // while writing SD, so ingest must never overwrite a packet being decoded.
  for(uint8_t count=0;count<8&&queueCount_;++count){const Frame frame=frames_[queueHead_];
    queueHead_=(queueHead_+1)%QueueFrames;--queueCount_;
    if(fromRadio(frame.bytes,frame.size,now,frame.receivedAt))lastFrameAt_=now;else ++malformed_;
  }
  if(needSync_&&!queueCount_){needSync_=false;localId_=0;attempts_=0;requestConfig(now);}
  if(link_==Link::Syncing&&uint32_t(now-requestAt_)>=10000){
    if(attempts_<3)requestConfig(now);
    else{link_=Link::NoRadio;gatewayGps_.reset();gatewayIdentity_=0;note("No Meshtastic API response; check wiring, baud and PROTO mode");
      for(uint8_t i=0;i<messageCount_;++i){auto &m=messages_[i];if(m.outgoing&&(m.delivery==Delivery::Submitted||m.delivery==Delivery::Queued)){m.delivery=Delivery::Unconfirmed;changed(m);}}}
  }
  if(link_==Link::Ready&&uint32_t(now-requestAt_)>=90000){attempts_=0;requestConfig(now);}
  else if(link_==Link::Ready&&uint32_t(now-lastHeartbeat_)>=30000){
    const uint8_t heartbeat[]={0x3a,0};lastHeartbeat_=now;if(!transmit(heartbeat,sizeof(heartbeat))){disconnect();link_=Link::NoRadio;note("Radio heartbeat UART write failed");}}
  for(uint8_t i=0;i<messageCount_;++i){auto &m=messages_[i];
    if(m.outgoing&&!m.restored&&(m.delivery==Delivery::Submitted||m.delivery==Delivery::Queued)&&uint32_t(now-m.receivedAt)>=120000){
      m.delivery=Delivery::Unconfirmed;changed(m);}}
}
bool MeshtasticClient::fromRadio(const uint8_t *bytes,size_t size,uint32_t now,uint32_t frameAt){
  Reader reader(bytes,size);Field f,payload;bool have=false;
  while(reader.next(f)){
    if(f.number==1){if(!scalar(f))return false;continue;}
    if(f.number==2||f.number==3||f.number==4||f.number==7||f.number==8||f.number==10||f.number==11){
      if(have)return false;payload=f;have=true;}
  }
  if(!reader.good())return false;if(!have)return true;
  if(payload.number==7){if(!scalar(payload))return false;
    if(uint32_t(payload.value)==nonce_){configComplete_=true;if(validNode(localId_)&&!needSync_){link_=Link::Ready;attempts_=0;++generation_;}}return true;}
  if(payload.number==8){if(!scalar(payload)||payload.value>1)return false;
    if(payload.value){needSync_=true;localId_=0;link_=Link::Syncing;configComplete_=false;
      gatewayGps_.reset();gatewayIdentity_=0;
      for(uint8_t i=0;i<messageCount_;++i){auto &m=messages_[i];if(m.outgoing&&(m.delivery==Delivery::Submitted||m.delivery==Delivery::Queued)){m.delivery=Delivery::Unconfirmed;changed(m);}}
      for(auto &c:channels_)c={};note("Radio restarted; synchronizing again");}return true;}
  if(payload.wire!=2)return false;
  switch(payload.number){
    case 2:return meshPacket(payload.bytes,payload.size,now,frameAt);
    case 3:{Reader r(payload.bytes,payload.size);Field field;uint32_t id=0;
      while(r.next(field))if(field.number==1){if(!scalar(field))return false;id=uint32_t(field.value);}
      if(!r.good())return false;if(validNode(id)){
        if(link_==Link::Ready&&validNode(localId_)&&localId_!=id){
          gatewayGps_.reset();gatewayIdentity_=0;needSync_=true;configComplete_=false;link_=Link::Syncing;
          note("Node identity changed; synchronizing again");return true;
        }
        if(gatewayIdentity_&&gatewayIdentity_!=id)gatewayGps_.reset();gatewayIdentity_=id;
        localId_=id;if(configComplete_&&!needSync_)link_=Link::Ready;++generation_;}return true;}
    case 4:return nodeInfo(payload.bytes,payload.size,now);
    case 10:return channelInfo(payload.bytes,payload.size);
    case 11:return queueStatus(payload.bytes,payload.size);
  }return true;
}
MeshtasticClient::Node &MeshtasticClient::retainNode(uint32_t id,uint32_t now){
  for(uint8_t i=0;i<nodeCount_;++i)if(nodes_[i].id==id){nodes_[i].updatedAt=now;return nodes_[i];}
  uint8_t index=nodeCount_;if(nodeCount_<MaxNodes)++nodeCount_;
  else{index=0;for(uint8_t i=1;i<MaxNodes;++i)if(uint32_t(now-nodes_[i].updatedAt)>uint32_t(now-nodes_[index].updatedAt))index=i;}
  nodes_[index]={};nodes_[index].id=id;nodes_[index].updatedAt=now;++generation_;return nodes_[index];
}
bool MeshtasticClient::nodeInfo(const uint8_t *bytes,size_t size,uint32_t now){
  Reader reader(bytes,size);Field f;Node next;Report report;bool haveUser=false,havePosition=false;
  while(reader.next(f))switch(f.number){
    case 1:if(!scalar(f))return false;next.id=uint32_t(f.value);break;
    case 2:if(f.wire!=2||!userInfo(f.bytes,f.size,next.name,sizeof(next.name),next.shortName,sizeof(next.shortName)))return false;haveUser=true;break;
    case 3:if(f.wire!=2||!position(f.bytes,f.size,report))return false;havePosition=true;break;
    case 5:if(!scalar(f,5))return false;next.lastHeard=uint32_t(f.value);break;
  }
  if(!reader.good()||!validNode(next.id))return false;
  Node &node=retainNode(next.id,now);const Node old=node;
  if(haveUser){memcpy(node.name,next.name,sizeof(node.name));memcpy(node.shortName,next.shortName,sizeof(node.shortName));}
  node.lastHeard=std::max(node.lastHeard,next.lastHeard);
  if(havePosition&&(!node.positionTime||!report.time||report.time>=node.positionTime)){
    node.point=report.point;node.hasPosition=report.positioned;node.positionTime=report.time;}
  if(memcmp(&old,&node,sizeof(node)))++generation_;return true;
}
bool MeshtasticClient::channelInfo(const uint8_t *bytes,size_t size){
  Reader reader(bytes,size);Field f;uint32_t index=0,role=0;Channel next;bool settings=false;
  while(reader.next(f))switch(f.number){
    case 1:if(!scalar(f))return false;index=uint32_t(f.value);break;
    case 2:{if(f.wire!=2)return false;Reader r(f.bytes,f.size);Field field;
      while(r.next(field))if(field.number==3){if(field.wire!=2)return false;MeshProto::cleanText(field.bytes,field.size,next.name,sizeof(next.name));}
      if(!r.good())return false;settings=true;break;}
    case 3:if(!scalar(f)||f.value>2)return false;role=uint32_t(f.value);break;
  }
  if(!reader.good()||index>=8)return false;next.known=true;next.enabled=role>0&&settings;
  if(!next.name[0])snprintf(next.name,sizeof(next.name),"Channel %lu",(unsigned long)index);
  if(memcmp(&next,&channels_[index],sizeof(next))){channels_[index]=next;++generation_;}return true;
}
bool MeshtasticClient::meshPacket(const uint8_t *bytes,size_t size,uint32_t now,uint32_t frameAt){
  Reader reader(bytes,size);Field f;uint32_t from=0,to=0,id=0,epoch=0,channel=0,proof=0;const uint8_t *decoded=nullptr;size_t decodedSize=0;bool encrypted=false;
  bool localEnvelope=true;uint32_t fields=0;
  while(reader.next(f)){
    if(f.number>=32||(fields&(1UL<<f.number)))localEnvelope=false;
    else fields|=1UL<<f.number;
    if(f.number!=1&&f.number!=2&&f.number!=4&&
       !(((f.number==3||f.number==12||f.number==14)&&f.wire==0&&f.value==0)||
         ((f.number==6||f.number==7||f.number==8)&&f.wire==5&&f.value==0)))localEnvelope=false;
    switch(f.number){
    case 1:case 2:case 6:case 7:
      if(!scalar(f,5))return false;
      if(f.number==1)from=uint32_t(f.value);else if(f.number==2)to=uint32_t(f.value);else if(f.number==6)id=uint32_t(f.value);else epoch=uint32_t(f.value);break;
    case 3:if(!scalar(f)||f.value>=8)return false;channel=uint32_t(f.value);break;
    case 4:if(f.wire!=2||decoded||encrypted)return false;decoded=f.bytes;decodedSize=f.size;break;
    case 5:if(f.wire!=2||decoded||encrypted)return false;encrypted=true;break;
    case 23:if(!scalar(f))return false;proof=uint32_t(f.value);break;
  }}
  if(!reader.good())return false;if(!decoded)return true;
  Reader data(decoded,decodedSize);uint32_t port=0,requestId=0;const uint8_t *payload=nullptr;size_t payloadSize=0;
  uint32_t dataFields=0;
  while(data.next(f)){
    if(f.number>=32||(dataFields&(1UL<<f.number))|| (f.number!=1&&f.number!=2))localEnvelope=false;
    else dataFields|=1UL<<f.number;
    switch(f.number){
    case 1:if(!scalar(f))return false;port=uint32_t(f.value);break;
    case 2:if(f.wire!=2||f.size>MaxPayload)return false;payload=f.bytes;payloadSize=f.size;break;
    case 6:if(!scalar(f,5))return false;requestId=uint32_t(f.value);break;
  }}
  if(!data.good())return false;
  if(port==256){
    if(link_!=Link::Ready||needSync_||!localEnvelope||from!=localId_||to!=localId_||!validNode(localId_)||!payload)return true;
    return gatewayGps_.ingest(payload,payloadSize,frameAt,now);
  }
  if(port==5&&payload&&requestId){ // ROUTING_APP, not an arbitrary response.
    Reader routing(payload,payloadSize);bool haveReason=false;uint32_t reason=0;
    while(routing.next(f))if(f.number==3){if(!scalar(f)||f.value>255)return false;haveReason=true;reason=uint32_t(f.value);}
    if(!routing.good())return false;if(!haveReason)return true;
    if(to&&to!=localId_)return true;
    for(uint8_t i=0;i<messageCount_;++i){auto &m=messages_[i];
      if(m.outgoing&&!m.restored&&m.id==requestId&&m.from==localId_&&m.delivery!=Delivery::Verified){
        m.reason=uint8_t(reason);
        m.delivery=reason?Delivery::Failed:(m.to!=Broadcast&&from==m.to&&proof==1)?Delivery::Verified:Delivery::AckReported;
        changed(m);break;}}
  }else if(port==1&&payload&&payloadSize&&validNode(from)){
    Message m;m.id=id;m.from=from;m.to=to;m.channel=uint8_t(channel);m.time=epoch;m.receivedAt=now;
    MeshProto::cleanText(payload,payloadSize,m.text,sizeof(m.text));m.unread=from!=localId_;
    // Reflected local transmissions are not new incoming messages.
    if(from==localId_){for(uint8_t i=0;i<messageCount_;++i)if(messages_[i].outgoing&&messages_[i].id==id)return true;}
    if(id)for(uint8_t i=0;i<messageCount_;++i){const auto &old=messages_[i];if(!old.outgoing&&old.id==id&&old.from==from&&old.channel==channel&&!strcmp(old.text,m.text))return true;}
    auto &stored=retainMessage(m);changed(stored);
    if(from!=localId_){auto &node=retainNode(from,now);node.lastHeard=std::max(node.lastHeard,epoch);}
  }else if((port==3||port==4)&&payload&&validNode(from)){
    if(port==3){Report report;if(!position(payload,payloadSize,report))return false;auto &node=retainNode(from,now);
      if(!node.positionTime||!report.time||report.time>=node.positionTime){node.point=report.point;node.hasPosition=report.positioned;node.positionTime=report.time;++generation_;}}
    else{char name[40]{},shortName[8]{};if(!userInfo(payload,payloadSize,name,sizeof(name),shortName,sizeof(shortName)))return false;
      auto &node=retainNode(from,now);memcpy(node.name,name,sizeof(name));memcpy(node.shortName,shortName,sizeof(shortName));++generation_;}
  }
  return true;
}
bool MeshtasticClient::queueStatus(const uint8_t *bytes,size_t size){
  Reader reader(bytes,size);Field f;uint32_t id=0,result=0;
    while(reader.next(f))if(f.number==1||f.number==4){
      if(f.number==1){if(f.wire!=0||(f.value>0xffffffffULL&&f.value<0xffffffff80000000ULL))return false;result=uint32_t(f.value);}
      else{if(!scalar(f))return false;id=uint32_t(f.value);}}
  if(!reader.good())return false;
  for(uint8_t i=0;i<messageCount_;++i){auto &m=messages_[i];if(id&&m.outgoing&&!m.restored&&m.from==localId_&&m.id==id){
    if(m.delivery==Delivery::Submitted||m.delivery==Delivery::Queued){m.reason=uint8_t(std::min<uint32_t>(result,255));m.delivery=result?Delivery::Failed:Delivery::Queued;changed(m);}break;}}
  return true;
}
MeshtasticClient::Message &MeshtasticClient::retainMessage(const Message &message,bool imported){
  for(uint8_t i=0;imported&&i<messageCount_;++i){auto &old=messages_[i];
    if(message.id&&old.id==message.id&&old.from==message.from&&old.outgoing==message.outgoing&&old.channel==message.channel&&(!strcmp(old.text,message.text))){
      const uint32_t uid=old.uid;old=message;old.uid=uid;return old;}}
  const uint8_t n=messageCount_<MaxMessages?messageCount_++:MaxMessages-1;
  for(uint8_t i=n;i>0;--i)messages_[i]=messages_[i-1];messages_[0]=message;
  if(!++uid_)++uid_;messages_[0].uid=uid_;return messages_[0];
}
void MeshtasticClient::changed(Message &m){++generation_;if(hook_)hook_(m,hookContext_);}
bool MeshtasticClient::sendText(uint32_t destination,uint8_t channel,const char *text,uint32_t epoch,uint32_t now){
  if(link_!=Link::Ready||!validNode(localId_)||needSync_){note("Connect to a configured radio before sending");return false;}
  if(channel>=8||!channels_[channel].enabled){note("Choose an enabled radio channel");return false;}
  if((destination!=Broadcast&&!validNode(destination))||destination==localId_){note("Choose another node or a channel broadcast");return false;}
  const size_t length=text?strlen(text):0;
  if(!length||length>MaxPayload){note("Message must contain 1 to 233 UTF-8 bytes");return false;}
  if(sent_&&uint32_t(now-lastSendAt_)<10000){note("Wait 10 seconds between messages to limit airtime");return false;}
  Message message;MeshProto::cleanText((const uint8_t*)text,length,message.text,sizeof(message.text));
  // Outbound text must be unchanged: no silent UTF-8 substitution/truncation.
  if(strcmp(text,message.text)){note("Message contains invalid text or control characters");return false;}
  if(!++sequence_)++sequence_;const uint32_t id=sequence_;
  uint8_t dataBytes[250],packetBytes[320],toRadio[340];
  Writer data(dataBytes,sizeof(dataBytes));data.integer(1,1);data.bytes(2,(const uint8_t*)text,length);data.integer(9,0); // no MQTT upload consent
  Writer packet(packetBytes,sizeof(packetBytes));packet.fixed(2,destination);packet.integer(3,channel);packet.bytes(4,dataBytes,data.size());
  packet.fixed(6,id);packet.integer(9,3);packet.integer(10,1);
  Writer out(toRadio,sizeof(toRadio));out.bytes(1,packetBytes,packet.size());
  if(!data.size()||!packet.size()||!out.size()||!transmit(toRadio,out.size())){note("Message was not submitted: UART write failed");return false;}
  sent_=true;lastSendAt_=now;message.id=id;message.from=localId_;message.to=destination;message.channel=channel;
  message.time=epoch;message.receivedAt=now;message.delivery=Delivery::Submitted;message.outgoing=true;
  auto &stored=retainMessage(message);changed(stored);error_[0]=0;return true;
}
void MeshtasticClient::markRead(uint32_t uid){for(uint8_t i=0;i<messageCount_;++i)if(messages_[i].uid==uid&&messages_[i].unread){messages_[i].unread=false;changed(messages_[i]);}}
void MeshtasticClient::restore(const Message &message){Message m=message;m.restored=true;m.receivedAt=0;
  if(m.outgoing&&(m.delivery==Delivery::Submitted||m.delivery==Delivery::Queued))m.delivery=Delivery::Unconfirmed;
  retainMessage(m,true);++generation_;
}
uint8_t MeshtasticClient::unreadCount()const{uint8_t n=0;for(uint8_t i=0;i<messageCount_;++i)if(messages_[i].unread)++n;return n;}
const MeshtasticClient::Message *MeshtasticClient::findMessage(uint32_t uid)const{for(uint8_t i=0;i<messageCount_;++i)if(messages_[i].uid==uid)return &messages_[i];return nullptr;}
const MeshtasticClient::Node *MeshtasticClient::findNode(uint32_t id)const{for(uint8_t i=0;i<nodeCount_;++i)if(nodes_[i].id==id)return &nodes_[i];return nullptr;}
const char *MeshtasticClient::deliveryLabel(Delivery d){switch(d){case Delivery::Received:return "Received (identity unverified)";case Delivery::Submitted:return "Submitted to radio";
  case Delivery::Queued:return "Radio queued; not delivered";case Delivery::AckReported:return "ACK reported; receipt unverified";case Delivery::Verified:return "Recipient delivery verified by radio";
  case Delivery::Failed:return "Radio reported failure";default:return "Unconfirmed; no automatic resend";}}
