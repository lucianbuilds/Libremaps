// Executes the real streaming rasterizer and map gesture math with MSVC.
#include "ScanlineFill.h"
#include "MapInteraction.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Pixel { float x, y; };
using Ring = std::vector<Pixel>;
using Polygon = std::vector<Ring>;
uint64_t checks = 0;
void require(bool condition, const char *message) {
  ++checks;
  if (!condition) throw std::runtime_error(message);
}
bool close(double a, double b, double tolerance=0.001) {
  return std::fabs(a-b) <= tolerance;
}
GeoPoint point(double latitude, double longitude) {
  return {int32_t(std::llround(latitude*1000000)), int32_t(std::llround(longitude*1000000))};
}
bool equal(const GeoPoint &a, const GeoPoint &b) {
  return a.latE6==b.latE6 && a.lonE6==b.lonE6;
}
bool equalView(const MapView &a, const MapView &b) {
  return equal(a.center,b.center) && a.metersPerPixel==b.metersPerPixel;
}

struct Canvas {
  int width, height, left, top, right, bottom;
  std::vector<uint8_t> mask;
  uint64_t spans=0;
};
void span(int16_t x,int16_t y,int16_t length,void *context) {
  Canvas &canvas=*static_cast<Canvas *>(context);
  require(length>0,"rasterizer emitted empty span");
  require(x>=canvas.left && y>=canvas.top && x+length<=canvas.right && y<canvas.bottom,
          "rasterizer emitted a span outside its tile clip");
  ++canvas.spans;
  for(int at=x;at<x+length;++at) {
    const size_t index=size_t(y)*canvas.width+at;
    require(!canvas.mask[index],"rasterizer emitted overlapping spans");
    canvas.mask[index]=1;
  }
}

// Independent reference: horizontal ray containment at each pixel center,
// examining complete source rings rather than scanline events or spans.
bool referenceInside(double px,double py,const Polygon &polygon) {
  bool inside=false;
  for(const Ring &ring:polygon) {
    for(size_t i=0;i<ring.size();++i) {
      const Pixel a=ring[i],b=ring[(i+1)%ring.size()];
      if ((a.y>py)!=(b.y>py)) {
        const double cross=double(a.x)+(py-double(a.y))*(double(b.x)-a.x)/(double(b.y)-a.y);
        if(px<cross)inside=!inside;
      }
    }
  }
  return inside;
}

void compare(ScanlineFill &fill,const Polygon &polygon,int width,int height,
             int left=0,int top=0,int right=-1,int bottom=-1,size_t chunk=96) {
  if(right<0)right=width;
  if(bottom<0)bottom=height;
  require(fill.begin(uint16_t(width),uint16_t(height),int16_t(left),int16_t(top),
                     int16_t(right),int16_t(bottom)),"valid rasterizer begin rejected");
  for(const Ring &openRing:polygon) {
    if(openRing.empty())continue;
    Ring closed=openRing;
    if(closed.back().x!=closed.front().x||closed.back().y!=closed.front().y)closed.push_back(closed.front());
    // The converter's shared-endpoint chunks must neither drop nor duplicate edges.
    for(size_t start=0;start+1<closed.size();start+=chunk-1) {
      const size_t end=std::min(start+chunk,closed.size());
      for(size_t index=start+1;index<end;++index)
        fill.addEdge(closed[index-1].x,closed[index-1].y,closed[index].x,closed[index].y);
    }
  }
  Canvas canvas{width,height,std::max(0,left),std::max(0,top),
                std::min(width,right),std::min(height,bottom),std::vector<uint8_t>(size_t(width)*height)};
  fill.finish(span,&canvas);
  for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
    const bool expected=x>=canvas.left && x<canvas.right && y>=canvas.top && y<canvas.bottom &&
                        referenceInside(x+0.5,y+0.5,polygon);
    if(canvas.mask[size_t(y)*width+x]!=expected) {
      std::cerr<<"pixel mismatch at "<<x<<","<<y<<" dimensions "<<width<<"x"<<height<<"\n";
      require(false,"scanline output disagrees with independent pixel-center containment");
    }
    ++checks;
  }
}

void rasterExamples() {
  ScanlineFill fill;
  const Ring square{{2,2},{14,2},{14,10},{2,10}};
  compare(fill,{square},17,13);
  compare(fill,{{{0.5f,0.5f},{15.5f,0.5f},{8.5f,11.5f}}},17,13);
  compare(fill,{{{-20,-20},{30,-20},{30,30},{-20,30}},
                {{3,3},{9,3},{9,8},{3,8}}},17,13);
  Ring reversed{{3,3},{3,8},{9,8},{9,3}};
  compare(fill,{{{-20,-20},{30,-20},{30,30},{-20,30}},reversed},17,13);
  // A source water/park area can enclose the complete viewport without a vertex in it.
  compare(fill,{{{-1e30f,-1e30f},{1e30f,-1e30f},{1e30f,1e30f},{-1e30f,1e30f}}},480,320);
  compare(fill,{{{-1000,-1000},{1000,-1000},{1000,1000},{-1000,1000}}},320,480);
  compare(fill,{{{-1000,-1000},{1000,-1000},{1000,1000},{-1000,1000}}},71,59,13,7,49,41);
  // Odd width verifies bit stride and its unused padding columns.
  compare(fill,{{{-9,1},{80,4},{62,57},{2,61}}},73,61,0,3,73,59);
  // Touching vertices and fractional edge positions use half-open intervals.
  compare(fill,{{{1.5f,1.5f},{8.5f,1.5f},{8.5f,8.5f},{1.5f,8.5f}},
                {{8.5f,8.5f},{14.5f,8.5f},{14.5f,11.5f},{8.5f,11.5f}}},17,13);
}

void randomRaster() {
  ScanlineFill fill;
  std::mt19937 random(0xC1D9341U);
  std::uniform_real_distribution<float> radius(7,60),jitter(-0.22f,0.22f);
  for(unsigned sample=0;sample<512;++sample) {
    const unsigned count=3+random()%125;
    const float cx=10+float(random()%51),cy=5+float(random()%48);
    Ring outer;
    for(unsigned index=0;index<count;++index) {
      const double angle=(double(index)+jitter(random))*2*PI/count;
      const double r=radius(random);
      outer.push_back({float(cx+r*std::cos(angle)),float(cy+r*std::sin(angle))});
    }
    Polygon polygon{outer};
    if(sample%3==0) {
      Ring hole;
      for(unsigned index=0;index<12;++index) {
        const double angle=double(index)*2*PI/12;
        hole.push_back({float(cx+3*std::cos(angle)),float(cy+3*std::sin(angle))});
      }
      if(sample%2)std::reverse(hole.begin(),hole.end());
      polygon.push_back(hole);
    }
    if(sample%2)std::reverse(polygon[0].begin(),polygon[0].end());
    compare(fill,polygon,73,61,sample%4,2,70,59,(sample%4==0)?7:96);
  }
}

void rasterInvalidInputs() {
  ScanlineFill fill;
  const uint16_t widths[]={0,481,480,321};
  const uint16_t heights[]={320,320,481,480};
  for(unsigned i=0;i<4;++i)require(!fill.begin(widths[i],heights[i],0,0,widths[i],heights[i]),
                                 "oversized/zero raster dimensions accepted");
  require(!fill.begin(40,40,5,5,5,20),"empty horizontal tile accepted");
  require(!fill.begin(40,40,0,30,40,20),"reversed vertical tile accepted");
  require(!fill.begin(40,40,-10,-10,-1,-1),"fully offscreen tile accepted");
  Canvas blank{40,40,0,0,40,40,std::vector<uint8_t>(1600)};
  fill.addEdge(1,1,10,20);fill.finish(span,&blank);
  require(blank.spans==0,"failed begin did not disable stale raster state");
  require(fill.begin(40,40,0,0,40,40),"rasterizer did not recover after invalid begin");
  const float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
  fill.addEdge(nan,0,20,20);fill.addEdge(0,inf,20,20);fill.addEdge(0,0,20,-inf);
  fill.addEdge(0,5,20,5);fill.addEdge(10,10,10,10);fill.finish(nullptr,nullptr);
  fill.finish(span,&blank);
  require(blank.spans==0,"nonfinite or horizontal edges modified empty fill");
}

void projectionRoundtrip() {
  const GeoPoint centers[]={point(37.804,-122.258),point(0,0),point(-33.87,151.21),point(80,179.9999)};
  for(const GeoPoint center:centers)for(const float scale:{0.5f,2.0f,20.0f,200.0f}) {
    const MapView view{center,scale};
    for(const auto dimensions:{std::pair<uint16_t,uint16_t>{480,320},{320,480}}) {
      const auto width=dimensions.first,height=dimensions.second;
      for(float sx:{12.25f,float(width)*0.5f,float(width)-12.75f})
        for(float sy:{8.25f,float(height)*0.5f,float(height)-17.75f}) {
          const GeoPoint coordinate=MapInteraction::pointAtScreen(view,sx,sy,width,height);
          float x=0,y=0;MapInteraction::project(coordinate,view,width,height,x,y);
          require(close(x,sx,0.13)&&close(y,sy,0.13),"map screen/coordinate roundtrip exceeds E6 quantization");
        }
    }
  }
  const MapView dateline{point(0,179.9999),2};
  float x,y;MapInteraction::project(point(0,-179.9999),dateline,480,320,x,y);
  require(close(x,251.132,0.001)&&close(y,160),"projection chose long route across dateline");
  const auto east=MapInteraction::pointAtScreen(dateline,400,160,480,320);
  require(east.lonE6<0,"screen coordinate failed to wrap longitude at dateline");
  const auto north=MapInteraction::panCenter({point(89.99999,0),10},0,1000);
  const auto south=MapInteraction::panCenter({point(-89.99999,0),10},0,-1000);
  require(north.latE6==89999999 && south.latE6==-89999999,"pan did not clamp pole latitude");
  const auto huge=MapInteraction::panCenter({point(0,179),20},-1e9f,0);
  require(huge.lonE6>=-180000000 && huge.lonE6<180000000,"large pan left longitude outside WGS84");
}

void drags() {
  const MapView origin{point(37.804,-122.258),2};
  const auto right=MapInteraction::panCenter(origin,80,0),down=MapInteraction::panCenter(origin,0,80);
  require(right.lonE6<origin.center.lonE6&&right.latE6==origin.center.latE6,"right drag did not move map center west");
  require(down.latE6>origin.center.latE6&&down.lonE6==origin.center.lonE6,"down drag did not move map center north");
  const auto anchor=MapInteraction::pointAtScreen(origin,127,219,480,320);
  const MapView dragged{MapInteraction::panCenter(origin,83.5f,-62.5f),origin.metersPerPixel};
  float x,y;MapInteraction::project(anchor,dragged,480,320,x,y);
  require(close(x,127+83.5,0.06)&&close(y,219-62.5,0.06),"drag did not translate visible map with finger");
}

void zooms() {
  for(const auto dimensions:{std::pair<uint16_t,uint16_t>{480,320},{320,480}}) {
    const auto width=dimensions.first,height=dimensions.second;
    for(float factor:{0.5f,2.0f,0.001f,10000.0f}) {
      MapView view{point(37.804,-122.258),4};
      const auto anchor=MapInteraction::pointAtScreen(view,123.5f,211.5f,width,height);
      MapInteraction::zoomAtScreen(view,factor,123.5f,211.5f,width,height,0.5f,300);
      require(view.metersPerPixel>=0.5f && view.metersPerPixel<=300,"zoom scale did not clamp");
      float x,y;MapInteraction::project(anchor,view,width,height,x,y);
      require(close(x,123.5,0.13)&&close(y,211.5,0.13),"zoom failed to preserve touched geographic anchor");
    }
  }
  MapView view{point(0,179.9999),4};
  const auto anchor=MapInteraction::pointAtScreen(view,455,135,480,320);
  MapInteraction::zoomAtScreen(view,0.5f,455,135,480,320,0.5f,300);
  float x,y;MapInteraction::project(anchor,view,480,320,x,y);
  require(close(x,455,0.06)&&close(y,135,0.06),"dateline zoom shifted anchor");
}

void invalidZooms() {
  const MapView original{point(37.804,-122.258),4};
  const float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
  for(float factor:{0.0f,-1.0f,nan,inf}) {
    MapView view=original;
    MapInteraction::zoomAtScreen(view,factor,100,200,480,320,0.5f,300);
    require(equalView(view,original),"invalid zoom factor modified view");
  }
  for(const auto limits:{std::pair<float,float>{0,300},{5,1},{nan,300},{0.5f,nan},{0.5f,inf}}) {
    MapView view=original;
    MapInteraction::zoomAtScreen(view,2,100,200,480,320,limits.first,limits.second);
    require(equalView(view,original),"invalid zoom limits modified view");
  }
  for(const auto position:{std::pair<float,float>{nan,10},{10,inf}}) {
    MapView view=original;
    MapInteraction::zoomAtScreen(view,2,position.first,position.second,480,320,0.5f,300);
    require(equalView(view,original),"nonfinite touch anchor modified view");
  }
}
} // namespace

int main(int argc,char **argv) {
  try {
    const bool rasterOnly=argc>1&&std::string(argv[1])=="--raster-only";
    rasterExamples();randomRaster();rasterInvalidInputs();
    if(!rasterOnly) { projectionRoundtrip();drags();zooms();invalidZooms(); }
    std::cout<<"Map rendering/interaction checks passed: "<<checks<<"\n";
    return 0;
  } catch(const std::exception &error) {
    std::cerr<<"FAIL after "<<checks<<" checks: "<<error.what()<<"\n";
    return 1;
  }
}
