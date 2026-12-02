#define CONFIG_BOARD_PROFILE 1
#include "DisplaySurface.h"
#include "ReceiverStatus.h"
#include <cassert>
#include <iostream>
struct FakeDisplay {
  int w=320,h=480,y=0,yy=0,clipY=-1,clipH=0;
  int width()const{return w;}int height()const{return h;}
  void setClipRect(int,int top,int,int height){clipY=top;clipH=height;}
  void setRotation(uint8_t r){w=r%2?480:320;h=r%2?320:480;}
  template<class C>void fillRect(int,int top,int,int,C){y=top;}
  template<class C>void drawLine(int,int top,int,int bottom,C){y=top;yy=bottom;}
  int drawString(const char*,int,int top,uint8_t){y=top;return 1;}
};
int main(){
  DisplaySurface<FakeDisplay> display;
  display.setContentOffset(24);assert(display.height()==456&&display.physicalHeight()==480&&display.clipY==24&&display.clipH==456);
  display.fillScreen(1);assert(display.y==24);display.fillRect(0,10,1,1,1);assert(display.y==34);
  display.drawLine(0,0,1,30,1);assert(display.y==24&&display.yy==54);display.drawString("Time",0,0);assert(display.y==24);
  display.setRotation(1);assert(display.height()==296&&display.width()==480&&display.clipY==24&&display.clipH==296);
  display.setContentOffset(0);assert(display.height()==320&&display.clipY==0);
  using namespace ReceiverStatus;
  assert(classify(100,false,0,false,0,false,false)==State::Disconnected);
  assert(classify(100,true,100,false,0,false,false)==State::Unrecognized);
  assert(classify(100,true,100,true,100,false,false)==State::NoFix);
  assert(classify(100,true,100,true,100,true,false)==State::Locked);
  assert(classify(100,true,100,true,100,true,true)==State::Rejected);
  assert(classify(6001,true,0,true,0,true,false)==State::Disconnected);
  assert(bars(State::NoFix,12,1)==0&&bars(State::Locked,12,1)==4&&bars(State::Locked,8,2)==3&&bars(State::Locked,5,4)==2&&bars(State::Locked,4,7)==1);
  assert(bars(State::Locked,-1,NAN)==0);
  std::cout<<"App content surface / GPS connection and quality checks passed\n";
}
