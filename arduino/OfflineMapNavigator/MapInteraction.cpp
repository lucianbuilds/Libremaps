#include "MapInteraction.h"

#include <math.h>

namespace {
double longitudeScale(int32_t latitude) {
  // The map center is constant for thousands of vertices in one redraw.
  // Avoid a software double-precision cosine for every projected vertex.
  static int32_t cachedLatitude=INT32_MIN;
  static double cachedScale=0;
  if(latitude!=cachedLatitude){
    cachedLatitude=latitude;
    cachedScale=fmax(0.000001,0.11132*fabs(cos(latitude*0.000001*DEG_TO_RAD)));
  }
  return cachedScale;
}
GeoPoint coordinate(double lat, double lon) {
  lat = fmax(-89999999.0, fmin(89999999.0, lat));
  lon = fmod(lon + 180000000.0, 360000000.0);
  if (lon < 0) lon += 360000000.0;
  int32_t longitude=(int32_t)llround(lon-180000000.0);
  if(longitude>=180000000L)longitude-=360000000L;
  return {(int32_t)llround(lat),longitude};
}
}  // namespace

GeoPoint MapInteraction::panCenter(const MapView &origin, float dx, float dy) {
  if(!isfinite(dx)||!isfinite(dy)||!isfinite(origin.metersPerPixel)||origin.metersPerPixel<=0)
    return origin.center;
  return coordinate(origin.center.latE6 + dy * origin.metersPerPixel / 0.11132,
                    origin.center.lonE6 - dx * origin.metersPerPixel / longitudeScale(origin.center.latE6));
}
GeoPoint MapInteraction::pointAtScreen(const MapView &view, float x, float y,
                                       uint16_t width, uint16_t height) {
  if(!width||!height)return view.center;
  return panCenter(view, width * 0.5f - x, height * 0.5f - y);
}
void MapInteraction::project(const GeoPoint &point, const MapView &view,
                             uint16_t width, uint16_t height, float &x, float &y) {
  if(!width||!height||!isfinite(view.metersPerPixel)||view.metersPerPixel<=0){x=y=NAN;return;}
  // Runs for every vertex of a map frame. This chip does double precision in software, so the
  // scale is worked out once per view and the vertex uses whole-number offsets and float.
  static int32_t cachedLatitude=INT32_MIN;
  static float cachedMeters=0,scaleX=0,scaleY=0;
  if(view.center.latE6!=cachedLatitude||view.metersPerPixel!=cachedMeters){
    cachedLatitude=view.center.latE6;cachedMeters=view.metersPerPixel;
    scaleX=(float)(longitudeScale(cachedLatitude)/cachedMeters);
    scaleY=(float)(0.11132/cachedMeters);
  }
  int32_t deltaLongitude=point.lonE6-view.center.lonE6;
  if(deltaLongitude>180000000L)deltaLongitude-=360000000L;
  if(deltaLongitude<-180000000L)deltaLongitude+=360000000L;
  x=width*0.5f+deltaLongitude*scaleX;
  y=height*0.5f-(point.latE6-view.center.latE6)*scaleY;
}
void MapInteraction::zoomAtScreen(MapView &view, float factor, float x, float y,
                                  uint16_t width, uint16_t height,
                                  float minimum, float maximum) {
  if (!isfinite(factor) || factor <= 0 || !isfinite(minimum)||!isfinite(maximum)||
      minimum <= 0 || maximum < minimum||!isfinite(view.metersPerPixel)||view.metersPerPixel<=0||
      !isfinite(x)||!isfinite(y)||!width||!height) return;
  const GeoPoint anchor = pointAtScreen(view, x, y, width, height);
  view.metersPerPixel = constrain(view.metersPerPixel * factor, minimum, maximum);
  view.center.latE6 = coordinate(anchor.latE6 + (y - height * 0.5f) * view.metersPerPixel / 0.11132,
                                 view.center.lonE6).latE6;
  view.center = coordinate(view.center.latE6, anchor.lonE6 -
      (x - width * 0.5f) * view.metersPerPixel / longitudeScale(view.center.latE6));
}
