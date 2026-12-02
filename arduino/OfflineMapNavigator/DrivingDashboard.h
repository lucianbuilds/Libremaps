#pragma once
#include <stdint.h>
#include <math.h>

// RAM-only trip estimates from fresh GPS speed, integrated once per accepted
// sample. Gaps and rejected fixes never accrue time or distance.
class DrivingTrip {
 public:
  double meters=0;
  uint64_t movingMs=0;
  float peakKmph=0;
  void reset(){*this=DrivingTrip{};}
  void pause(){previous_=false;}
  void sample(uint32_t now,float speed){
    if(!isfinite(speed)||speed<0){pause();return;}
    if(speed>peakKmph)peakKmph=speed;
    if(previous_){
      const uint32_t dt=now-at_;
      if(dt<=5000&&speed>=3&&speed_>=3){
        movingMs+=dt;meters+=(speed+speed_)*0.5/3.6*dt/1000;
      }
    }
    at_=now;speed_=speed;previous_=true;
  }
  float averageKmph()const{return movingMs?float(meters*3600/movingMs):NAN;}
 private:
  bool previous_=false;uint32_t at_=0;float speed_=0;
};

namespace DrivingDashboard {
constexpr unsigned Screens=6;
// One layout shared by rendering and hit testing, for all four rotations.
struct Layout {
  int width,height;
  int footer()const{return height-68;}
  int top()const{return 56;}
  int contentHeight()const{return footer()-top()-8;}
  int columnWidth()const{return (width-24)/2;}
  int bottomAction(int x,int y)const{
    if(y<footer()||y>=height-16||x<8||x>=width-8)return -1;
    const int col=(x-8)*4/(width-16);return col<4?col:-1;
  }
};
inline unsigned next(unsigned screen,int direction){return (screen+Screens+(direction<0?-1:1))%Screens;}
}
