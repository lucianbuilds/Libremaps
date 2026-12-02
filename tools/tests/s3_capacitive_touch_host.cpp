#include "S3CapacitiveTouch.h"
#include <cassert>
#include <cstdio>
static unsigned checks=0;
#define require(value) do{++checks;assert(value);}while(0)
using Result=CapacitiveTouch::Result;
void point(uint8_t *p,uint16_t x,uint16_t y){p[0]=0x80|(x>>8);p[1]=x;p[2]=y>>8;p[3]=y;}
int main(){
 uint16_t x=777,y=888;uint8_t p[35]{};
 for(uint8_t r=0;r<4;++r)for(uint16_t px:{uint16_t(0),uint16_t(319)})for(uint16_t py:{uint16_t(0),uint16_t(479)}){
   point(p,px,py);require(S3CapacitiveTouch::decode(p,7,1,x,y,r)==Result::Pressed);
   const uint16_t ex[]={px,py,uint16_t(319-px),uint16_t(479-py)};
   const uint16_t ey[]={py,uint16_t(319-px),uint16_t(479-py),px};require(x==ex[r]&&y==ey[r]);
 }
 point(p,320,0);require(S3CapacitiveTouch::decode(p,7,1,x,y,0)==Result::Invalid);
 point(p,0,480);require(S3CapacitiveTouch::decode(p,7,1,x,y,0)==Result::Invalid);
 point(p,20,30);require(S3CapacitiveTouch::decode(p,7,1,x,y,0,false,true,true)==Result::Pressed&&x==299&&y==449);
 point(p+7,40,50);require(S3CapacitiveTouch::decode(p,14,2,x,y,0)==Result::Invalid);
 p[0]=0;require(S3CapacitiveTouch::decode(p,14,2,x,y,0)==Result::Pressed&&x==40&&y==50);
 p[7]=0;require(S3CapacitiveTouch::decode(p,14,2,x,y,0)==Result::Released);
 require(S3CapacitiveTouch::decode(p,6,1,x,y,0)==Result::Invalid);
 require(S3CapacitiveTouch::decode(p,35,6,x,y,0)==Result::Invalid);
 require(S3CapacitiveTouch::decode(nullptr,7,1,x,y,0)==Result::Invalid);
 HostWire::reset();TwoWire wire(0);S3CapacitiveTouch touch(wire);
 require(!touch.begin(38,39)&&!touch.healthy());
 HostWire::Device device;device.wideRegister=true;device.registers[9]=5;device.registers[0x10]=8;
 point(&device.registers[0x14],100,200);HostWire::devices[0x55]=device;
 require(touch.read(x,y,0)==Result::Invalid);advanceMillis(1000);
 require(touch.read(x,y,0)==Result::Pressed&&touch.healthy()&&x==100&&y==200);
 HostWire::devices[0x55].registers[0x10]=0;
 require(touch.read(x,y,0)==Result::Released);
 HostWire::devices.erase(0x55);require(touch.read(x,y,0)==Result::Invalid&&!touch.healthy());
 HostWire::devices[0x55]=device;require(touch.read(x,y,0)==Result::Invalid);advanceMillis(1000);
 require(touch.read(x,y,1)==Result::Pressed&&x==200&&y==219);
 HostWire::devices[0x55].registers[9]=0;
 S3CapacitiveTouch invalid(wire);require(!invalid.begin(38,39));
 printf("ES3C35P 0x55 touch: %u checks passed\n",checks);
}
