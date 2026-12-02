#pragma once
#include <stdint.h>
// Translate the app coordinate system below the status bar without resampling
// the framebuffer. Drawing and touch use the same offset in every rotation.
template<class Base>class DisplaySurface:public Base {
 public:
  int contentOffset()const{return offset_;}
  int physicalHeight()const{return Base::height();}
  int height()const{return Base::height()-offset_;}
  void setContentOffset(int y){
    offset_=y;
#if CONFIG_BOARD_PROFILE == 1
    Base::setClipRect(0,offset_,Base::width(),Base::height()-offset_);
#else
    Base::setViewport(0,offset_,Base::width(),Base::height()-offset_,false);
#endif
  }
  void setRotation(uint8_t rotation){Base::setRotation(rotation);setContentOffset(offset_);}
  template<class C>void fillScreen(C c){Base::fillRect(0,offset_,Base::width(),height(),c);}
  template<class C>void fillRect(int x,int y,int w,int h,C c){Base::fillRect(x,y+offset_,w,h,c);}
  template<class C>void drawRect(int x,int y,int w,int h,C c){Base::drawRect(x,y+offset_,w,h,c);}
  template<class C>void fillRoundRect(int x,int y,int w,int h,int r,C c){Base::fillRoundRect(x,y+offset_,w,h,r,c);}
  template<class C>void drawRoundRect(int x,int y,int w,int h,int r,C c){Base::drawRoundRect(x,y+offset_,w,h,r,c);}
  template<class C>void drawLine(int x,int y,int xx,int yy,C c){Base::drawLine(x,y+offset_,xx,yy+offset_,c);}
  template<class C>void drawFastHLine(int x,int y,int w,C c){Base::drawFastHLine(x,y+offset_,w,c);}
  template<class C>void drawFastVLine(int x,int y,int h,C c){Base::drawFastVLine(x,y+offset_,h,c);}
  template<class C>void drawCircle(int x,int y,int r,C c){Base::drawCircle(x,y+offset_,r,c);}
  template<class C>void fillCircle(int x,int y,int r,C c){Base::fillCircle(x,y+offset_,r,c);}
  template<class C>void drawTriangle(int x,int y,int xx,int yy,int xxx,int yyy,C c){Base::drawTriangle(x,y+offset_,xx,yy+offset_,xxx,yyy+offset_,c);}
  template<class C>void fillTriangle(int x,int y,int xx,int yy,int xxx,int yyy,C c){Base::fillTriangle(x,y+offset_,xx,yy+offset_,xxx,yyy+offset_,c);}
  auto drawString(const char*s,int x,int y,uint8_t font=1){return Base::drawString(s,x,y+offset_,font);}
  auto drawCentreString(const char*s,int x,int y,uint8_t font=1){return Base::drawCentreString(s,x,y+offset_,font);}
  auto drawRightString(const char*s,int x,int y,uint8_t font=1){return Base::drawRightString(s,x,y+offset_,font);}
 private:int offset_=0;
};
