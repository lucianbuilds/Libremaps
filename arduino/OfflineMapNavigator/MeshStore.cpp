#include "MeshStore.h"
#include "MeshProto.h"
#include "BackgroundService.h"
#include <cstring>
#include <cstdio>
namespace {
constexpr const char *path="/mesh/messages.bin";
void put(uint8_t *out,uint32_t value){for(uint8_t i=0;i<4;++i)out[i]=value>>(8*i);}
uint32_t get(const uint8_t *p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
bool valid(const MeshtasticClient::Message &m){
  return memchr(m.text,0,sizeof(m.text))&&m.from>3&&m.from!=MeshtasticClient::Broadcast&&m.channel<8&&uint8_t(m.delivery)<=uint8_t(MeshtasticClient::Delivery::Unconfirmed)&&
    strlen(m.text)>0&&strlen(m.text)<=MeshtasticClient::MaxPayload;
}
}
bool MeshStore::fail(const char *message){snprintf(error_,sizeof(error_),"%s",message);return false;}
bool MeshStore::append(const MeshtasticClient::Message &m){
  if(!writable_)return false;if(!valid(m))return fail("Invalid chat record; not saved");
  card_.mkdir("/mesh");File f=card_.open(path,FILE_APPEND);
  if(!f)return fail("Chat SD log could not open; messages remain in RAM");
  if(f.size()%RecordBytes){writable_=false;return fail("Chat log has a partial tail; back it up before replacing");}
  uint8_t record[RecordBytes]{};memcpy(record,"MES1",4);
  put(record+4,m.id);put(record+8,m.from);put(record+12,m.to);put(record+16,m.time);
  record[20]=m.channel;record[21]=uint8_t(m.delivery);record[22]=(m.outgoing?1:0)|(m.unread?2:0);record[23]=m.reason;
  const uint16_t length=(uint16_t)strlen(m.text);record[24]=length&255;record[25]=length>>8;memcpy(record+28,m.text,length);
  put(record+316,MeshProto::hash(record,316));
  if(f.write(record,sizeof(record))!=sizeof(record)){writable_=false;return fail("Chat SD write failed; log preserved, messages remain in RAM");}
  f.flush();return true;
}
bool MeshStore::load(MeshtasticClient &client){
  error_[0]=0;writable_=true;
  File f=card_.open(path,FILE_READ);if(!f)return true;
  if(f.size()>0xffffffffULL)return fail("Chat log too large to read safely");
  const uint32_t complete=(uint32_t)(f.size()/RecordBytes);const uint32_t start=complete>128?complete-128:0;
  bool good=f.size()%RecordBytes==0;if(!good)writable_=false;
  if(!f.seek(start*RecordBytes))return fail("Chat history seek failed");
  uint8_t record[RecordBytes];
  for(uint32_t i=start;i<complete;++i){BackgroundService::run();
    if(f.read(record,sizeof(record))!=sizeof(record))return fail("Chat history SD read failed");
    const uint16_t length=uint16_t(record[24])|uint16_t(record[25])<<8;
    if(memcmp(record,"MES1",4)||get(record+316)!=MeshProto::hash(record,316)||!length||length>MeshtasticClient::MaxPayload||record[22]>3){good=false;continue;}
    MeshtasticClient::Message m;m.id=get(record+4);m.from=get(record+8);m.to=get(record+12);m.time=get(record+16);
    m.channel=record[20];m.delivery=(MeshtasticClient::Delivery)record[21];m.outgoing=record[22]&1;m.unread=record[22]&2;m.reason=record[23];
    MeshProto::cleanText(record+28,length,m.text,sizeof(m.text));
    if(!valid(m)){good=false;continue;}client.restore(m);
  }
  return good?true:fail("Chat history partly damaged; valid records were recovered");
}
