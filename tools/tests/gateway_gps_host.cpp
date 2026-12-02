#include "MeshtasticClient.h"
#include "GpsNavigation.h"
// Test-only use of the actual separately-built sender. Never included by the
// touchscreen firmware: the projects share a protocol, not a sketch/build.
#include "../../xiao_gateway/overlay/src/OfflineMapsGpsWire.h"
#include <vector>
#include <iostream>
#include <cstring>
#include <string>
namespace {
using Bytes=std::vector<uint8_t>;
void varint(Bytes &b,uint64_t n){do{uint8_t v=n&127;n>>=7;b.push_back(v|(n?128:0));}while(n);}
void integer(Bytes &b,unsigned f,uint32_t n){varint(b,f<<3);varint(b,n);}
void fixed(Bytes &b,unsigned f,uint32_t n){varint(b,(f<<3)|5);for(int i=0;i<4;++i)b.push_back(n>>(i*8));}
void blob(Bytes &b,unsigned f,const Bytes &v){varint(b,(f<<3)|2);varint(b,v.size());b.insert(b.end(),v.begin(),v.end());}
Bytes wrap(unsigned f,const Bytes &b){Bytes v;blob(v,f,b);return v;}
constexpr uint32_t Own=0x12345678,Epoch=1700000000;
Bytes packet(const Bytes &payload,uint32_t from=Own,uint32_t to=Own,int extra=0){
  Bytes data;integer(data,1,256);blob(data,2,payload);
  Bytes b;fixed(b,1,from);fixed(b,2,to);blob(b,4,data);
  if(extra==1)fixed(b,6,123);if(extra==2)fixed(b,7,Epoch);
  if(extra==3)fixed(b,8,0x3f800000);if(extra==4)integer(b,12,80);
  if(extra==5)integer(b,14,1);if(extra==6)fixed(b,1,Own); // ambiguous duplicate
  if(extra==7)blob(b,8,Bytes{0}); // wrong wire type, even with numeric default zero
  return wrap(2,b);
}
Bytes sample(uint32_t seq,uint32_t capture,uint32_t epoch,uint32_t boot=42,uint32_t age=100,bool fix=true){
  OfflineMapsGpsWire::Sample s;s.capturedAt=capture;s.epoch=epoch;s.flags=fix?255:2;
  s.latitudeE7=378000001;s.longitudeE7=-1222700001;s.altitudeCm=-1234;s.speedMilliKmph=1234;
  s.courseE5=12345000;s.hdopE2=80;s.pdopE2=115;s.satellites=12;s.quality=1;s.fixType=3;
  Bytes out(64);OfflineMapsGpsWire::encode(s,capture+age,seq,boot,out.data(),out.size());return out;
}
void repair(Bytes &b){OfflineMapsGpsWire::u32(b.data()+60,OfflineMapsGpsWire::crc32(b.data(),60));}
struct Writes {unsigned count=0;bool fail=false;};
bool write(const uint8_t *,size_t,void *ctx){auto &w=*(Writes*)ctx;++w.count;return !w.fail;}
void feed(MeshtasticClient &c,const Bytes &b,uint32_t at,bool poll=true){
  for(uint8_t n:Bytes{0x94,0xc3,uint8_t(b.size()>>8),uint8_t(b.size())})c.ingest(n,at);
  for(uint8_t n:b)c.ingest(n,at);if(poll)c.poll(at);
}
void ready(MeshtasticClient &c,uint32_t at){
  c.connect(at,7);Bytes own;integer(own,1,Own);feed(c,wrap(3,own),at+1);
  Bytes done;integer(done,7,8);feed(c,done,at+2);
}
void nmea(TinyGPSPlus &raw,const std::string &body){unsigned sum=0;for(char v:body)sum^=(uint8_t)v;
  char tail[8];snprintf(tail,sizeof(tail),"*%02X\r\n",sum);for(char v:"$"+body+tail)raw.encode(v);}
void directFix(TinyGPSPlus &raw){
  nmea(raw,"GPRMC,120000.000,A,4000.000,N,12300.000,W,0.0,0.0,041026,,,A");
  nmea(raw,"GPGGA,120000.000,4000.000,N,12300.000,W,1,08,0.8,100.0,M,0.0,M,,");
}
}
int main(){unsigned checks=0,failures=0;auto check=[&](bool ok){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<checks<<"\n";}};
  GatewayGps g;GatewayGps::Sample s;
  auto accept=[&](const Bytes &b,uint32_t at,uint32_t now=0){return g.ingest(b.data(),b.size(),at,now?now:at);};
  check(!g.live(10000));check(accept(sample(1,1000,Epoch),10000)&&!g.live(10000));
  check(accept(sample(2,2000,Epoch+1),11000)&&g.live(11000)&&g.take(s)&&s.valid&&s.gap&&s.reset);
  check(s.point.latE6==37800000&&s.point.lonE6==-122270000&&s.receivedAt==10900&&s.epoch==Epoch+1);
  check(fabs(s.speed-1.234f)<.0001f&&fabs(s.course-123.45f)<.001f&&fabs(s.altitude+12.34f)<.001f);
  check(s.satellites==12&&fabs(s.hdop-.8f)<.0001f&&fabs(s.pdop-1.15f)<.0001f&&!g.take(s));
  check(!accept(sample(2,2000,Epoch+1),11100)&&g.live(11100));
  check(accept(sample(3,2000,Epoch+1,42,1100),12000)&&!g.take(s));
  check(accept(sample(4,2000,Epoch+1,42,2100),13000)&&!g.take(s));
  check(!g.live(13401)); // new emission sequences never rejuvenate an old epoch
  check(accept(sample(5,5000,Epoch+4),14000)&&g.take(s)&&s.valid&&s.gap);
  check(accept(sample(6,6000,Epoch+5,42,100,false),15000)&&!g.live(15000)&&g.take(s)&&!s.valid);
  check(accept(sample(7,7000,Epoch+6),16000)&&!g.live(16000));
  check(accept(sample(8,8000,Epoch+7),17000)&&g.live(17000));
  check(accept(sample(1,100,Epoch+8,43),18000)&&!g.live(18000));
  check(accept(sample(2,1100,Epoch+9,43),19000)&&g.live(19000)&&g.take(s)&&s.reset);
  check(!accept(sample(9,10000,Epoch+9,42),19100)&&g.bootId()==43&&g.live(19100));
  // Strict bounds/header/CRC, no writes through a short input.
  const Bytes valid=sample(1,1000,Epoch);
  for(size_t n=0;n<64;++n){GatewayGps a;check(!a.ingest(valid.data(),n,10000,10000));}
  for(size_t n=0;n<64;++n){Bytes b=valid;b[n]^=1;GatewayGps a;check(!a.ingest(b.data(),b.size(),10000,10000));}
  for(unsigned offset:{20,24,28,32,36,40,42,44,46,47,56}){
    Bytes b=valid;
    if(offset==20)OfflineMapsGpsWire::u32(b.data()+offset,900000001);
    else if(offset==24)OfflineMapsGpsWire::u32(b.data()+offset,1800000001);
    else if(offset==28)OfflineMapsGpsWire::u32(b.data()+offset,1200001);
    else if(offset==32)OfflineMapsGpsWire::u32(b.data()+offset,1000001);
    else if(offset==36)OfflineMapsGpsWire::u32(b.data()+offset,36000000);
    else if(offset==40||offset==42)OfflineMapsGpsWire::u16(b.data()+offset,0);
    else if(offset==44)OfflineMapsGpsWire::u16(b.data()+offset,256);
    else b[offset]=offset==46?0:255;
    repair(b);GatewayGps a;check(!a.ingest(b.data(),b.size(),10000,10000));
  }
  g.reset();check(accept(sample(1,1000,Epoch),10000,13000)&&!g.live(13000));
  check(accept(sample(2,2000,Epoch+1),11000,13000)&&!g.live(13000)); // one good candidate, not two
  check(accept(sample(3,5000,Epoch+4),14000)&&g.live(14000));
  // Buffered bursts / inconsistent sender clocks cannot become live.
  g.reset();for(int i=0;i<12;++i){check(accept(sample(i+1,1000+i*1000,Epoch+i),20000));check(!g.live(20000));}
  check(accept(sample(13,13000,Epoch+12),21000)&&g.live(21000));
  check(accept(sample(14,14000,Epoch+13),21100)&&!g.live(21100));
  // Sender/arrival jitter cannot make the navigation capture clock run back.
  g.reset();accept(sample(1,1000,Epoch),10000);accept(sample(2,2000,Epoch+1),11000);
  check(accept(sample(3,2100,Epoch+2,42,1500),12000)&&!g.live(12000));
  g.reset();accept(sample(1,1000,Epoch),10000);
  check(accept(sample(2,2000,Epoch+1),11000,10999)&&g.live(11000)); // callback arrived after poll(now)
  // Repeated capture time with a changed UTC is not a new location.
  g.reset();accept(sample(1,1000,Epoch),10000);
  check(accept(sample(2,1000,Epoch+1,42,1100),11000)&&!g.live(11000));
  // Age boundary and both MCU uptime rollover; neither uptime is UTC.
  g.reset();accept(sample(1,1000,Epoch,42,2500),10000);
  check(accept(sample(2,2000,Epoch+1,42,2500),11000)&&g.live(11000)&&!g.live(11001));
  g.reset();accept(sample(0xffffffffUL,0xfffffc17UL,Epoch,42),0xfffffc17UL);
  check(accept(sample(1,0xffffffffUL,Epoch+1,42),0xffffffffUL)&&g.live(0xffffffffUL));
  check(accept(sample(2,999,Epoch+2,42),999)&&g.live(999));
  // Full framed Meshtastic client: only after synchronized MyInfo + nonce.
  MeshtasticClient c;Writes writes;c.attach(write,&writes);c.connect(1,7);
  feed(c,packet(sample(1,1000,Epoch)),10000);check(!c.gatewayGps().live(10000));
  ready(c,100);const unsigned sent=writes.count;
  for(int extra=1;extra<=7;++extra)feed(c,packet(sample(1,1000,Epoch),Own,Own,extra),10000);
  feed(c,packet(sample(1,1000,Epoch),55,Own),10000);feed(c,packet(sample(1,1000,Epoch),Own,55),10000);
  check(c.gatewayGps().reports()==0&&c.messageCount()==0&&c.nodeCount()==0&&writes.count==sent);
  feed(c,packet(sample(1,1000,Epoch)),10000);
  feed(c,packet(sample(2,2000,Epoch+1)),11000,false);
  check(!c.gatewayGps().live(11000));c.poll(11001);check(c.gatewayGps().live(11001));
  check(c.messageCount()==0&&c.nodeCount()==0&&writes.count==sent); // no Send, inbox or node report
  TinyGPSPlus raw;GpsNavigation nav(raw);nav.useGateway(&c.gatewayGps());hostMillis=11001;
  check(nav.poll().received&&nav.live()&&nav.utcEpoch()==Epoch+1);
  GpsNavigation::Utc utc;check(nav.utc(utc)&&utc.year==2023&&utc.month==11&&utc.day==14&&utc.hour==22&&utc.minute==13&&utc.second==21);
  check(nav.utcTimeValue()==22132100&&nav.utcDateValue()==141123&&nav.satellites()==12);
  check(fabs(nav.hdop()-.8f)<.001f&&fabs(nav.pdop()-1.15f)<.001f&&!nav.binarySource());
  hostMillis=14001;check(!nav.poll().received&&!nav.live()&&nav.utcEpoch()==0&&isnan(nav.altitudeMeters()));
  feed(c,packet(sample(3,5000,Epoch+4)),14000,false);c.poll(18000);check(!c.gatewayGps().live(18000));
  c.disconnect();check(!c.gatewayGps().live(18000));
  // Reboot and identity changes invalidate a live gateway, not the map center.
  ready(c,100);feed(c,packet(sample(1,1000,Epoch)),10000);feed(c,packet(sample(2,2000,Epoch+1)),11000);
  check(c.gatewayGps().live(11000));Bytes reboot;integer(reboot,8,1);feed(c,reboot,11001);check(!c.gatewayGps().live(11001));
  ready(c,100);feed(c,packet(sample(1,1000,Epoch)),10000);feed(c,packet(sample(2,2000,Epoch+1)),11000);
  Bytes other;integer(other,1,55);feed(c,wrap(3,other),11001);
  check(!c.gatewayGps().live(11001)&&c.link()==MeshtasticClient::Link::Syncing&&!c.localId());
  // Shared navigation drift/jump filtering is applied after bridge validation.
  GatewayGps routeGps;TinyGPSPlus direct;GpsNavigation routeNav(direct);routeNav.useGateway(&routeGps);
  auto routeFeed=[&](Bytes b,uint32_t at){hostMillis=at;routeGps.ingest(b.data(),b.size(),at,at);return routeNav.poll();};
  routeFeed(sample(1,1000,Epoch),10000);routeFeed(sample(2,2000,Epoch+1),11000);
  check(routeNav.live());const GeoPoint trusted=routeNav.position();
  Bytes spike=sample(3,3000,Epoch+2);OfflineMapsGpsWire::u32(spike.data()+20,390000000);repair(spike);
  check(routeFeed(spike,12000).received&&routeNav.rejected()&&!routeNav.live()&&routeNav.position().latE6==trusted.latE6);
  check(!routeNav.poll().received); // polling again cannot confirm a rejected jump
  routeFeed(sample(4,4000,Epoch+3),13000);check(routeNav.live()&&routeNav.driftHeld());
  directFix(direct);check(!routeNav.poll().received&&routeNav.position().latE6==trusted.latE6);
  routeNav.useGateway(nullptr);check(!routeNav.live()&&!routeNav.gatewaySource()&&!routeNav.poll().received);
  directFix(direct);check(routeNav.poll().received&&routeNav.live()&&routeNav.position().latE6==40000000);
  check(routeNav.utcEpoch()==1791115200UL); // independently checked 2026-10-04 12:00 UTC
  // A normal stock-node position report is cached as a report, never live GPS.
  MeshtasticClient stock;Writes stockWrites;stock.attach(write,&stockWrites);ready(stock,100);
  Bytes pos;fixed(pos,1,378000000);fixed(pos,2,uint32_t(-1222700000));fixed(pos,4,Epoch);
  Bytes node;integer(node,1,Own);blob(node,3,pos);feed(stock,wrap(4,node),10000);
  Bytes data;integer(data,1,3);blob(data,2,pos);Bytes mesh;fixed(mesh,1,Own);fixed(mesh,2,Own);blob(mesh,4,data);
  feed(stock,wrap(2,mesh),11000);
  check(stock.findNode(Own)&&stock.findNode(Own)->hasPosition&&!stock.gatewayGps().reports()&&!stock.gatewayGps().live(11000));
  // Short periodic API refresh preserves only the already-aged trusted sample;
  // it cannot accept new GPS until fresh identity/nonce synchronization returns.
  MeshtasticClient refresh;Writes refreshWrites;refresh.attach(write,&refreshWrites);ready(refresh,100);
  feed(refresh,packet(sample(1,1000,Epoch)),89000);feed(refresh,packet(sample(2,2000,Epoch+1)),90000);
  refresh.gatewayGps().take(s);refresh.poll(90100);check(refresh.link()==MeshtasticClient::Link::Syncing&&refresh.gatewayGps().live(90100));
  Bytes own;integer(own,1,Own);feed(refresh,wrap(3,own),90101);Bytes done;integer(done,7,9);feed(refresh,done,90102);
  feed(refresh,packet(sample(3,2000,Epoch+1,42,202)),90102);
  check(refresh.gatewayGps().live(90102)&&!refresh.gatewayGps().take(s));
  feed(refresh,packet(sample(4,3000,Epoch+2,42,202)),91102);
  check(refresh.link()==MeshtasticClient::Link::Ready&&refresh.gatewayGps().take(s)&&s.valid&&!s.gap&&!s.reset);
  MeshtasticClient failed;Writes failedWrites;failed.attach(write,&failedWrites);ready(failed,100);
  feed(failed,packet(sample(1,1000,Epoch)),89000);feed(failed,packet(sample(2,2000,Epoch+1)),90000);
  failedWrites.fail=true;failed.poll(90100);check(failed.link()==MeshtasticClient::Link::NoRadio&&!failed.gatewayGps().live(90100));
  std::cout<<"Gateway GPS sender/client/navigation: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
