#include "GpsConfigurator.h"
#include "GpsPins.h"
#include "UbxReceiver.h"
#include <vector>
#include <string>
#include <iostream>
#include <cstring>
int checks=0,failures=0;
void check(bool pass){++checks;if(!pass){++failures;std::cerr<<"FAIL "<<checks<<"\n";}}
struct Link {std::vector<std::vector<uint8_t>> frames;std::vector<uint32_t> bauds;bool writable=true;};
bool send(const uint8_t *p,size_t n,void *raw){auto &link=*(Link*)raw;link.frames.emplace_back(p,p+n);
  uint8_t a=0,b=0;for(size_t i=2;i+2<n;++i){a+=p[i];b+=a;}check(p[0]==0xB5&&p[1]==0x62&&p[n-2]==a&&p[n-1]==b);return link.writable;}
void baud(uint32_t value,void *raw){((Link*)raw)->bauds.push_back(value);}
void reply(GpsConfigurator &cfg,uint8_t cls,uint8_t id,std::vector<uint8_t> data,uint32_t at){cfg.packet(cls,id,data.data(),uint16_t(data.size()));cfg.tick(at);}
std::vector<uint8_t> identity(){std::vector<uint8_t> p(40);memcpy(p.data(),"u-blox M8 test",13);memcpy(p.data()+30,"00080000",8);return p;}
std::vector<uint8_t> gnss(){return {0,32,32,2,0,8,16,0,1,0,1,0,6,8,16,0,0,0,1,0};}
bool result(GpsConfigurator &cfg,bool expected,bool recover=false){bool ok=false,recovery=false;const bool ready=cfg.takeResult(ok,recovery);check(ready&&ok==expected&&recovery==recover);return ready;}
int main(){
  Link link;GpsConfigurator cfg;cfg.attach(send,baud,&link);
  check(!cfg.start(GpsConfigurator::Operation::Probe,0,0,false,9600)&&link.frames.empty());
  check(!cfg.start(GpsConfigurator::Operation::Rate,1,0,true,9600));
  check(cfg.start(GpsConfigurator::Operation::Probe,0,100,true,9600));
  auto id=identity();const auto count=link.frames.size();cfg.packet(0x0A,4,id.data(),id.size());
  check(link.frames.size()==count&&cfg.busy()&&!cfg.identified());cfg.tick(110);check(cfg.identified());result(cfg,true);
  check(!cfg.start(GpsConfigurator::Operation::Rate,5,200,true,9600));
  check(cfg.start(GpsConfigurator::Operation::Rate,5,200,true,38400));
  reply(cfg,6,8,{0xE8,3,1,0,1,0},210);auto desired=std::vector<uint8_t>(link.frames.back().begin()+6,link.frames.back().end()-2);
  check(desired==std::vector<uint8_t>({200,0,1,0,1,0}));
  cfg.packet(5,1,(const uint8_t*)"\x06\x08",2);check(cfg.busy());cfg.tick(220);
  reply(cfg,6,8,desired,230);result(cfg,true);
  check(cfg.start(GpsConfigurator::Operation::Rate,1,300,true,9600));reply(cfg,6,8,desired,310);
  reply(cfg,5,0,{6,8},320);result(cfg,false);
  check(cfg.start(GpsConfigurator::Operation::Rate,1,400,true,9600));reply(cfg,6,8,desired,410);
  reply(cfg,5,1,{6,8},420);reply(cfg,6,8,desired,430);result(cfg,false); // readback mismatch
  check(cfg.start(GpsConfigurator::Operation::Constellations,1,500,true,38400));reply(cfg,6,0x3E,gnss(),510);
  desired.assign(link.frames.back().begin()+6,link.frames.back().end()-2);check(desired[16]==1&&desired[18]==1);
  reply(cfg,5,1,{6,0x3E},520);reply(cfg,6,0x3E,desired,530);result(cfg,true);
  check(cfg.start(GpsConfigurator::Operation::Constellations,2,600,true,38400));reply(cfg,6,0x3E,gnss(),610);result(cfg,false);
  check(cfg.start(GpsConfigurator::Operation::Power,1,700,true,38400));auto glonass=gnss();glonass[16]=1;
  reply(cfg,6,0x3E,glonass,710);result(cfg,false);
  check(cfg.start(GpsConfigurator::Operation::Power,1,800,true,38400));reply(cfg,6,0x3E,gnss(),810);
  reply(cfg,6,0x11,{0,0},820);reply(cfg,5,1,{6,0x11},830);reply(cfg,6,0x11,{0,1},840);result(cfg,true);
  check(cfg.start(GpsConfigurator::Operation::Power,0,900,true,38400));reply(cfg,6,0x11,{0,1},910);
  reply(cfg,5,1,{6,0x11},920);reply(cfg,6,0x11,{0,4},930);result(cfg,true);
  std::vector<uint8_t> port(20);port[0]=1;port[4]=0xD0;port[5]=8;port[8]=0x80;port[9]=0x25;port[12]=3;port[14]=3;
  check(cfg.start(GpsConfigurator::Operation::Baud,38400,1000,true,9600));reply(cfg,6,0,port,1010);
  cfg.tick(1129);check(link.bauds.empty());cfg.tick(1130);check(link.bauds.size()==1&&link.bauds[0]==38400);
  port[8]=0;port[9]=0x96;reply(cfg,6,0,port,1140);result(cfg,true);
  check(cfg.start(GpsConfigurator::Operation::Baud,115200,2000,true,38400));reply(cfg,6,0,port,2010);cfg.tick(2130);cfg.tick(4630);result(cfg,false,true);
  cfg.reset();check(cfg.start(GpsConfigurator::Operation::Probe,0,UINT32_MAX-100,true,9600));
  cfg.tick(2399);result(cfg,false); // timeout across clock wrap
  cfg.reset();link.writable=false;check(!cfg.start(GpsConfigurator::Operation::Probe,0,0,true,9600));result(cfg,false);
  check(GpsPins::pair(46,45)&&GpsPins::pair(44,-1));check(!GpsPins::pair(45,45)&&GpsPins::pair(44,46));
  check(!GpsPins::pair(10,45)&&!GpsPins::pair(19,45)&&!GpsPins::pair(35,45));
  UbxReceiver receiver;unsigned observed=0;
  receiver.setPacketHook([](uint8_t cls,uint8_t id,const uint8_t*,uint16_t n,void *raw){if(cls==0x0A&&id==4&&n==40)++*(unsigned*)raw;},&observed);
  std::vector<uint8_t> packet{0xB5,0x62,0x0A,4,40,0};packet.insert(packet.end(),id.begin(),id.end());
  uint8_t ca=0,cb=0;for(size_t i=2;i<packet.size();++i){ca+=packet[i];cb+=ca;}packet.push_back(ca);packet.push_back(cb);
  for(uint8_t byte:packet)receiver.encode(byte);check(observed==1);
  packet.back()^=0xFF;for(uint8_t byte:packet)receiver.encode(byte);check(observed==1);
  std::cout<<"GPS command verification: "<<checks<<" checks, "<<failures<<" failures\n";
  return failures?1:0;
}
