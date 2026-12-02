#include "MeshtasticClient.h"
#include "MeshStore.h"
#include "MeshProto.h"
#include "GpsPins.h"
#include <iostream>
#include <vector>
#include <string>
#include <cstring>

namespace {
using Bytes=std::vector<uint8_t>;
// Independent wire fixture builder: deliberately not MeshProto::Writer.
void vint(Bytes &v,uint64_t n){do{uint8_t b=n&127;n>>=7;v.push_back(b|(n?128:0));}while(n);}
void integer(Bytes &v,unsigned f,uint64_t n){vint(v,f<<3);vint(v,n);}
void fixed(Bytes &v,unsigned f,uint32_t n){vint(v,(f<<3)|5);for(int i=0;i<4;++i)v.push_back(n>>(8*i));}
void blob(Bytes &v,unsigned f,const Bytes &b){vint(v,(f<<3)|2);vint(v,b.size());v.insert(v.end(),b.begin(),b.end());}
Bytes string(const char *s){return Bytes(s,s+strlen(s));}
Bytes wrapped(unsigned field,const Bytes &b){Bytes v;blob(v,field,b);return v;}
Bytes myInfo(uint32_t id){Bytes v;integer(v,1,id);return wrapped(3,v);}
Bytes complete(uint32_t nonce){Bytes v;integer(v,7,nonce);return v;}
Bytes channel(uint32_t index=0,bool enabled=true){Bytes settings;blob(settings,3,string("Hiking"));Bytes v;integer(v,1,index);blob(v,2,settings);integer(v,3,enabled?1:0);return wrapped(10,v);}
Bytes packet(uint32_t from,uint32_t to,uint32_t id,uint32_t port,const Bytes &payload,uint32_t request=0,uint32_t proof=0){
  Bytes data;integer(data,1,port);blob(data,2,payload);if(request)fixed(data,6,request);
  Bytes mesh;fixed(mesh,1,from);fixed(mesh,2,to);blob(mesh,4,data);fixed(mesh,6,id);fixed(mesh,7,1700000000);if(proof)integer(mesh,23,proof);
  return wrapped(2,mesh);
}
Bytes routing(uint32_t request,uint32_t from,uint32_t to,uint32_t reason=0,uint32_t proof=0){Bytes payload;integer(payload,3,reason);return packet(from,to,500,5,payload,request,proof);}
Bytes queue(uint32_t id,uint64_t result){Bytes body;integer(body,1,result);integer(body,4,id);return wrapped(11,body);}
Bytes node(uint32_t id,int32_t lat=378000000,int32_t lon=-1222700000,uint32_t time=1699999000){
  Bytes user;blob(user,2,string("Backcountry friend"));blob(user,3,string("BC"));
  Bytes pos;fixed(pos,1,uint32_t(lat));fixed(pos,2,uint32_t(lon));fixed(pos,4,time);
  Bytes n;integer(n,1,id);blob(n,2,user);blob(n,3,pos);fixed(n,5,time+50);return wrapped(4,n);
}
struct Link {std::vector<Bytes> sent;bool fail=false;};
bool write(const uint8_t *b,size_t n,void *ctx){auto &link=*(Link*)ctx;if(link.fail)return false;link.sent.emplace_back(b,b+n);return true;}
void feed(MeshtasticClient &client,const Bytes &b,uint32_t now,bool poll=true){
  for(uint8_t c:Bytes{0x94,0xc3,uint8_t(b.size()>>8),uint8_t(b.size())})client.ingest(c,now);
  for(uint8_t c:b)client.ingest(c,now);if(poll)client.poll(now);
}
void ready(MeshtasticClient &c,uint32_t now,uint32_t seed=7){c.connect(now,seed);feed(c,myInfo(0x12345678),now+1);feed(c,channel(),now+2);feed(c,complete(seed+1),now+3);}
struct Persistence {MeshStore *store;unsigned calls=0;bool good=true;};
void persist(const MeshtasticClient::Message &m,void *ctx){auto &p=*(Persistence*)ctx;++p.calls;p.good=p.store->append(m)&&p.good;}
}
int main(){int checks=0,failures=0;auto check=[&](bool good){++checks;if(!good){++failures;std::cerr<<"FAIL "<<checks<<"\n";}};
  MeshtasticClient client;Link link;client.attach(write,&link);
  check(client.link()==MeshtasticClient::Link::Off);
  feed(client,node(55),10);check(!client.nodeCount()&&link.sent.empty());
  check(!client.sendText(MeshtasticClient::Broadcast,0,"Hello",0,10)&&link.sent.empty());
  check(client.connect(100,7));check(link.sent.back()==Bytes({0x94,0xc3,0,2,0x18,8}));
  feed(client,complete(7),110);feed(client,myInfo(0x12345678),111);feed(client,channel(),112);check(client.link()==MeshtasticClient::Link::Syncing);
  feed(client,complete(8),113);check(client.link()==MeshtasticClient::Link::Ready&&client.localId()==0x12345678);
  check(client.channel(0).enabled&&!strcmp(client.channel(0).name,"Hiking"));
  feed(client,node(55),115);check(client.nodeCount()==1);const auto *peer=client.findNode(55);
  check(peer&&peer->hasPosition&&peer->point.latE6==37800000&&peer->point.lonE6==-122270000&&peer->positionTime==1699999000);
  check(peer&&!strcmp(peer->name,"Backcountry friend"));
  feed(client,node(56,0,0),116);check(client.findNode(56)&&!client.findNode(56)->hasPosition);
  feed(client,node(57,900000001,10),117);check(!client.findNode(57));
  feed(client,packet(55,MeshtasticClient::Broadcast,1000,1,string("Hello from trail")),120);
  check(client.messageCount()==1&&client.unreadCount()==1&&!strcmp(client.message(0)->text,"Hello from trail"));
  const uint32_t uid=client.message(0)->uid;client.markRead(uid);check(!client.unreadCount());
  feed(client,packet(55,MeshtasticClient::Broadcast,1000,1,string("Hello from trail")),121);check(client.messageCount()==1&&!client.unreadCount());
  check(client.sendText(55,0,"Meet at trailhead",1700000000,200));
  const auto sent=*client.message(0);check(sent.outgoing&&sent.delivery==MeshtasticClient::Delivery::Submitted&&sent.from==0x12345678);
  // Golden encoding from the official schema: ToRadio.packet(1), MeshPacket
  // to(2/fixed32), channel(3), decoded(4), id(6/fixed32), hops(9), want_ack(10).
  Bytes data;integer(data,1,1);blob(data,2,string("Meet at trailhead"));integer(data,9,0);
  Bytes mesh;fixed(mesh,2,55);integer(mesh,3,0);blob(mesh,4,data);fixed(mesh,6,sent.id);integer(mesh,9,3);integer(mesh,10,1);
  Bytes encoded=wrapped(1,mesh),framed{0x94,0xc3,uint8_t(encoded.size()>>8),uint8_t(encoded.size())};framed.insert(framed.end(),encoded.begin(),encoded.end());
  check(link.sent.back()==framed);
  const size_t writes=link.sent.size();check(!client.sendText(55,0,"Too soon",0,201)&&link.sent.size()==writes);
  feed(client,queue(sent.id,0),210);check(client.message(0)->delivery==MeshtasticClient::Delivery::Queued);
  feed(client,routing(sent.id,55,0x12345678),220);check(client.message(0)->delivery==MeshtasticClient::Delivery::AckReported);
  feed(client,routing(sent.id,56,0x12345678,0,1),221);check(client.message(0)->delivery!=MeshtasticClient::Delivery::Verified);
  feed(client,routing(sent.id,55,0x99999999,0,1),222);check(client.message(0)->delivery!=MeshtasticClient::Delivery::Verified);
  feed(client,routing(sent.id,55,0x12345678,0,1),223);check(client.message(0)->delivery==MeshtasticClient::Delivery::Verified);
  feed(client,queue(sent.id,1),224);check(client.message(0)->delivery==MeshtasticClient::Delivery::Verified);
  check(client.sendText(MeshtasticClient::Broadcast,0,"Check in",0,10200));const uint32_t broadcast=client.message(0)->id;
  feed(client,routing(broadcast,55,0x12345678,0,1),10210);check(client.message(0)->delivery==MeshtasticClient::Delivery::AckReported);
  check(client.sendText(55,0,"Blocked",0,20200));const uint32_t rejected=client.message(0)->id;
  feed(client,queue(rejected,uint64_t(-1)),20201);check(client.message(0)->delivery==MeshtasticClient::Delivery::Failed);
  check(client.sendText(55,0,"Duty cycle",0,30200));feed(client,routing(client.message(0)->id,0x12345678,0x12345678,9),30210);
  check(client.message(0)->delivery==MeshtasticClient::Delivery::Failed&&client.message(0)->reason==9);
  check(!client.sendText(55,7,"Disabled",0,50200));check(!client.sendText(client.localId(),0,"Self",0,50200));
  check(!client.sendText(55,0,"Bad\ntext",0,50200));check(!client.sendText(55,0,std::string(234,'a').c_str(),0,50200));
  check(client.sendText(55,0,std::string(233,'a').c_str(),0,50200));
  // Mismatched wire fields and malformed trailing data are transactional.
  const auto nodes=client.nodeCount(),messages=client.messageCount();const uint32_t malformed=client.malformedFrames();
  Bytes bad=node(99);bad.push_back(0);feed(client,bad,50210);check(client.nodeCount()==nodes&&client.malformedFrames()>malformed);
  Bytes overflow(11,255);feed(client,wrapped(3,overflow),50211);check(client.localId()==0x12345678);
  for(uint8_t b:Bytes{0x94,0xc3,0xff,0xff,0x94,0xc3,0,0})client.ingest(b,50212);
  feed(client,node(100),50213);check(client.findNode(100));
  for(uint8_t b:Bytes{0x94,0xc3,0,10,0x08})client.ingest(b,50214);
  feed(client,node(101),53000);check(client.findNode(101));
  for(uint32_t i=0;i<80;++i)feed(client,node(200+i),54000+i);check(client.nodeCount()==MeshtasticClient::MaxNodes);
  for(uint32_t i=0;i<50;++i)feed(client,packet(55,client.localId(),2000+i,1,string("Message")),55000+i);
  check(client.messageCount()==MeshtasticClient::MaxMessages&&client.unreadCount()==MeshtasticClient::MaxMessages);
  const auto beforeOverflow=client.droppedFrames();
  for(uint32_t i=0;i<20;++i)feed(client,node(400+i),60000,false);
  client.poll(60001);client.poll(60002);client.poll(60003);check(client.droppedFrames()>beforeOverflow&&client.link()==MeshtasticClient::Link::Syncing);
  check(!client.sendText(55,0,"Must resync",0,70000));
  client.disconnect();check(client.link()==MeshtasticClient::Link::Off);
  link.fail=true;check(!client.connect(80000,44)&&client.link()==MeshtasticClient::Link::NoRadio);link.fail=false;
  client.disconnect();client.connect(90000,44);client.poll(100000);client.poll(110000);client.poll(120000);check(client.link()==MeshtasticClient::Link::NoRadio);
  // Journal: opt-in hook only; checksums, bounded tail, partial writes and no
  // restored offline outbox ever transmitting automatically.
  fs::FS card;MeshStore store(card);Persistence persistence{&store};MeshtasticClient saved;Link savedLink;saved.attach(write,&savedLink);
  ready(saved,1000);saved.setMessageHook(persist,&persistence);
  check(saved.sendText(55,0,"Pending before reboot",0,1100));
  feed(saved,packet(55,MeshtasticClient::Broadcast,3000,1,string("Stored incoming")),1101);
  check(persistence.good&&persistence.calls==2&&card.bytes("/mesh/messages.bin").size()==2*MeshStore::RecordBytes);
  MeshtasticClient restored;Link restoredLink;restored.attach(write,&restoredLink);check(store.load(restored));
  check(restored.messageCount()==2&&restored.message(1)->delivery==MeshtasticClient::Delivery::Unconfirmed&&restored.message(1)->restored);
  restored.poll(123000);check(restoredLink.sent.empty());
  ready(restored,124000);const size_t handshakeWrites=restoredLink.sent.size();restored.poll(124005);check(restoredLink.sent.size()==handshakeWrites);
  feed(restored,routing(restored.message(1)->id,55,restored.localId(),0,1),124010);check(restored.message(1)->delivery==MeshtasticClient::Delivery::Unconfirmed);
  const std::string clean=card.bytes("/mesh/messages.bin");auto corrupt=clean;corrupt[29]^=1;card.put("/mesh/messages.bin",corrupt);MeshtasticClient recovered;
  check(!store.load(recovered)&&recovered.messageCount()==1);
  card.put("/mesh/messages.bin",clean+"partial");MeshtasticClient partial;check(!store.load(partial)&&partial.messageCount()==2);
  check(!store.append(*saved.message(0))&&card.bytes("/mesh/messages.bin")==clean+"partial");
  card.put("/mesh/messages.bin",clean);MeshStore failing(card);card.failNextWrite=12;check(!failing.append(*saved.message(0)));
  check(card.bytes("/mesh/messages.bin").size()==clean.size()+12);const auto partialSize=card.bytes("/mesh/messages.bin").size();
  check(!failing.append(*saved.message(0))&&card.bytes("/mesh/messages.bin").size()==partialSize);
  card.put("/mesh/messages.bin",clean);card.failReadAfter=0;MeshtasticClient unread;MeshStore failedRead(card);check(!failedRead.load(unread)&&!unread.messageCount());
  // UTF-8/control sanitation and invalid field zero/varint overflow.
  char text[8];const uint8_t unicode[]={0xe2,0x98,0x83,'x','\n',0,0xff};
  MeshProto::cleanText(unicode,sizeof(unicode),text,sizeof(text));check(std::string(text)=="\xe2\x98\x83x  ?");
  const uint8_t zero[]={5,0,0,0,0};MeshProto::Reader reader(zero,sizeof(zero));MeshProto::Field field;check(!reader.next(field)&&!reader.good());
  check(GpsPins::radioPair(44,43,46,45));check(!GpsPins::radioPair(43,44,46,45));
  check(!GpsPins::radioPair(44,43,44,45));check(!GpsPins::radioPair(44,43,46,43));
  check(!GpsPins::radioPair(44,-1,46,45));check(GpsPins::separate(46,45,44,43));
  // Framing only in the background hook: no SD callback/state mutation until
  // the main-thread poll. Node reports keep source timestamps, not receipt time.
  MeshtasticClient background;Link backgroundLink;background.attach(write,&backgroundLink);ready(background,100);
  fs::FS backgroundCard;MeshStore backgroundStore(backgroundCard);Persistence backgroundPersist{&backgroundStore};background.setMessageHook(persist,&backgroundPersist);
  feed(background,packet(55,MeshtasticClient::Broadcast,9000,1,string("Deferred")),200,false);
  check(background.messageCount()==0&&backgroundPersist.calls==0);background.poll(201);check(background.messageCount()==1&&backgroundPersist.calls==1);
  feed(background,node(55,378000000,-1222700000,1700000000),210);
  feed(background,node(55,390000000,-1200000000,1600000000),220);
  check(background.findNode(55)->point.latE6==37800000&&background.findNode(55)->positionTime==1700000000);
  // A periodic reconnect must obtain NEW my-info/channels; an old identity or
  // stale config nonce cannot send on whatever happens to be wired next.
  background.poll(90100);check(background.link()==MeshtasticClient::Link::Syncing&&!background.localId()&&!background.channel(0).known);
  feed(background,complete(8),90101);check(background.link()==MeshtasticClient::Link::Syncing);
  feed(background,complete(9),90102);check(background.link()==MeshtasticClient::Link::Syncing);
  feed(background,myInfo(0x87654321),90103);check(background.link()==MeshtasticClient::Link::Ready&&background.localId()==0x87654321);
  check(!background.sendText(55,0,"Unknown channel",0,90104));feed(background,channel(),90105);check(background.sendText(55,0,"New radio session",0,90106));
  backgroundLink.fail=true;background.poll(120101);check(background.link()==MeshtasticClient::Link::NoRadio);
  check(background.message(0)->delivery==MeshtasticClient::Delivery::Unconfirmed);
  // Reflected outgoing packets and arbitrary response app payloads are NOT
  // duplicate incoming mail or an acknowledgment of delivery.
  MeshtasticClient reflection;Link reflectionLink;reflection.attach(write,&reflectionLink);ready(reflection,100);
  check(reflection.sendText(55,0,"Echo",0,200));const uint32_t reflectionId=reflection.message(0)->id;
  feed(reflection,packet(reflection.localId(),55,reflectionId,1,string("Echo")),210);check(reflection.messageCount()==1);
  feed(reflection,packet(55,reflection.localId(),33,4,string("x"),reflectionId),211);
  check(reflection.message(0)->delivery==MeshtasticClient::Delivery::Submitted);
  reflection.poll(120201);check(reflection.message(0)->delivery==MeshtasticClient::Delivery::Unconfirmed);
  // Streaming corruption/future unknown fields cannot issue mesh transmissions.
  MeshtasticClient fuzz;Link fuzzLink;fuzz.attach(write,&fuzzLink);ready(fuzz,100);const size_t noAutomaticTx=fuzzLink.sent.size();
  const Bytes original=node(55);uint32_t random=0x31415926;
  for(unsigned i=0;i<1500;++i){Bytes mutated=original;random=random*1664525+1013904223;
    mutated[random%mutated.size()]^=uint8_t(1u<<((random>>8)&7));feed(fuzz,mutated,1000+i);
    check(fuzz.nodeCount()<=MeshtasticClient::MaxNodes&&fuzz.messageCount()<=MeshtasticClient::MaxMessages);
  }
  check(fuzzLink.sent.size()==noAutomaticTx);
  std::cout<<"Meshtastic framing / explicit send / receipt / SD: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
