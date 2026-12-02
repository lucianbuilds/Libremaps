#include "CapacitiveTouch.h"
#include <cassert>
#include <cstdio>

using Result=CapacitiveTouch::Result;
static unsigned checks=0;
static void require(bool value){++checks;assert(value);}
static void frame(uint8_t *bytes,uint16_t x,uint16_t y,uint8_t event=0,uint8_t contacts=1){
  bytes[0]=contacts;bytes[1]=(event<<6)|(x>>8);bytes[2]=x&255;
  bytes[3]=0x50|(y>>8);bytes[4]=y&255; // Contact ID must not leak into Y.
}
int main(){
  uint16_t x=777,y=888;uint8_t bytes[5];
  for(uint8_t rotation=0;rotation<4;++rotation)
    for(uint16_t px:{uint16_t(0),uint16_t(319)})
      for(uint16_t py:{uint16_t(0),uint16_t(479)}){
        frame(bytes,px,py,2);
        require(CapacitiveTouch::decode(bytes,5,x,y,rotation)==Result::Pressed);
        const uint16_t expectedX[]={px,py,uint16_t(319-px),uint16_t(479-py)};
        const uint16_t expectedY[]={py,uint16_t(319-px),uint16_t(479-py),px};
        require(x==expectedX[rotation]&&y==expectedY[rotation]);
      }
  frame(bytes,100,200);require(CapacitiveTouch::decode(bytes,5,x,y,0,false,true,true)==Result::Pressed);
  require(x==219&&y==279);
  frame(bytes,400,200);require(CapacitiveTouch::decode(bytes,5,x,y,0,true)==Result::Pressed);
  require(x==200&&y==400);
  frame(bytes,320,100);require(CapacitiveTouch::decode(bytes,5,x,y,0)==Result::Invalid);
  frame(bytes,10,480);require(CapacitiveTouch::decode(bytes,5,x,y,0)==Result::Invalid);
  frame(bytes,10,20,1);require(CapacitiveTouch::decode(bytes,5,x,y,0)==Result::Released);
  frame(bytes,10,20,3);require(CapacitiveTouch::decode(bytes,5,x,y,0)==Result::Invalid);
  frame(bytes,10,20,0,0);require(CapacitiveTouch::decode(bytes,5,x,y,0)==Result::Released);
  frame(bytes,10,20,0,2);require(CapacitiveTouch::decode(bytes,5,x,y,0)==Result::Invalid);
  require(CapacitiveTouch::decode(nullptr,5,x,y,0)==Result::Invalid);
  require(CapacitiveTouch::decode(bytes,4,x,y,0)==Result::Invalid);
  HostWire::reset();TwoWire wire(0);CapacitiveTouch touch(wire);
  require(!touch.begin(21,22));require(!touch.healthy());
  HostWire::Device device;device.registers[0xA3]=0x64;HostWire::devices[0x38]=device;
  frame(bytes,123,456,2);
  for(int i=0;i<5;++i)HostWire::devices[0x38].registers[2+i]=bytes[i];
  require(touch.read(x,y,1)==Result::Invalid); // Bounded reconnect polling.
  advanceMillis(1000);
  require(touch.read(x,y,1)==Result::Pressed&&x==456&&y==196&&touch.healthy());
  HostWire::devices.clear();require(touch.read(x,y,1)==Result::Invalid&&!touch.healthy());
  HostWire::devices[0x38]=device;HostWire::devices[0x38].registers[0xA3]=0x55;
  advanceMillis(1000);require(touch.read(x,y,1)==Result::Invalid&&!touch.healthy());
  require(!touch.begin(21,22)); // An unrelated I2C device is not a touch panel.
  require(!touch.begin(-1,22));
  printf("Capacitive touch: %u checks passed\n",checks);
}
