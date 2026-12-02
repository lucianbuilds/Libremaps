#include "GpsNavigation.h"
#include "GpsStream.h"
#include "GpsBaudScanner.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
static unsigned checks=0;
#define require(value) do {++checks;assert(value);} while(0)
using Bytes=std::vector<uint8_t>;
void put(Bytes &p,size_t offset,uint32_t value,unsigned count=4){for(unsigned i=0;i<count;++i)p[offset+i]=(uint8_t)(value>>(8*i));}
Bytes pvt(uint32_t tow=1000,int32_t lat=378017000,int32_t lon=-1222728000){
  Bytes p(92);put(p,0,tow);put(p,4,2026,2);p[6]=10;p[7]=4;p[8]=12;p[9]=34;p[10]=56;p[11]=7;
  p[20]=3;p[21]=1;p[23]=12;put(p,24,(uint32_t)lon);put(p,28,(uint32_t)lat);
  put(p,36,125500);put(p,60,2000);put(p,64,9050000);put(p,76,125,2);return p;
}
Bytes packet(const Bytes &payload,uint8_t cls=1,uint8_t id=7){
  Bytes frame={0xB5,0x62,cls,id,(uint8_t)payload.size(),(uint8_t)(payload.size()>>8)};
  frame.insert(frame.end(),payload.begin(),payload.end());uint8_t a=0,b=0;
  for(size_t i=2;i<frame.size();++i){a+=frame[i];b+=a;}frame.push_back(a);frame.push_back(b);return frame;
}
unsigned feed(UbxReceiver &r,const Bytes &frame){unsigned n=0;for(uint8_t c:frame)n+=r.encode(c);return n;}
void nmea(TinyGPSPlus &gps,const std::string &body){
  uint8_t checksum=0;for(char c:body)checksum^=c;char tail[8];snprintf(tail,sizeof(tail),"*%02X\r\n",checksum);
  for(char c:"$"+body+tail)gps.encode(c);
}
int main(){
  hostMillis=1000;UbxReceiver r;UbxReceiver::Sample s;
  require(!r.active()&&!r.take(s));const auto valid=packet(pvt());
  for(size_t i=0;i+1<valid.size();++i)require(!r.encode(valid[i])&&!r.take(s));
  require(r.encode(valid.back())&&r.take(s)&&r.active()&&!r.take(s));
  require(s.positionValid&&s.point.latE6==37801700&&s.point.lonE6==-122272800);
  require(fabs(s.speedKmph-7.2f)<0.001f&&fabs(s.course-90.5f)<0.001f&&fabs(s.altitude-125.5f)<0.001f);
  require(s.satellites==12&&s.pdop==1.25f&&s.utcValid&&s.year==2026&&s.second==56);
  advanceMillis(4000);require(feed(r,valid)==1&&!r.take(s));
  advanceMillis(1000);require(!r.active()); // Duplicate iTOW did not refresh age.
  Bytes corrupt=packet(pvt(2000));corrupt.back()^=1;
  require(feed(r,corrupt)==0&&!r.take(s));require(feed(r,packet(pvt(2000)))==1&&r.take(s));
  require(feed(r,packet(Bytes(92),2,7))==1&&!r.take(s)); // Wrong class.
  require(feed(r,packet(Bytes(91)))==1&&!r.take(s)); // Wrong NAV-PVT length.
  require(feed(r,packet(Bytes{},5,1))==1&&!r.take(s)); // Empty unrelated ACK.
  r.reset();for(size_t i=0;i<30;++i)r.encode(valid[i]);advanceMillis(251);
  require(feed(r,valid)==1&&r.take(s)); // Partial packet timed out and recovered.
  r.reset();for(uint8_t c:Bytes{0xB5,0x62,1,7,255,255})r.encode(c);
  require(feed(r,valid)==1&&r.take(s)); // Excessive declared length cannot allocate/hang.
  r.reset();r.encode(0xB5);require(feed(r,valid)==1&&r.take(s)); // Repeated sync byte.
  uint32_t epoch=3000;
  for(uint8_t fix:Bytes{0,1,5,6,255}){
    auto p=pvt(epoch++);p[20]=fix;feed(r,packet(p));require(r.take(s)&&!s.positionValid);
  }
  auto p=pvt(epoch++);p[21]=0;feed(r,packet(p));require(r.take(s)&&!s.positionValid);
  p=pvt(epoch++);p[78]=1;feed(r,packet(p));require(r.take(s)&&!s.positionValid);
  p=pvt(epoch++,900000001);feed(r,packet(p));require(r.take(s)&&!s.positionValid);
  p=pvt(epoch++,0,-1800000001);feed(r,packet(p));require(r.take(s)&&!s.positionValid);
  p=pvt(epoch++,900000000,1800000000);feed(r,packet(p));require(r.take(s)&&s.positionValid&&s.point.latE6==90000000&&s.point.lonE6==180000000);
  p=pvt(epoch++,-15,-15);feed(r,packet(p));require(r.take(s)&&s.point.latE6==-2&&s.point.lonE6==-2);
  p=pvt(epoch++);p[20]=2;feed(r,packet(p));require(r.take(s)&&s.positionValid&&isnan(s.altitude));
  p=pvt(epoch++);put(p,60,(uint32_t)-1);put(p,64,(uint32_t)-100);put(p,36,12000001);
  feed(r,packet(p));require(r.take(s)&&isnan(s.speedKmph)&&isnan(s.course)&&isnan(s.altitude));
  p=pvt(epoch++);p[11]=3;feed(r,packet(p));require(r.take(s)&&!s.utcValid); // Unresolved UTC.
  p=pvt(epoch++);p[6]=2;p[7]=31;feed(r,packet(p));require(r.take(s)&&!s.utcValid);
  p=pvt(epoch++);put(p,4,2024,2);p[6]=2;p[7]=29;feed(r,packet(p));require(r.take(s)&&s.utcValid);
  p=pvt(epoch++);p[10]=60;feed(r,packet(p));require(r.take(s)&&!s.utcValid);
  p=pvt(epoch++);p[6]=0;feed(r,packet(p));require(r.take(s)&&!s.utcValid);
  p=pvt(604800000);feed(r,packet(p));require(!r.take(s));

  // Binary samples enter the same plausibility filter without synthetic NMEA.
  hostMillis=1000;r.reset();TinyGPSPlus raw;GpsNavigation nav(raw,&r);
  feed(r,packet(pvt()));require(!nav.live()); // Reception alone must not mutate navigation.
  require(nav.poll().received&&nav.live()&&nav.binarySource());
  require(nav.position().latE6==37801700&&nav.satellites()==12&&isnan(nav.hdop())&&nav.pdop()==1.25f);
  require(nav.utcTimeValue()==12345600&&nav.utcDateValue()==41026&&fabs(nav.altitudeMeters()-125.5f)<0.001f);
  require(!nav.poll().received);
  advanceMillis(1000);feed(r,packet(pvt(2000,390000000)));
  require(nav.position().latE6==37801700&&nav.poll().rejectionChanged&&nav.rejected()&&!nav.live());
  require(isnan(nav.pdop())&&nav.utcTimeValue()==0);
  advanceMillis(1000);feed(r,packet(pvt(3000)));
  require(nav.poll().rejectionChanged&&nav.live());
  advanceMillis(1000);p=pvt(4000);p[20]=0;feed(r,packet(p));
  require(nav.poll().rejectionChanged&&!nav.live()); // No-fix packet immediately invalidates guidance.
  advanceMillis(1000);feed(r,packet(pvt(5000)));require(nav.poll().rejectionChanged&&nav.live());
  advanceMillis(1000);nmea(raw,"GPRMC,123500.000,A,3900.000,N,12200.000,W,0.0,0.0,041026,,,A");
  require(!nav.poll().received&&nav.position().latE6==37801700&&!raw.location.isUpdated());
  advanceMillis(5000);
  nmea(raw,"GPRMC,123506.000,A,3748.102,N,12216.368,W,0.0,0.0,041026,,,A");
  require(nav.poll().received&&nav.live()&&!nav.binarySource()&&isnan(nav.pdop()));
  require(nav.position().latE6==37801700&&nav.position().lonE6==-122272800);
  advanceMillis(1000);feed(r,packet(pvt(10000,390000000)));
  advanceMillis(CONFIG_GPS_STALE_MS);
  require(!nav.poll().received&&nav.position().latE6==37801700&&!nav.live());
  // Clock wraparound must not make a new packet stale.
  hostMillis=UINT32_MAX-100;r.reset();feed(r,valid);require(r.active()&&r.take(s));
  advanceMillis(200);require(r.active());advanceMillis(4800);require(!r.active());
  hostMillis=1000;r.reset();TinyGPSPlus streamRaw;GpsStream stream(streamRaw,r);
  unsigned binaryMessages=0;
  for(uint8_t c:valid)binaryMessages+=stream.encode(c)==GpsStream::Protocol::Ubx;
  require(binaryMessages==1&&r.take(s)&&!streamRaw.location.isValid());
  // A checksummed NMEA sentence embedded in an unrelated binary payload
  // cannot spoof a live location via the text parser.
  const std::string body="GPRMC,123500.000,A,3900.000,N,12200.000,W,0.0,0.0,041026,,,A";
  uint8_t sum=0;for(char c:body)sum^=c;char tail[8];snprintf(tail,sizeof(tail),"*%02X\r\n",sum);
  const std::string text="$"+body+tail;Bytes embedded(text.begin(),text.end());
  for(uint8_t c:packet(embedded,2,1))stream.encode(c);
  require(!streamRaw.location.isValid());
  advanceMillis(5000);unsigned textMessages=0;
  for(char c:text)textMessages+=stream.encode((uint8_t)c)==GpsStream::Protocol::Nmea;
  require(textMessages==1&&streamRaw.location.isValid());
  // Late-powered binary receiver at a different rate: discovery keeps cycling
  // beyond the old one-shot startup scan and locks on the actual receive path.
  hostMillis=0;r.reset();TinyGPSPlus lateRaw;GpsStream lateStream(lateRaw,r);
  GpsNavigation lateNavigation(lateRaw,&r);GpsBaudScanner scanner;
  scanner.start(hostMillis,9600,true,1200);bool detected=false;
  for(unsigned window=0;window<80&&!detected;++window){
    if(hostMillis>=60000&&scanner.baud()==115200){
      for(uint8_t c:valid)if(lateStream.encode(c)!=GpsStream::Protocol::Unknown)detected=true;
    }
    if(scanner.poll(hostMillis,detected))r.reset();
    if(!detected)advanceMillis(1200);
  }
  require(detected&&hostMillis>=60000&&scanner.locked()&&scanner.baud()==115200);
  require(lateNavigation.poll().received&&lateNavigation.live()&&lateNavigation.binarySource());
  advanceMillis(CONFIG_TRACK_MAX_FIX_GAP_MS);feed(r,packet(pvt(2000)));
  require(lateNavigation.poll().trackGap&&lateNavigation.live());
  advanceMillis(1000);feed(r,packet(pvt(3000)));
  require(!lateNavigation.poll().trackGap);
  require(scanner.poll(hostMillis+60000,false)==0);
  printf("UBX receiver / trusted navigation: %u checks passed\n",checks);
}
