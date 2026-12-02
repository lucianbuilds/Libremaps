#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <TinyGPSPlus.h>
#include <Preferences.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif
#include <math.h>

#include "config.h"
#include "MapStore.h"
#include "SearchIndex.h"
#include "BackcountryTools.h"
#include "NavigationData.h"
#include "ScanlineFill.h"
#include "MapInteraction.h"
#include "BackgroundService.h"
#include "CapacitiveTouch.h"
#include "GpsFixFilter.h"
#include "GpsNavigation.h"
#include "GpsStream.h"
#include "GpsBaudScanner.h"

namespace {
uint16_t C_BG = 0xEF7D, C_CARD = 0xFFFF, C_TEXT = 0x18E3, C_MUTED = 0x7BEF;
uint16_t C_BLUE = 0x1D7F, C_WATER = 0x9E7F, C_PARK = 0xAF37, C_ROAD = 0xFFFF;
uint16_t C_MAJOR_ROAD = 0xFD20, C_TRAIL = 0xAD55, C_RIVER = 0x5DDF;
uint16_t C_BOUNDARY = 0xBDF7, C_CONTOUR = 0xD69A, C_ALERT = 0xD000, C_GOOD = 0x0480;

enum class Page : uint8_t { Map, Settings, Search, Bookmarks, Waypoints, Mark,
                          Coordinates, Elevation, Compass, Emergency, Health, Daylight, Editor };
enum class EditTarget : uint8_t { Waypoint, Bookmark, Weather, Search };
using GpsProtocol=GpsStream::Protocol;
using Bookmark = NavigationData::MapBookmark;

TFT_eSPI tft;
TwoWire touchWire(0); // Compass uses I2C controller 1, independently.
CapacitiveTouch capacitiveTouch(touchWire);
HardwareSerial gpsPort(2);
TinyGPSPlus gps;
UbxReceiver ubxReceiver;
GpsStream gpsStream(gps,ubxReceiver);
GpsBaudScanner gpsBaudScanner;
GpsNavigation gpsNavigation(gps,&ubxReceiver);
bool gpsPositionRejected=false;
Preferences preferences;
MapStore maps(SD);
SearchIndex search(SD);
NavigationData navigation(SD);
NavigationData::RouteProjection routePosition;
float routeProgress = NAN;

MapView view{{CONFIG_DEFAULT_LAT_E6, CONFIG_DEFAULT_LON_E6},
             CONFIG_DEFAULT_METERS_PER_PIXEL};
LayerSettings layers;
Destination destination;
SearchResult searchResults[CONFIG_MAX_SEARCH_RESULTS];
uint8_t searchCount = 0;
char searchQuery[24]{};
Page page = Page::Map;
bool sdReady = false;
bool gpsHasFix = false;
bool following = true;
bool touchWasDown = false;
bool sidebarOpen = false;
bool imperialUnits = CONFIG_DEFAULT_IMPERIAL_UNITS;
bool lowPowerMode = CONFIG_DEFAULT_LOW_POWER;
bool gloveControls = CONFIG_DEFAULT_GLOVE_CONTROLS;
bool routeLoaded = false;
bool trackRecording = true;
uint8_t screenRotation = CONFIG_SCREEN_ROTATION;
GpsProtocol gpsProtocol = GpsProtocol::Unknown;
uint32_t gpsBaud = CONFIG_GPS_BAUD;
uint32_t lastTrackLog = 0;
uint32_t lastBatterySample = 0;
GeoPoint lastGpsPoint{};
GeoPoint lastRenderedPoint{};
bool hasRenderedPoint = false;
bool hasAcceptedGpsPoint = false;
bool routeFollowing = false;
Bookmark bookmarks[12];
uint8_t bookmarkCount = 0;
float batteryPercent = -1.0f;
float batteryVoltage = 0.0f;
bool usbPowerPresent = false;
uint32_t lastUsbPowerSample = 0;
bool screenDirty = true;
uint8_t theme = 0, menuOffset = 0, settingsOffset = 0, listOffset = 0;
int16_t utcOffsetMinutes = CONFIG_UTC_OFFSET_MINUTES;
bool charging = false, offRouteAlert = false;
uint32_t offRouteSince = 0, lastDetailRefresh = 0, lastElevationSample = 0;
float currentAltitude = NAN;
bool terrainAltitude = false;
bool sampledRouteElevation = false;
float contourInterval = 0;
char notice[64]{}, editText[145]{}, weatherNote[145]{};
EditTarget editTarget = EditTarget::Waypoint;
Page editorReturn = Page::Mark;
uint32_t noticeUntil = 0;
GeoPoint markPoint{};
float lastHeading = NAN;
bool headingAvailable = false, magneticHeading = false;
float lastBatteryDrawn = -1;
uint32_t lastCompassSample = 0;
uint32_t lastOffRouteCheck = 0;
bool trackBreakNext = false;
bool markNeedsFix = true;
uint8_t compassBaseRotation = CONFIG_SCREEN_ROTATION;
uint32_t lastCalibrationSample = 0, lastCalibrationDraw = 0;
ScanlineFill polygonFill;

struct MapGesture {
  bool active = false, dragging = false;
  uint16_t startX = 0, startY = 0, x = 0, y = 0;
  uint32_t started = 0, lastDraw = 0;
  MapView origin{};
} mapGesture;
uint32_t lastMapTap = 0;
uint16_t lastMapTapX = 0, lastMapTapY = 0;
uint8_t editorKeyboardPage = 0;

struct MapLabel { int16_t x, y, width; char text[48]; };
struct RenderContext {
  TFT_eSPI *display; const MapView *view;
  MapLabel labels[64]; uint8_t labelCount = 0;
  GeoPoint polygonOrigin{};
  double polygonArea = 0, polygonLatMoment = 0, polygonLonMoment = 0;
  uint16_t polygonColor = 0;
};
float distanceMeters(const GeoPoint &a, const GeoPoint &b);
void roundedButton(int16_t x,int16_t y,int16_t w,int16_t h,const char *label,uint16_t fill=C_CARD);

int16_t screenWidth() { return tft.width(); }
int16_t screenHeight() { return tft.height(); }
bool isPortrait() { return screenHeight() > screenWidth(); }

const char *gpsProtocolName() {
  switch (gpsProtocol) {
    case GpsProtocol::Nmea: return "NMEA";
    case GpsProtocol::Ubx: return "UBX";
    default: return "scan";
  }
}

void showNotice(const char *text) {
  snprintf(notice, sizeof(notice), "%s", text);
  noticeUntil = millis() + 4000UL;
  screenDirty = true;
}

void applyTheme() {
  if (theme == 0) {
    C_BG=0xEF7D; C_CARD=0xFFFF; C_TEXT=0x18E3; C_MUTED=0x7BEF;
    C_BLUE=0x1D7F; C_WATER=0x9E7F; C_PARK=0xAF37; C_ROAD=0xFFFF;
    C_MAJOR_ROAD=0xFD20; C_TRAIL=0xAD55; C_RIVER=0x5DDF;
    C_BOUNDARY=0xBDF7; C_CONTOUR=0xD69A; C_ALERT=0xD000; C_GOOD=0x0480;
  } else if (theme == 1) {
    C_BG=0x0841; C_CARD=0x18E3; C_TEXT=0xEF7D; C_MUTED=0x9492;
    C_BLUE=0x4DFF; C_WATER=0x1948; C_PARK=0x12A4; C_ROAD=0xAD55;
    C_MAJOR_ROAD=0xFD20; C_TRAIL=0xC638; C_RIVER=0x5DDF;
    C_BOUNDARY=0x528A; C_CONTOUR=0x528A; C_ALERT=0xFAAA; C_GOOD=0x5FEA;
  } else {
    C_BG=0x0000; C_CARD=0x1800; C_TEXT=0xD800; C_MUTED=0x7800;
    C_BLUE=0xF800; C_WATER=0x4000; C_PARK=0x2800; C_ROAD=0xA800;
    C_MAJOR_ROAD=0xE800; C_TRAIL=0x9000; C_RIVER=0xB800;
    C_BOUNDARY=0x5800; C_CONTOUR=0x5000; C_ALERT=0xF800; C_GOOD=0xA800;
  }
}

uint16_t listRowHeight() { return gloveControls ? 56 : 44; }
uint8_t listPageSize() { return (screenHeight() - 104) / listRowHeight(); }
void pageHeader(const char *title) {
  tft.fillScreen(C_BG);
  // The back area remains glove sized even when the label is compact.
  tft.setTextColor(C_TEXT,C_BG); tft.drawString("< Map",12,16,2);
  tft.drawRightString(title,screenWidth()-12,16,2);
}
void listPager(uint8_t offset,uint16_t total) {
  char label[24]; snprintf(label,sizeof(label),"%u-%u / %u",offset+1,
      (unsigned)min((uint16_t)(offset+listPageSize()),total),(unsigned)total);
  roundedButton(10,screenHeight()-48,72,40,"Prev");
  roundedButton(screenWidth()-82,screenHeight()-48,72,40,"Next");
  tft.setTextColor(C_MUTED,C_BG); tft.drawCentreString(label,screenWidth()/2,screenHeight()-34,2);
}
void detailLine(int16_t y,const char *label,const char *value,uint16_t color=0) {
  const bool stacked=tft.textWidth(label,2)+tft.textWidth(value,2)>screenWidth()-32;
  tft.setTextColor(C_MUTED,C_BG); tft.drawString(label,12,y,stacked?1:2);
  tft.setTextColor(color ? color : C_TEXT,C_BG);
  tft.drawRightString(value,screenWidth()-12,y+(stacked?12:0),2);
}
GeoPoint displayedPosition() { return hasAcceptedGpsPoint ? lastGpsPoint : view.center; }
float freshGpsSpeedKmph() {
  return gpsNavigation.speedKmph();
}
float freshGpsCourseDegrees() {
  return gpsNavigation.courseDegrees();
}
bool navigationHeading(float &heading) {
  magneticHeading = Backcountry::compassHeading(heading);
  if (magneticHeading) {
    heading=Backcountry::normalizeHeading(heading-90.0f*((int)screenRotation-compassBaseRotation));
    return true;
  }
  if (gpsHasFix && isfinite(freshGpsCourseDegrees())&&freshGpsSpeedKmph()>=3.0f) {
    heading=freshGpsCourseDegrees(); return true;
  }
  return false;
}
void headingArrow(int16_t cx,int16_t cy,int16_t radius,float degrees,uint16_t color) {
  const float r=degrees*DEG_TO_RAD;
  const float s=sinf(r),c=cosf(r);
  const int16_t tipX=cx+radius*s,tipY=cy-radius*c;
  const int16_t leftX=cx-radius*0.45f*c-radius*0.5f*s;
  const int16_t leftY=cy-radius*0.45f*s+radius*0.5f*c;
  const int16_t rightX=cx+radius*0.45f*c-radius*0.5f*s;
  const int16_t rightY=cy+radius*0.45f*s+radius*0.5f*c;
  tft.fillTriangle(tipX,tipY,leftX,leftY,rightX,rightY,color);
}
void locate() {
  following=true; page=Page::Map; sidebarOpen=false;
  mapGesture.active=false;
  view.metersPerPixel=min(view.metersPerPixel,CONFIG_DEFAULT_METERS_PER_PIXEL);
  if (gpsHasFix) { view.center=lastGpsPoint; if(sdReady) maps.selectFor(view.center); }
  else showNotice("Waiting for a fresh GPS fix");
  screenDirty=true;
}
void updateElevation() {
  if (!gpsHasFix || millis()-lastElevationSample<10000UL) return;
  lastElevationSample=millis();
  float altitude=NAN;
  terrainAltitude=sdReady && Backcountry::sampleElevation(SD,
      lastGpsPoint.latE6/1000000.0,lastGpsPoint.lonE6/1000000.0,altitude,CONFIG_ELEVATION_DIR);
  if (!terrainAltitude)altitude=gpsNavigation.altitudeMeters();
  currentAltitude=altitude;
}
void formatAltitude(float meters,char *text,size_t size) {
  if (!isfinite(meters)) snprintf(text,size,"Unavailable");
  else snprintf(text,size,"%.0f %s",imperialUnits?meters*3.28084f:meters,imperialUnits?"ft":"m");
}

float longitudeMetersPerE6(int32_t latE6) {
  return 0.11132f * cosf(latE6 * 0.000001f * DEG_TO_RAD);
}

void project(const GeoPoint &point, const MapView &map, int16_t &x, int16_t &y) {
  float px,py;MapInteraction::project(point,map,screenWidth(),screenHeight(),px,py);
  x=(int16_t)constrain(px,-16000.0f,16000.0f);
  y=(int16_t)constrain(py,-16000.0f,16000.0f);
}

uint8_t zoomLevel(const MapView &map) {
  if (map.metersPerPixel <= 1.5f) return 6;
  if (map.metersPerPixel <= 3.0f) return 5;
  if (map.metersPerPixel <= 7.0f) return 4;
  if (map.metersPerPixel <= 18.0f) return 3;
  if (map.metersPerPixel <= 55.0f) return 2;
  return 1;
}

uint16_t colorFor(FeatureType type) {
  switch (type) {
    case FeatureType::RoadMajor: return C_MAJOR_ROAD;
    case FeatureType::RoadMinor: return C_ROAD;
    case FeatureType::Trail: return C_TRAIL;
    case FeatureType::River: return C_RIVER;
    case FeatureType::Water: return C_WATER;
    case FeatureType::Park: return C_PARK;
    case FeatureType::Contour: return C_CONTOUR;
    case FeatureType::Boundary: return C_BOUNDARY;
    case FeatureType::Railway: return C_TEXT;
    case FeatureType::Mountain: return C_TRAIL;
    case FeatureType::Summit: return C_TEXT;
    case FeatureType::Hazard: return C_ALERT;
    case FeatureType::Building: return C_BOUNDARY;
    default: return C_TEXT;
  }
}

uint8_t widthFor(FeatureType type) {
  return type == FeatureType::RoadMajor ? 4 :
         type == FeatureType::RoadMinor ? 2 : 1;
}

void drawGeoPath(const GeoPoint *points, uint16_t count, uint16_t color, uint8_t width) {
  int16_t oldX = 0, oldY = 0;
  for (uint16_t i = 0; i < count; ++i) {
    int16_t x, y;
    project(points[i], view, x, y);
    if (i) {
      tft.drawLine(oldX, oldY, x, y, color);
      if (width > 1) tft.drawLine(oldX, oldY + 1, x, y + 1, color);
      if (width > 2) tft.drawLine(oldX, oldY - 1, x, y - 1, color);
    }
    oldX = x; oldY = y;
  }
}

void queueMapLabel(RenderContext &ctx,const char *name,int16_t x,int16_t y) {
  if(!name[0]||ctx.labelCount>=64||x<5||y<(gloveControls?96:76)||y>screenHeight()-90)return;
  const int16_t w=tft.textWidth(name,2);
  if(x+w>screenWidth()-8)return;
  for(uint8_t i=0;i<ctx.labelCount;++i){const auto &l=ctx.labels[i];
    if(abs(y-l.y)<19&&x<l.x+l.width+8&&x+w+8>l.x)return;
    if(!strcmp(l.text,name)&&abs(y-l.y)<60&&abs(x-l.x)<160)return;
  }
  auto &l=ctx.labels[ctx.labelCount++];l.x=x;l.y=y;l.width=w;
  snprintf(l.text,sizeof(l.text),"%s",name);
}
void polygonSpan(int16_t x,int16_t y,int16_t length,void *raw) {
  BackgroundService::run();
  auto *ctx=static_cast<RenderContext *>(raw);
  ctx->display->drawFastHLine(x,y,length,ctx->polygonColor);
}
bool drawFeature(FeatureType type, uint8_t minZoom, const char *name,
                 const GeoPoint *points, uint16_t count,
                 const FeatureGeometry &geometry, void *rawContext) {
  auto *ctx = static_cast<RenderContext *>(rawContext);
  if (!count || zoomLevel(*ctx->view) < minZoom) return true;
  TFT_eSPI &d = *ctx->display;
  const uint16_t color = colorFor(type);
  const bool area=geometry.kind==GeometryKind::Polygon&&
    (type==FeatureType::Water||type==FeatureType::Park||type==FeatureType::Building);
  if(area){
    if(geometry.flags&FeatureStart){
      GeoPoint northwest{geometry.maxLatE6,geometry.minLonE6};
      GeoPoint southeast{geometry.minLatE6,geometry.maxLonE6};
      int16_t left,top,right,bottom;project(northwest,*ctx->view,left,top);project(southeast,*ctx->view,right,bottom);
      polygonFill.begin(screenWidth(),screenHeight(),left,top,right,bottom);
      ctx->polygonColor=color;ctx->polygonOrigin=points[0];
      ctx->polygonArea=ctx->polygonLatMoment=ctx->polygonLonMoment=0;
    }
    float previousX=0,previousY=0;
    for(uint16_t i=0;i<count;++i){
      float x,y;MapInteraction::project(points[i],*ctx->view,screenWidth(),screenHeight(),x,y);
      if(i){polygonFill.addEdge(previousX,previousY,x,y);
        if(!(geometry.flags&RingHole)){
          const double ax=(double)points[i-1].lonE6-ctx->polygonOrigin.lonE6;
          const double ay=(double)points[i-1].latE6-ctx->polygonOrigin.latE6;
          const double bx=(double)points[i].lonE6-ctx->polygonOrigin.lonE6;
          const double by=(double)points[i].latE6-ctx->polygonOrigin.latE6;
          const double cross=ax*by-bx*ay;
          ctx->polygonArea+=cross;ctx->polygonLatMoment+=(ay+by)*cross;
          ctx->polygonLonMoment+=(ax+bx)*cross;
        }
      }previousX=x;previousY=y;
    }
    if(geometry.flags&FeatureEnd){
      polygonFill.finish(polygonSpan,ctx);
      GeoPoint anchor=ctx->polygonOrigin;
      if(fabs(ctx->polygonArea)>1){
        anchor.latE6+=(int32_t)llround(ctx->polygonLatMoment/(3*ctx->polygonArea));
        anchor.lonE6+=(int32_t)llround(ctx->polygonLonMoment/(3*ctx->polygonArea));
      }
      // The full ring appears in multiple packs. Only its anchor's tile labels it.
      if(type!=FeatureType::Building&&anchor.latE6>=geometry.minLatE6&&anchor.latE6<geometry.maxLatE6&&
         anchor.lonE6>=geometry.minLonE6&&anchor.lonE6<geometry.maxLonE6){
        int16_t x,y;project(anchor,*ctx->view,x,y);queueMapLabel(*ctx,name,x+4,y-5);
      }
    }
    return true;
  }
  int16_t oldX = 0, oldY = 0;
  for (uint16_t i = 0; i < count; ++i) {
    int16_t x, y;
    project(points[i], *ctx->view, x, y);
    if (i && geometry.kind!=GeometryKind::Point) {
      const uint8_t w = widthFor(type);
      if (w > 1) d.drawLine(oldX, oldY, x, y, color);
      d.drawLine(oldX + (w > 2), oldY, x + (w > 2), y, color);
    }
    oldX = x; oldY = y;
  }
  const bool named = name[0] && ((type == FeatureType::RoadMajor && layers.streetNames) ||
      (type == FeatureType::RoadMinor && layers.streetNames && zoomLevel(*ctx->view) >= 4) ||
      (type == FeatureType::River && layers.riverNames) || type == FeatureType::Mountain ||
      type == FeatureType::Summit || type == FeatureType::Poi);
  if (type == FeatureType::Summit || type == FeatureType::Poi || type == FeatureType::Mountain) {
    d.fillCircle(oldX, oldY, type == FeatureType::Summit ? 4 : 3, color);
  }
  if (type == FeatureType::Hazard) {
    d.drawTriangle(oldX, oldY - 7, oldX - 7, oldY + 6, oldX + 7, oldY + 6, color);
    d.drawFastVLine(oldX, oldY - 3, 5, C_CARD);
    d.fillCircle(oldX, oldY + 4, 1, C_CARD);
  }
  if (named && oldX > 5 && oldX < screenWidth() - 55 && oldY > 34 && oldY < screenHeight() - 25) {
    queueMapLabel(*ctx,name,oldX+4,oldY-5);
  }
  if(type==FeatureType::Contour&&zoomLevel(*ctx->view)>=5){
    char *end=nullptr;const long elevation=strtol(name,&end,10);
    // Generated 20 m contours label every fifth line (100 m) at close zoom;
    // labels honor units and the shared overlap/size bounds. Other source
    // naming conventions are not guessed to be meters.
    if(end!=name&&strcmp(end," m")==0&&elevation>=-12000&&elevation<=12000&&elevation%100==0){
      char text[24];formatAltitude((float)elevation,text,sizeof(text));
      queueMapLabel(*ctx,text,oldX+4,oldY-5);
    }
  }
  return true;
}

void roundedButton(int16_t x, int16_t y, int16_t w, int16_t h,
                   const char *label, uint16_t fill) {
  tft.fillRoundRect(x, y, w, h, 8, fill);
  tft.drawRoundRect(x, y, w, h, 8, C_MUTED);
  tft.setTextColor(C_TEXT, fill); tft.setTextDatum(MC_DATUM); tft.setTextSize(1);
  tft.drawString(label, x + w / 2, y + h / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

void setBacklight() {
#if CONFIG_BACKLIGHT_PIN >= 0
  const uint8_t brightness = theme ? (lowPowerMode ? 24 : 55) : (lowPowerMode ? 90 : CONFIG_BACKLIGHT_BRIGHTNESS);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(CONFIG_BACKLIGHT_PIN, 5000, 8);
  ledcWrite(CONFIG_BACKLIGHT_PIN, brightness);
#else
  ledcSetup(0, 5000, 8);
  ledcAttachPin(CONFIG_BACKLIGHT_PIN, 0);
  ledcWrite(0, brightness);
#endif
#endif
}

void setDisplayRotation(uint8_t rotation) {
  screenRotation=rotation;tft.setRotation(rotation);
}

void loadSettings() {
  preferences.begin("mapnav", false);
  imperialUnits = preferences.getBool("imperial", CONFIG_DEFAULT_IMPERIAL_UNITS);
  lowPowerMode = preferences.getBool("lowpower", CONFIG_DEFAULT_LOW_POWER);
  gloveControls = preferences.getBool("gloves", CONFIG_DEFAULT_GLOVE_CONTROLS);
  theme=min((uint8_t)2,preferences.getUChar("theme",0));
  utcOffsetMinutes=preferences.getShort("utcOffset",CONFIG_UTC_OFFSET_MINUTES);
  applyTheme();
  layers.contours = preferences.getBool("contours", layers.contours);
  layers.streetNames = preferences.getBool("streets", layers.streetNames);
  layers.trails = preferences.getBool("trails", layers.trails);
  layers.riverNames = preferences.getBool("rivers", layers.riverNames);
  layers.water = preferences.getBool("water", layers.water);
  layers.countyLines = preferences.getBool("county", layers.countyLines);
  layers.mountains = preferences.getBool("mountains", layers.mountains);
  layers.summits = preferences.getBool("summits", layers.summits);
  layers.parks = preferences.getBool("parks", layers.parks);
  layers.railways = preferences.getBool("railways", layers.railways);
  layers.buildings = preferences.getBool("buildings", layers.buildings);
  layers.hazards = preferences.getBool("hazards", layers.hazards);
  const uint8_t savedRotation = preferences.getUChar("rotation", CONFIG_SCREEN_ROTATION);
  screenRotation = savedRotation <= 3 ? savedRotation : CONFIG_SCREEN_ROTATION;
}

void saveSettings() {
  preferences.putBool("imperial", imperialUnits);
  preferences.putBool("lowpower", lowPowerMode);
  preferences.putBool("gloves", gloveControls);
  preferences.putUChar("theme",theme);
  preferences.putShort("utcOffset",utcOffsetMinutes);
  preferences.putBool("contours", layers.contours);
  preferences.putBool("streets", layers.streetNames);
  preferences.putBool("trails", layers.trails);
  preferences.putBool("rivers", layers.riverNames);
  preferences.putBool("water", layers.water);
  preferences.putBool("county", layers.countyLines);
  preferences.putBool("mountains", layers.mountains);
  preferences.putBool("summits", layers.summits);
  preferences.putBool("parks", layers.parks);
  preferences.putBool("railways", layers.railways);
  preferences.putBool("buildings", layers.buildings);
  preferences.putBool("hazards", layers.hazards);
  preferences.putUChar("rotation", screenRotation);
}

struct CompassSettings {
  uint32_t magic = 0x43414C31UL;
  float offsetX = 0, offsetY = 0, scaleX = 1, scaleY = 1;
  uint8_t rotation = CONFIG_SCREEN_ROTATION, reserved[3]{};
  uint32_t checksum = 0;
};
static_assert(sizeof(CompassSettings)==28,"Compass calibration record layout changed");
uint32_t compassChecksum(const CompassSettings &record) {
  const auto *bytes=reinterpret_cast<const uint8_t *>(&record);
  uint32_t hash=2166136261UL;
  for(size_t i=0;i<sizeof(record)-sizeof(record.checksum);++i){hash^=bytes[i];hash*=16777619UL;}
  return hash;
}
void loadCompass() {
  CompassSettings record{};
  bool saved=preferences.getBytesLength("compassCal")==sizeof(record)&&
    preferences.getBytes("compassCal",&record,sizeof(record))==sizeof(record)&&
    record.magic==0x43414C31UL&&record.rotation<=3&&record.checksum==compassChecksum(record)&&
    isfinite(record.offsetX)&&isfinite(record.offsetY)&&isfinite(record.scaleX)&&isfinite(record.scaleY)&&
    fabsf(record.offsetX)<=32768&&fabsf(record.offsetY)<=32768&&
    fabsf(record.scaleX)>0.000001f&&fabsf(record.scaleY)>0.000001f;
  compassBaseRotation=saved?record.rotation:CONFIG_SCREEN_ROTATION;
  Backcountry::beginCompass(CONFIG_COMPASS_SDA_PIN,CONFIG_COMPASS_SCL_PIN,
    CONFIG_COMPASS_DECLINATION_DEG,saved?record.offsetX:CONFIG_COMPASS_OFFSET_X,
    saved?record.offsetY:CONFIG_COMPASS_OFFSET_Y,saved?record.scaleX:CONFIG_COMPASS_SCALE_X,
    saved?record.scaleY:CONFIG_COMPASS_SCALE_Y,saved||CONFIG_COMPASS_CALIBRATED);
}
void saveCompassCalibration() {
  if(!Backcountry::finishCompassCalibration()){showNotice(Backcountry::compassCalibrationMessage());return;}
  const auto calibration=Backcountry::compassCalibration();
  CompassSettings record{};record.offsetX=calibration.offsetX;record.offsetY=calibration.offsetY;
  record.scaleX=calibration.scaleX;record.scaleY=calibration.scaleY;
  compassBaseRotation=screenRotation;record.rotation=screenRotation;record.checksum=compassChecksum(record);
  const bool saved=preferences.putBytes("compassCal",&record,sizeof(record))==sizeof(record);
  lastHeading=NAN;showNotice(saved?"Compass calibration saved":"Calibration active; could not persist");
}

void updateBattery() {
#if CONFIG_USB_POWER_DETECT_PIN >= 0
  if (millis() - lastUsbPowerSample >= 250UL) {
    const bool oldUsbPowerPresent = usbPowerPresent;
    const int usbLevel = digitalRead(CONFIG_USB_POWER_DETECT_PIN);
#if CONFIG_USB_POWER_ACTIVE_HIGH
    usbPowerPresent = usbLevel == HIGH;
#else
    usbPowerPresent = usbLevel == LOW;
#endif
    lastUsbPowerSample = millis();
    if (oldUsbPowerPresent != usbPowerPresent) screenDirty = true;
  }
#endif
#if CONFIG_CHARGE_DETECT_PIN >= 0
  const bool newCharging=digitalRead(CONFIG_CHARGE_DETECT_PIN)==(CONFIG_CHARGE_ACTIVE_HIGH?HIGH:LOW);
  if (newCharging!=charging) { charging=newCharging; screenDirty=true; }
#endif
#if CONFIG_BATTERY_ADC_PIN >= 0
  // The averaged reading is collected one sample per loop pass (about 2 ms apart)
  // so GPS parsing and touch polling never stall for the whole measurement.
  static uint8_t batterySamplesTaken = 0;
  static uint32_t batterySampleSum = 0;
  static uint32_t nextBatterySampleAt = 0;
  const uint32_t now = millis();
  if (batterySamplesTaken == 0) {
    if (uint32_t(now - lastBatterySample) < 10000UL) return;
    batterySampleSum = 0;
  } else if (int32_t(now - nextBatterySampleAt) < 0) {
    return;
  }
  batterySampleSum += analogReadMilliVolts(CONFIG_BATTERY_ADC_PIN);
  nextBatterySampleAt = now + 2UL;
  if (++batterySamplesTaken < CONFIG_BATTERY_SAMPLES) return;
  batterySamplesTaken = 0;
  const float adc = batterySampleSum / (float)CONFIG_BATTERY_SAMPLES;
  batteryVoltage = adc * 0.001f * CONFIG_BATTERY_DIVIDER_RATIO;
  const float oldBatteryPercent = batteryPercent;
  if (batteryVoltage >= 2.0f && batteryVoltage <= 5.2f) {
    // Approximate Li-ion discharge curve. Treat this as a coarse estimate.
    const float pointsV[] = {CONFIG_BATTERY_EMPTY_V, 3.50f, 3.65f, 3.75f, 3.85f, 4.00f, 4.10f, CONFIG_BATTERY_FULL_V};
    const float pointsP[] = {0, 8, 18, 35, 55, 78, 92, 100};
    batteryPercent = 0;
    if (batteryVoltage >= pointsV[7]) batteryPercent = 100;
    else {
      for (uint8_t i = 1; i < 8; ++i) {
        if (batteryVoltage <= pointsV[i]) {
          const float t = (batteryVoltage - pointsV[i - 1]) / (pointsV[i] - pointsV[i - 1]);
          batteryPercent = pointsP[i - 1] + t * (pointsP[i] - pointsP[i - 1]);
          break;
        }
      }
    }
    batteryPercent=constrain(batteryPercent,0.0f,100.0f);
  } else batteryPercent = -1;
  lastBatterySample = millis();
  if ((oldBatteryPercent < 0) != (batteryPercent < 0) ||
      ((oldBatteryPercent>=0 && oldBatteryPercent<=CONFIG_LOW_BATTERY_PERCENT) !=
       (batteryPercent>=0 && batteryPercent<=CONFIG_LOW_BATTERY_PERCENT)) ||
      (!usbPowerPresent && batteryPercent >= 0 && fabsf(lastBatteryDrawn - batteryPercent) >= 3.0f)) screenDirty = true;
#endif
}

uint16_t touchTargetSize() { return gloveControls ? 62 : 42; }

void hamburgerButton() {
  const int16_t height=gloveControls?44:26,center=8+height/2;
  tft.fillRoundRect(8, 8, 34, height, 7, C_CARD);
  tft.drawRoundRect(8, 8, 34, height, 7, C_MUTED);
  for (int16_t y = center-5; y <= center+5; y += 5) tft.drawFastHLine(17, y, 16, C_TEXT);
}

void locationButton(int16_t x, int16_t y, int16_t size = 44, int16_t height = 38) {
  tft.fillRoundRect(x, y, size, height, 10, C_CARD);
  tft.drawRoundRect(x, y, size, height, 10, C_MUTED);
  const int16_t cx = x + size / 2, cy = y + height / 2;
  const int16_t arm = size > 50 ? 13 : 9;
  const int16_t tail = height > 50 ? 15 : 11;
  // A simple iOS-style navigation arrow, drawn rather than relying on a font glyph.
  if(following){
    tft.fillTriangle(cx, cy - tail, cx - arm, cy + tail, cx, cy + tail / 2, C_BLUE);
    tft.fillTriangle(cx, cy - tail, cx, cy + tail / 2, cx + arm, cy + tail, C_BLUE);
  }
  tft.drawTriangle(cx, cy - tail, cx - arm, cy + tail, cx + arm, cy + tail, C_TEXT);
}

float destinationDistanceMeters() {
  if (!destination.active || !gpsHasFix) return 0;
  return NavigationData::distanceMeters(lastGpsPoint,destination.point);
}

void formatDistance(float meters, char *buffer, size_t length) {
  if (imperialUnits) {
    if (meters >= 804.67f) snprintf(buffer, length, "%.1f mi", meters / 1609.34f);
    else snprintf(buffer, length, "%d ft", (int)lroundf(meters * 3.28084f));
  } else if (meters >= 1000.0f) {
    snprintf(buffer, length, "%.1f km", meters / 1000.0f);
  } else {
    snprintf(buffer, length, "%d m", (int)lroundf(meters));
  }
}

void drawDestination() {
  if (!destination.active) return;
  int16_t x, y;
  project(destination.point, view, x, y);
  tft.drawLine(screenWidth() / 2, screenHeight() / 2, x, y, C_BLUE);
  tft.fillCircle(x, y, 7, C_BLUE); tft.fillCircle(x, y, 3, C_CARD);
  const int16_t yPanel = screenHeight() - 49;
  const int16_t panelWidth = screenWidth() - 130;
  tft.fillRoundRect(12, yPanel, panelWidth, 38, 8, C_CARD);
  char message[55];
  const float meters = destinationDistanceMeters();
  if (gpsHasFix) {
    char distance[16]; formatDistance(meters, distance, sizeof(distance));
    snprintf(message, sizeof(message), "%s - %s", destination.name, distance);
  }
  else snprintf(message, sizeof(message), "%s", destination.name);
  tft.setTextColor(C_TEXT, C_CARD); tft.drawString(message, 22, yPanel + 11, 2);
}

void drawBlueDot() {
  if (!gpsHasFix) return;
  int16_t x, y; project(lastGpsPoint, view, x, y);
  // Decorative location halo: NMEA HDOP is not an accuracy radius in metres.
  tft.drawCircle(x, y, 10, C_BLUE);
  tft.fillCircle(x, y, 8, C_CARD);
  tft.fillCircle(x, y, 6, C_BLUE);
  tft.drawCircle(x, y, 7, C_CARD);
}

void drawScale() {
  const float desiredMeters = view.metersPerPixel * 85.0f;
  const float choices[] = {10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000};
  float meters = choices[0];
  if (imperialUnits) {
    const float desiredFeet = desiredMeters * 3.28084f;
    for (float feet : choices) if (feet <= desiredFeet) meters = feet / 3.28084f;
  } else {
    for (float candidate : choices) if (candidate <= desiredMeters) meters = candidate;
  }
  const int16_t pixels = (int16_t)(meters / view.metersPerPixel);
  const int16_t x = 18, y = screenHeight() - 66;
  // Endpoints start at the bar, making the scale read as |_____________|.
  tft.drawFastVLine(x, y-6, 7, C_TEXT); tft.drawFastHLine(x, y, pixels, C_TEXT);
  tft.drawFastVLine(x + pixels, y-6, 7, C_TEXT);
  char label[16];
  formatDistance(meters, label, sizeof(label));
  tft.setTextColor(C_TEXT, C_BG); tft.drawString(label, x, y - 17, 2);
}

bool drawOriginalRouteSegment(const GeoPoint &start,const GeoPoint &end,void *) {
  const GeoPoint line[]={start,end};drawGeoPath(line,2,C_BLUE,3);return true;
}
void drawRouteAndBreadcrumbs() {
  if (routeLoaded) {
    const GeoPoint northwest=MapInteraction::pointAtScreen(view,-5,-5,screenWidth(),screenHeight());
    const GeoPoint southeast=MapInteraction::pointAtScreen(view,screenWidth()+5,screenHeight()+5,screenWidth(),screenHeight());
    const int32_t west=northwest.lonE6<=southeast.lonE6?northwest.lonE6:-180000000L;
    const int32_t east=northwest.lonE6<=southeast.lonE6?southeast.lonE6:180000000L;
    if(!navigation.visitRouteSegments(southeast.latE6,west,northwest.latE6,east,drawOriginalRouteSegment,nullptr)){
      routeLoaded=false;routeFollowing=false;offRouteAlert=false;showNotice("Route data unavailable - reload GPX");
    }
  }
  for (uint16_t i=1;i<navigation.breadcrumbCount;++i) {
    if (navigation.breadcrumbs[i].breakBefore) continue;
    GeoPoint line[]={navigation.breadcrumbs[i-1].point,navigation.breadcrumbs[i].point};
    const bool guided=navigation.backtrackActive&&
      navigation.breadcrumbs[i-1].cumulativeMeters>=navigation.backtrackSegmentStartDistance()&&
      navigation.breadcrumbs[i].cumulativeMeters>navigation.backtrackSegmentStartDistance();
    drawGeoPath(line,2,guided?C_MAJOR_ROAD:C_TRAIL,1);
  }
  if(navigation.backtrackActive){
    int16_t x,y;project(navigation.backtrackTarget(),view,x,y);
    tft.fillCircle(x,y,7,C_MAJOR_ROAD);tft.drawCircle(x,y,8,C_CARD);
  }
}
void drawTrailGuidance() {
  char text[80]{};
  if (navigation.backtrackActive && gpsHasFix) {
    char d[20]; formatDistance(navigation.backtrackRemaining(lastGpsPoint),d,sizeof(d));
    snprintf(text,sizeof(text),"Backtrack: %s to %s",d,navigation.backtrackSegmentOnly()?"gap":"start");
  } else if (routeFollowing && routeLoaded && gpsHasFix) {
    const auto &route=routePosition;
    if (!route.valid) return;
    char d[20],off[20]; formatDistance(route.remainingMeters,d,sizeof(d));
    formatDistance(route.offRouteMeters,off,sizeof(off));
    snprintf(text,sizeof(text),offRouteAlert?"OFF ROUTE %s | %s left":"Route: %s left | %s away",
             offRouteAlert?off:d,offRouteAlert?d:off);
  } else if (gpsPositionRejected) {
    snprintf(text,sizeof(text),"GPS CHECK - guidance paused");
  } else if (hasAcceptedGpsPoint && !gpsHasFix) {
    snprintf(text,sizeof(text),"GPS STALE - last location is not live");
  } else if (!usbPowerPresent && batteryPercent>=0 && batteryPercent<=CONFIG_LOW_BATTERY_PERCENT) {
    snprintf(text,sizeof(text),"LOW BATTERY - %.0f%% estimated",batteryPercent);
  }
  if (!text[0]) return;
  const int16_t y=gloveControls?58:42;
  tft.fillRoundRect(8,y,screenWidth()-16,28,7,C_CARD);
  tft.setTextColor(offRouteAlert||!gpsHasFix?C_ALERT:C_TEXT,C_CARD);
  tft.drawCentreString(text,screenWidth()/2,y+7,2);
  if(navigation.backtrackActive&&gpsHasFix){
    float h=0;const bool relative=navigationHeading(h);
    const float b=NavigationData::bearingDegrees(lastGpsPoint,navigation.backtrackTarget());
    headingArrow(screenWidth()-24,y+14,10,relative?Backcountry::relativeBearing(b,h):b,C_MAJOR_ROAD);
  }
}
void drawSavedWaypoints() {
  for (uint16_t i=0;i<navigation.waypointCount;++i) {
    const auto &w=navigation.waypoints[i];
    int16_t x,y; project(w.point,view,x,y);
    if (x<0||x>=screenWidth()||y<36||y>=screenHeight()) continue;
    const uint16_t color=w.type==NavigationData::WaypointType::Hazard?C_ALERT:C_BLUE;
    tft.fillCircle(x,y,5,color); tft.drawCircle(x,y,6,C_CARD);
  }
  if (navigation.homeValid) {
    int16_t x,y; project(navigation.home.point,view,x,y);
    tft.drawTriangle(x,y-8,x-8,y+2,x+8,y+2,C_MAJOR_ROAD);
    tft.drawRect(x-5,y+2,10,8,C_MAJOR_ROAD);
  }
}
const uint8_t kMenuCount=13;
const char *menuLabel(uint8_t index) {
  static const char *labels[]={"Layers & settings","Follow GPX route","Backtrack","Mark / waypoints",
    "Save map bookmark","Open bookmarks","Coordinates","Elevation / profile","Compass","GPS / battery",
    "Daylight / weather","Emergency / home","New hike (archive track)"};
  if (index==1 && routeFollowing) return "Pause GPX route";
  if (index==2 && navigation.backtrackActive) return "Stop backtrack";
  return labels[index];
}
void drawSidebar() {
  const int16_t w=min((int16_t)272,(int16_t)(screenWidth()-30));
  tft.fillRect(0,0,w,screenHeight(),C_CARD);
  tft.setTextColor(C_TEXT,C_CARD); tft.drawString("Map Navigator",12,14,4);
  const uint8_t count=listPageSize();
  for(uint8_t row=0;row<count && menuOffset+row<kMenuCount;++row) {
    const int16_t y=50+row*listRowHeight();
    roundedButton(8,y,w-16,listRowHeight()-4,menuLabel(menuOffset+row),C_BG);
  }
  roundedButton(8,screenHeight()-48,72,40,"Prev");
  roundedButton(w-80,screenHeight()-48,72,40,"Next");
  tft.setTextColor(C_MUTED,C_CARD);tft.drawCentreString("Tap outside",w/2,screenHeight()-34,2);
}
void renderMap() {
  tft.fillScreen(C_BG);
  static RenderContext context{};context.display=&tft;context.view=&view;context.labelCount=0;
  const bool validMap=sdReady&&maps.visitVisible(view,layers,drawFeature,&context,screenWidth(),screenHeight(),zoomLevel(view));
  tft.setTextColor(C_TEXT);tft.setTextSize(1);
  for(uint8_t i=0;i<context.labelCount;++i){const auto &l=context.labels[i];tft.drawString(l.text,l.x,l.y,2);}
  drawRouteAndBreadcrumbs(); drawSavedWaypoints(); drawDestination(); drawBlueDot(); drawScale();
  hamburgerButton(); roundedButton(48,8,isPortrait()?80:112,gloveControls?44:26,"Search");
  drawTrailGuidance();
  const int16_t size=touchTargetSize(),x=screenWidth()-size-8;
  const int16_t y=screenHeight()-(gloveControls?196:158);
  roundedButton(x,y,size,gloveControls?58:38,"+");
  roundedButton(x,y+(gloveControls?64:42),size,gloveControls?58:38,"-");
  locationButton(x-(gloveControls?70:54),y+(gloveControls?64:42),size,gloveControls?58:38);
  roundedButton(screenWidth()-96,screenHeight()-(gloveControls?60:44),88,gloveControls?56:40,"SOS",C_CARD);
  if(!validMap) {
    tft.setTextColor(C_ALERT,C_BG);
    tft.drawCentreString(sdReady?(maps.hasCurrent()?"Map missing or invalid":"No map coverage here"):"No SD card",screenWidth()/2,screenHeight()/2,2);
  }
  if(notice[0] && (int32_t)(noticeUntil-millis())>0) {
    const int16_t noticeY=gloveControls?92:76;
    tft.fillRoundRect(8,noticeY,screenWidth()-16,28,6,C_CARD);
    tft.setTextColor(C_TEXT,C_CARD);tft.drawCentreString(notice,screenWidth()/2,noticeY+7,2);
  }
  if(sidebarOpen) drawSidebar();
}
struct SettingLine {const char *label; bool LayerSettings::*field;};
constexpr SettingLine kSettings[]={
  {"Contour lines",&LayerSettings::contours},{"Street names",&LayerSettings::streetNames},
  {"Trails",&LayerSettings::trails},{"River names",&LayerSettings::riverNames},
  {"Bodies of water",&LayerSettings::water},{"County / boundaries",&LayerSettings::countyLines},
  {"Mountains",&LayerSettings::mountains},{"Summits",&LayerSettings::summits},
  {"Parks",&LayerSettings::parks},{"Railways",&LayerSettings::railways},
  {"Buildings",&LayerSettings::buildings},{"Terrain hazards",&LayerSettings::hazards}
};
constexpr uint8_t kLayerCount=sizeof(kSettings)/sizeof(kSettings[0]);
constexpr uint8_t kSettingCount=kLayerCount+7;
void renderSettings() {
  pageHeader("Layers & settings");
  for(uint8_t row=0;row<listPageSize() && settingsOffset+row<kSettingCount;++row) {
    const uint8_t i=settingsOffset+row;
    char label[70];
    if(i<kLayerCount) snprintf(label,sizeof(label),"%s: %s",kSettings[i].label,
                                           layers.*(kSettings[i].field)?"On":"Off");
    else switch(i-kLayerCount) {
      case 0: snprintf(label,sizeof(label),"Orientation: %s",isPortrait()?"Portrait":"Landscape");break;
      case 1: snprintf(label,sizeof(label),"Units: %s",imperialUnits?"Imperial":"Metric");break;
      case 2: snprintf(label,sizeof(label),"Low power: %s",lowPowerMode?"On":"Off");break;
      case 3: snprintf(label,sizeof(label),"Glove controls: %s",gloveControls?"On":"Off");break;
      case 4: snprintf(label,sizeof(label),"Theme: %s",theme==0?"Light":theme==1?"Night":"Red");break;
      case 5: snprintf(label,sizeof(label),"Local time: UTC%+.1f",utcOffsetMinutes/60.0f);break;
      default: snprintf(label,sizeof(label),"Track recording: %s",trackRecording?"On":"Off");break;
    }
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,label);
  }
  listPager(settingsOffset,kSettingCount);
}
void renderBookmarks() {
  pageHeader("Map bookmarks");
  for(uint8_t row=0;row<listPageSize() && listOffset+row<bookmarkCount;++row)
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,bookmarks[listOffset+row].name);
  if(!bookmarkCount) {tft.setTextColor(C_MUTED,C_BG);tft.drawString("Save a bookmark from the menu.",12,64,2);}
  listPager(listOffset,bookmarkCount);
}
void renderMark() {
  pageHeader(markNeedsFix?"Save GPS waypoint":"Save map pin");
  static const char *labels[]={"Camp","Trailhead","Water","Vehicle","Hazard","Custom name","Set home here","Saved waypoints"};
  for(uint8_t row=0;row<listPageSize() && listOffset+row<8;++row)
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,labels[listOffset+row]);
  listPager(listOffset,8);
}
void renderWaypoints() {
  pageHeader("Saved waypoints");
  for(uint8_t row=0;row<listPageSize() && listOffset+row<navigation.waypointCount;++row) {
    const auto &w=navigation.waypoints[listOffset+row];
    char label[70];snprintf(label,sizeof(label),"%s: %.30s",NavigationData::waypointTypeLabel(w.type),w.label);
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,label);
  }
  listPager(listOffset,navigation.waypointCount);
}
void renderCoordinates() {
  pageHeader("Coordinates");
  const GeoPoint p=displayedPosition();
  char text[80],utm[64],mgrs[64];
  snprintf(text,sizeof(text),"%.6f, %.6f",p.latE6/1000000.0,p.lonE6/1000000.0);
  tft.setTextColor(C_TEXT,C_BG);tft.drawString(text,12,62,isPortrait()?2:4);
  Backcountry::formatCoordinates(p,utm,sizeof(utm),mgrs,sizeof(mgrs));
  tft.drawString("WGS84 / latitude, longitude",12,96,2);
  tft.drawString(utm,12,130,2);tft.drawString(mgrs,12,164,2);
  tft.setTextColor(gpsHasFix?C_GOOD:C_ALERT,C_BG);
  tft.drawString(gpsHasFix?"Live GPS fix":hasAcceptedGpsPoint?"LAST FIX - stale":"Map center - no GPS fix",12,198,2);
  roundedButton(10,screenHeight()-100,screenWidth()-20,42,"Export coordinates to SD / USB");
  roundedButton(10,screenHeight()-50,screenWidth()-20,42,"Mark this location");
}
void populateRouteElevation() {
  if(!routeLoaded || navigation.routeHasElevation || !sdReady) return;
  bool any=false;float lo=1.0e9f,hi=-1.0e9f,anchor=NAN,up=0,down=0;
  for(uint16_t i=0;i<navigation.routeCount;++i) {
    auto &r=navigation.route[i];float altitude;
    if(Backcountry::sampleElevation(SD,r.point.latE6/1000000.0,r.point.lonE6/1000000.0,altitude,CONFIG_ELEVATION_DIR)) {
      r.altitudeMeters=altitude;any=true;lo=min(lo,altitude);hi=max(hi,altitude);
      if(r.breakBefore||!isfinite(anchor))anchor=altitude;
      const float change=altitude-anchor;
      if(fabsf(change)>=CONFIG_ALTITUDE_CHANGE_METERS){if(change>0)up+=change;else down-=change;anchor=altitude;}
    }else{
      anchor=NAN;
    }
  }
  if(any){navigation.routeHasElevation=true;navigation.routeMinAltitude=lo;navigation.routeMaxAltitude=hi;
    navigation.routeAscentMeters=up;navigation.routeDescentMeters=down;sampledRouteElevation=true;}
}
void renderElevation() {
  pageHeader("Elevation / profile");
  char text[48];formatAltitude(currentAltitude,text,sizeof(text));
  detailLine(54,!gpsHasFix?"Altitude at last fix":terrainAltitude?"Terrain altitude":"GPS altitude",text);
  char up[20],down[20];formatAltitude(navigation.trackAscentMeters,up,sizeof(up));formatAltitude(navigation.trackDescentMeters,down,sizeof(down));
  snprintf(text,sizeof(text),"+%s / -%s",up,down);detailLine(86,"Recorded ascent / descent",text);
  if(contourInterval>0) formatAltitude(contourInterval,text,sizeof(text));else snprintf(text,sizeof(text),"Not supplied");
  detailLine(118,"Contour interval",text);
  formatAltitude(navigation.routeAscentMeters,up,sizeof(up));formatAltitude(navigation.routeDescentMeters,down,sizeof(down));
  snprintf(text,sizeof(text),"+%s / -%s",up,down);
  if(navigation.routeHasElevation)detailLine(144,sampledRouteElevation?"Route sampled gain/loss":"GPX gain / loss",text);
  if(!navigation.routeHasElevation) {
    tft.setTextColor(C_MUTED,C_BG);tft.drawString("Profile needs GPX <ele> or SRTM .hgt",12,166,2);
    tft.drawString("Put .hgt files in /elevation on SD.",12,198,2);return;
  }
  const int16_t left=18,top=176,bottom=screenHeight()-48,w=screenWidth()-36;
  const float range=max(1.0f,navigation.routeMaxAltitude-navigation.routeMinAltitude);
  tft.drawRect(left,top,w,bottom-top,C_MUTED);
  int16_t oldX=0,oldY=0;bool previous=false;
  for(uint16_t i=0;i<navigation.routeCount;++i) {
    const auto &r=navigation.route[i];
    if(!isfinite(r.altitudeMeters)){previous=false;continue;}
    const int16_t x=left+1+(w-3)*r.cumulativeMeters/max(1.0f,navigation.routeDistanceMeters);
    const int16_t y=bottom-2-(bottom-top-4)*(r.altitudeMeters-navigation.routeMinAltitude)/range;
    if(previous && !r.breakBefore)tft.drawLine(oldX,oldY,x,y,C_BLUE);
    oldX=x;oldY=y;previous=true;
  }
  char d[20];formatDistance(navigation.routeDistanceMeters,d,sizeof(d));
  tft.setTextColor(C_TEXT,C_BG);tft.drawString(d,left,bottom+10,2);
  if(gpsHasFix&&routeFollowing){const auto &p=routePosition;
    if(p.valid){const int16_t x=left+w*p.traveledMeters/max(1.0f,navigation.routeDistanceMeters);tft.drawFastVLine(x,top,bottom-top,C_MAJOR_ROAD);}}
}
void renderCompass() {
  pageHeader("Compass");
  const auto calibration=Backcountry::compassCalibration();
  if(calibration.active){
    tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString("Keep device level",screenWidth()/2,58,4);
    tft.drawCentreString("Slowly rotate a complete circle",screenWidth()/2,98,2);
    tft.drawCentreString("away from metal and magnets",screenWidth()/2,124,2);
    char text[80];snprintf(text,sizeof(text),"Fresh samples: %lu",(unsigned long)calibration.samples);
    detailLine(162,"Capture",text);
    snprintf(text,sizeof(text),"X %d / Y %d",calibration.maxX-calibration.minX,calibration.maxY-calibration.minY);
    detailLine(194,"Field range",text);
    tft.setTextColor(calibration.ready?C_GOOD:C_MUTED,C_BG);
    tft.drawCentreString(calibration.ready?"Full circle captured - ready to save":"Continue turning slowly",screenWidth()/2,228,2);
    roundedButton(10,screenHeight()-56,(screenWidth()-30)/2,48,"Cancel");
    roundedButton(20+(screenWidth()-30)/2,screenHeight()-56,(screenWidth()-30)/2,48,
                  calibration.ready?"Save":"Not ready",calibration.ready?C_CARD:C_BG);
    return;
  }
  float heading;const bool valid=navigationHeading(heading);
  char text[60];
  snprintf(text,sizeof(text),valid?"Heading %.0f degrees":"Heading unavailable",valid?heading:0);
  tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString(text,screenWidth()/2,58,4);
  const int16_t cy=screenHeight()/2+14;
  tft.drawCircle(screenWidth()/2,cy,58,C_MUTED);
  tft.drawCentreString("N",screenWidth()/2,cy-80,4);
  if(valid)headingArrow(screenWidth()/2,cy,50,heading,C_BLUE);
  tft.setTextColor(C_MUTED,C_BG);
  tft.drawCentreString(valid?(magneticHeading?Backcountry::compassName():"GPS course - moving only"):"Add / calibrate a level magnetometer",screenWidth()/2,screenHeight()-82,2);
  roundedButton(10,screenHeight()-56,screenWidth()-20,48,"Calibrate compass");
}
void renderEmergency() {
  pageHeader("Emergency / home");
  char text[90];const GeoPoint p=displayedPosition();
  snprintf(text,sizeof(text),"%.6f, %.6f",p.latE6/1000000.0,p.lonE6/1000000.0);
  tft.setTextColor(C_ALERT,C_BG);tft.drawCentreString(text,screenWidth()/2,54,isPortrait()?2:4);
  if(batteryPercent>=0)snprintf(text,sizeof(text),"%s | %.2fV | %.0f%%",usbPowerPresent?"USB":"Battery",batteryVoltage,batteryPercent);
  else snprintf(text,sizeof(text),"%s | Battery estimate unavailable",usbPowerPresent?"USB":"Power");
  tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString(text,screenWidth()/2,92,2);
  if(hasAcceptedGpsPoint)snprintf(text,sizeof(text),"%s - trusted age %lu sec",gpsPositionRejected?"CHECK":gpsHasFix?"LIVE":"STALE",(unsigned long)(gpsNavigation.age()/1000));
  else snprintf(text,sizeof(text),"No GPS fix - coordinates are map center");
  tft.setTextColor(gpsHasFix?C_GOOD:C_ALERT,C_BG);tft.drawCentreString(text,screenWidth()/2,118,2);
  if(navigation.homeValid && hasAcceptedGpsPoint) {
    char distance[24];formatDistance(distanceMeters(p,navigation.home.point),distance,sizeof(distance));
    const float bearing=NavigationData::bearingDegrees(p,navigation.home.point);
    float heading=0;const bool relative=navigationHeading(heading);
    headingArrow(screenWidth()/2,screenHeight()/2+36,46,
                 relative?Backcountry::relativeBearing(bearing,heading):bearing,C_MAJOR_ROAD);
    snprintf(text,sizeof(text),"%s %s | %.0f deg %s",gpsHasFix?"Home":"Last fix to home",distance,bearing,relative?"relative arrow":"north-up arrow");
    tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString(text,screenWidth()/2,screenHeight()-72,2);
  } else {tft.setTextColor(C_MUTED,C_BG);tft.drawCentreString("Save home or acquire GPS for an arrow",screenWidth()/2,174,2);}
  roundedButton(10,screenHeight()-50,screenWidth()-20,42,"Set home at this GPS location");
}
void renderHealth() {
  pageHeader("GPS / battery");
  char text[70];
  snprintf(text,sizeof(text),"%s / %lu",gpsProtocolName(),(unsigned long)gpsBaud);detailLine(50,"Receiver",text);
  const int satellites=gpsNavigation.satellites();
  const float hdop=gpsNavigation.binarySource()?gpsNavigation.pdop():gpsNavigation.hdop();
  snprintf(text,sizeof(text),satellites>=0?"%d":"Unavailable",satellites);detailLine(78,"Satellites used",text);
  snprintf(text,sizeof(text),isfinite(hdop)?"%.1f (dilution)":"Unavailable",hdop);detailLine(106,gpsNavigation.binarySource()?"PDOP":"HDOP",text);
  if(hasAcceptedGpsPoint)snprintf(text,sizeof(text),"%lus / %s / %lu rejected",(unsigned long)(gpsNavigation.age()/1000),gpsPositionRejected?"CHECK":gpsHasFix?"live":"STALE",(unsigned long)gpsNavigation.rejectedCount());else snprintf(text,sizeof(text),"No fix");
  detailLine(134,"Fix age",text,gpsHasFix?C_GOOD:C_ALERT);
  if(batteryPercent>=0)snprintf(text,sizeof(text),"%.2f V / %.0f%% estimate",batteryVoltage,batteryPercent);
  else snprintf(text,sizeof(text),"Unavailable");
  detailLine(162,"Battery",text,batteryPercent>=0&&batteryPercent<=CONFIG_LOW_BATTERY_PERCENT?C_ALERT:C_TEXT);
#if CONFIG_USB_POWER_DETECT_PIN >= 0
  snprintf(text,sizeof(text),"%s",usbPowerPresent?"USB connected":"Battery supply");
#else
  snprintf(text,sizeof(text),"USB sense not wired");
#endif
  detailLine(190,"Power source",text);
#if CONFIG_CHARGE_DETECT_PIN >= 0
  snprintf(text,sizeof(text),"%s",charging?"Charging":"Not charging");
#else
  snprintf(text,sizeof(text),"Charge sense not wired");
#endif
  detailLine(218,"Charging state",text);
  detailLine(246,"Compass",Backcountry::compassName());
  detailLine(274,"Touch",capacitiveTouch.healthy()?"FT6336U / ready":"I2C unavailable",
             capacitiveTouch.healthy()?C_GOOD:C_ALERT);
}
void formatClock(float utcMinutes,char *text,size_t size) {
  int local=((int)lroundf(utcMinutes)+utcOffsetMinutes)%1440;
  if(local<0)local+=1440;
  snprintf(text,size,"%02d:%02d",local/60,local%60);
}
void localDate(const GpsNavigation::Utc &utc,int &year,int &month,int &day) {
  year=utc.year;month=utc.month;day=utc.day;
  int minutes=utc.hour*60+utc.minute+utcOffsetMinutes;
  const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
  auto daysInMonth=[&](int m){return days[m-1]+(m==2&&(year%4==0&&(year%100!=0||year%400==0)));};
  if(minutes<0){if(--day==0){if(--month==0){month=12;--year;}day=daysInMonth(month);}}
  if(minutes>=1440){if(++day>daysInMonth(month)){day=1;if(++month==13){month=1;++year;}}}
}
void renderDaylight() {
  pageHeader("Daylight / weather");
  GpsNavigation::Utc utc;
  if(gpsHasFix&&gpsNavigation.utc(utc)) {
    int year,month,day;localDate(utc,year,month,day);
    float rise,set;char text[48];
    if(Backcountry::solarTimes(year,month,day,lastGpsPoint.latE6/1000000.0,lastGpsPoint.lonE6/1000000.0,rise,set)) {
      formatClock(rise,text,sizeof(text));detailLine(54,"Sunrise (local)",text);
      formatClock(set,text,sizeof(text));detailLine(86,"Sunset (local)",text);
    }else detailLine(54,"Sunrise / sunset","No event on this date");
    snprintf(text,sizeof(text),"%04d-%02d-%02d / UTC%+.1f",year,month,day,utcOffsetMinutes/60.0f);
    detailLine(118,"Date / timezone",text);
  }else{tft.setTextColor(C_MUTED,C_BG);tft.drawString("Waiting for GPS date and position",12,62,2);}
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("Saved weather note (no live forecast)",12,158,2);
  tft.setTextColor(C_TEXT,C_BG);
  for(uint8_t row=0;row<3;++row){
    char line[46]{};const size_t start=row*(isPortrait()?32:44);
    if(start<strlen(weatherNote))snprintf(line,sizeof(line),"%.*s",isPortrait()?32:44,weatherNote+start);
    tft.drawString(line,12,188+row*24,2);
  }
  roundedButton(10,screenHeight()-50,screenWidth()-20,42,"Edit weather note");
}
void renderEditor() {
  pageHeader(editTarget==EditTarget::Weather?"Weather note":editTarget==EditTarget::Search?"Search":"Name");
  tft.setTextColor(C_TEXT,C_BG);
  const size_t lineLength=isPortrait()?37:57, length=strlen(editText);
  const size_t start=length>lineLength*2?length-lineLength*2:0;
  if(!length)tft.drawString("Tap letters below",12,52,2);
  for(uint8_t row=0;row<2&&start+row*lineLength<length;++row){
    char line[60];snprintf(line,sizeof(line),"%.*s",(int)lineLength,editText+start+row*lineLength);
    tft.drawString(line,12,52+row*22,2);
  }
  const int16_t top=screenHeight()-216;
  if(gloveControls){
    const char *keys="1234567890QWERTYUIOPASDFGHJKLZXCVBNM.-/";
    const int16_t keyW=(screenWidth()-16)/6;
    for(uint8_t i=0;i<18;++i){const size_t k=editorKeyboardPage*18+i;if(k>=strlen(keys))break;
      char key[]={keys[k],0};roundedButton(8+(i%6)*keyW,top+(i/6)*50,keyW-4,46,key);
    }
    const int16_t w=(screenWidth()-40)/4;
    roundedButton(8,screenHeight()-58,w,50,"Space");
    roundedButton(16+w,screenHeight()-58,w,50,"Del");
    roundedButton(24+2*w,screenHeight()-58,w,50,"More");
    roundedButton(32+3*w,screenHeight()-58,w,50,editTarget==EditTarget::Search?"Find":"Save");
    return;
  }
  const char *rows[]={"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM"};
  for(uint8_t row=0;row<4;++row){
    const uint8_t n=strlen(rows[row]);const int16_t keyW=(screenWidth()-16)/n;
    for(uint8_t i=0;i<n;++i){char key[]={rows[row][i],0};roundedButton(8+i*keyW,top+row*38,keyW-3,34,key);}
  }
  roundedButton(8,screenHeight()-58,72,50,"Space");
  roundedButton(86,screenHeight()-58,72,50,"Delete");
  roundedButton(screenWidth()-96,screenHeight()-58,88,50,editTarget==EditTarget::Search?"Search":"Save");
}

void refreshSearch() {
  const GeoPoint near=following&&gpsHasFix?lastGpsPoint:view.center;
  searchCount = sdReady ? search.find(searchQuery, searchResults, CONFIG_MAX_SEARCH_RESULTS,&near) : 0;
  if(sdReady&&search.readFailed())showNotice("Search SD read failed - check card");
  listOffset=0;
}

void renderSearch() {
  pageHeader("Search");
  const char *categories[]={"Water","Camp","Trailhead","Parking","Summit","Shelter"};
  const uint16_t total=searchQuery[0]?searchCount:6;
  roundedButton(10,48,screenWidth()-20,44,searchQuery[0]?searchQuery:"Enter a place / feature name");
  const uint8_t rows=(screenHeight()-152)/listRowHeight();
  for(uint8_t row=0;row<rows&&listOffset+row<total;++row){
    const uint8_t i=listOffset+row;const int16_t y=100+row*listRowHeight();
    roundedButton(10,y,screenWidth()-20,listRowHeight()-4,searchQuery[0]?"":categories[i]);
    if(searchQuery[0]){
      char distance[20];formatDistance(searchResults[i].distanceMeters,distance,sizeof(distance));
      tft.setTextColor(C_TEXT,C_CARD);char label[40];
      snprintf(label,sizeof(label),"%.*s",isPortrait()?22:34,searchResults[i].name);
      tft.drawString(label,20,y+6,2);tft.setTextColor(C_MUTED,C_CARD);
      tft.drawRightString(distance,screenWidth()-20,y+listRowHeight()-21,1);
    }
  }
  if(searchQuery[0]&&!searchCount){tft.setTextColor(C_MUTED,C_BG);tft.drawCentreString("No matching map features",screenWidth()/2,118,2);}
  roundedButton(10,screenHeight()-48,72,40,"Prev");
  roundedButton(screenWidth()/2-44,screenHeight()-48,88,40,"Clear");
  roundedButton(screenWidth()-82,screenHeight()-48,72,40,"Next");
}

void redraw() {
  screenDirty=false;
  switch(page){
    case Page::Map:renderMap();break;
    case Page::Settings:renderSettings();break;
    case Page::Search:renderSearch();break;
    case Page::Bookmarks:renderBookmarks();break;
    case Page::Mark:renderMark();break;
    case Page::Waypoints:renderWaypoints();break;
    case Page::Coordinates:renderCoordinates();break;
    case Page::Elevation:renderElevation();break;
    case Page::Compass:renderCompass();break;
    case Page::Emergency:renderEmergency();break;
    case Page::Health:renderHealth();break;
    case Page::Daylight:renderDaylight();break;
    case Page::Editor:renderEditor();break;
  }
  if(page!=Page::Map&&notice[0]&&(int32_t)(noticeUntil-millis())>0){
    tft.fillRoundRect(8,screenHeight()-102,screenWidth()-16,28,6,C_CARD);
    tft.setTextColor(C_TEXT,C_CARD);tft.drawCentreString(notice,screenWidth()/2,screenHeight()-95,2);
  }
  lastBatteryDrawn=batteryPercent;
}
bool logTrackPoint(const GeoPoint &point) {
#if CONFIG_ENABLE_TRACK_RECORDING
  if(!trackRecording||!sdReady||navigation.backtrackActive||
     (lastTrackLog && millis()-lastTrackLog<10000UL))return true;
  if(navigation.breadcrumbCount&&distanceMeters(point,navigation.breadcrumbs[navigation.breadcrumbCount-1].point)>CONFIG_TRACK_GAP_METERS)trackBreakNext=true;
  if(navigation.appendBreadcrumb(point,gpsNavigation.utcTimeValue(),currentAltitude,trackBreakNext)){
    lastTrackLog=millis();trackBreakNext=false;
  }else{showNotice(navigation.lastError);return false;}
#endif
  return true;
}

void parseGpsByte(uint8_t byte) {
  const auto protocol=gpsStream.encode(byte);
  if(protocol!=GpsProtocol::Unknown)gpsProtocol=protocol;
}
void beginGps(uint32_t baud) {
  ubxReceiver.reset();
  gpsPort.end();
  gpsPort.setRxBufferSize(CONFIG_GPS_RX_BUFFER_BYTES);
  gpsPort.begin(baud, SERIAL_8N1, CONFIG_GPS_RX_PIN, -1);
  gpsBaud = baud;
}

void autoDetectGps() {
  // Discovery continues in updateGps without delaying startup or input. Repeat
  // until a checksummed protocol arrives, including receivers powered up late.
  beginGps(gpsBaudScanner.start(millis(),CONFIG_GPS_BAUD,
                               CONFIG_GPS_AUTO_DETECT!=0,CONFIG_GPS_DETECT_WINDOW_MS));
}

void loadRoute() {sampledRouteElevation=false;routeProgress=NAN;routePosition={};routeLoaded=sdReady&&navigation.loadRoute();}
void loadBreadcrumbs() {
  if(sdReady&&!navigation.loadBreadcrumbs()){
    trackRecording=false;showNotice(navigation.lastError);
  }else if(sdReady&&navigation.sourceBreadcrumbCount){
    // Preserve the saved continuous trail for Backtrack. Automatically
    // appending the first new fix would create a restart gap before the user
    // has a chance to select it. Resume explicitly or start a new hike.
    trackRecording=false;showNotice("Saved trail loaded; recording paused");
  }
}
float distanceMeters(const GeoPoint &a,const GeoPoint &b) {return NavigationData::distanceMeters(a,b);}
bool saveBookmark(const char *label) {
  if(!sdReady){showNotice("SD card required");return false;}
  const bool saved=navigation.saveMapBookmark(view.center,view.metersPerPixel,label);
  showNotice(saved?"Map bookmark saved":navigation.lastError);return saved;
}
void loadBookmarks() {
  bookmarkCount=sdReady?navigation.loadMapBookmarks(bookmarks,12):0;
}
void startBacktrack() {
  if(!gpsHasFix){showNotice("Fresh GPS fix required");return;}
  if(navigation.beginBacktrack(lastGpsPoint,CONFIG_BACKTRACK_ARRIVAL_METERS)){
    routeFollowing=false;trackRecording=false;trackBreakNext=true;locate();
    showNotice(navigation.backtrackSegmentOnly()?"Backtrack segment; stops at gap":"Backtrack started; recording paused");
  }
  else showNotice(navigation.lastError);
}
void updateOffRoute() {
  static GeoPoint projectedPoint{};
  static float projectedCourse=NAN;
  static uint32_t projectedAt=0;
  if(millis()-lastOffRouteCheck<400UL)return;
  lastOffRouteCheck=millis();
  const bool previous=offRouteAlert;
  if(routeFollowing&&routeLoaded&&gpsHasFix){
    float course=NAN;
    if(isfinite(freshGpsCourseDegrees())&&freshGpsSpeedKmph()>=3.0f)course=freshGpsCourseDegrees();
    const bool changedCourse=isfinite(course)!=isfinite(projectedCourse)||
      (isfinite(course)&&fabsf(Backcountry::relativeBearing(course,projectedCourse))>=30);
    if(!routePosition.valid||lastGpsPoint.latE6!=projectedPoint.latE6||lastGpsPoint.lonE6!=projectedPoint.lonE6||
       changedCourse||millis()-projectedAt>=10000UL){
      routePosition=navigation.projectRoute(lastGpsPoint,routeProgress,course);
      projectedPoint=lastGpsPoint;projectedCourse=course;projectedAt=millis();
    }
    if(routePosition.dataError){
      routeLoaded=false;routeFollowing=false;offRouteSince=0;offRouteAlert=false;
      showNotice("GPX guidance data unavailable - reload route");return;
    }
    const auto &projection=routePosition;
    if(projection.valid)routeProgress=projection.traveledMeters;
    if(projection.valid&&projection.offRouteMeters>CONFIG_OFF_ROUTE_METERS){
      if(!offRouteSince)offRouteSince=millis();
      if(millis()-offRouteSince>=CONFIG_OFF_ROUTE_DELAY_MS)offRouteAlert=true;
    }else{offRouteSince=0;offRouteAlert=false;}
  }else{offRouteSince=0;offRouteAlert=false;}
  if(previous!=offRouteAlert)screenDirty=true;
}
void serviceGpsBytes(void *) {
  // Bound each service call; parsing bytes is safe during rendering, while
  // accepting positions and recording tracks belongs exclusively to updateGps.
  for (uint16_t n=0;n<512 && gpsPort.available();++n) {
    const int value=gpsPort.read();
    if(value<0)break;
    parseGpsByte((uint8_t)value);
  }
}
void updateGps() {
  serviceGpsBytes(nullptr);
  const uint32_t discoveredBaud=gpsBaudScanner.poll(millis(),gpsProtocol!=GpsProtocol::Unknown);
  if(discoveredBaud)beginGps(discoveredBaud);
  const auto update=gpsNavigation.poll();
  const bool received=update.received,reacquired=update.reacquired;
  const GeoPoint point=update.point;
  if(update.rejectionChanged)screenDirty=true;
  gpsPositionRejected=gpsNavigation.rejected();
  if(update.trackGap){trackBreakNext=true;showNotice("GPS recovered - track gap marked");}
  const bool newFix=gpsNavigation.live();
  const bool regained=newFix&&!gpsHasFix&&hasAcceptedGpsPoint;
  if(newFix!=gpsHasFix)screenDirty=true;
  gpsHasFix=newFix;
  static bool previousUtcValid=false;
  GpsNavigation::Utc utc;
  const bool utcValid=gpsNavigation.utc(utc);
  if(utcValid!=previousUtcValid&&page==Page::Daylight)screenDirty=true;
  previousUtcValid=utcValid;
  if(newFix&&received){
    const float delta=hasAcceptedGpsPoint?distanceMeters(lastGpsPoint,point):1.0e6f;
    const float speed=isfinite(freshGpsSpeedKmph())?freshGpsSpeedKmph():0;
    const float gate=speed<CONFIG_GPS_STATIONARY_SPEED_KMPH?CONFIG_GPS_STATIONARY_DEADBAND_METERS:3;
    if(!hasAcceptedGpsPoint||delta>=gate||regained||reacquired){
      lastGpsPoint=point;hasAcceptedGpsPoint=true;
      if(following)view.center=point;
      if(sdReady&&following)maps.selectFor(view.center);
      // Elevation changes count only alongside accepted movement, reducing GPS noise.
      lastElevationSample=millis()-10000UL;updateElevation();
      const bool returning=navigation.backtrackActive;
      if(navigation.updateBacktrack(point,CONFIG_BACKTRACK_ARRIVAL_METERS))screenDirty=true;
      if(returning&&!navigation.backtrackActive)
        showNotice(navigation.lastError[0]?navigation.lastError:"Backtrack complete; recording paused");
      logTrackPoint(point);
      const float redrawGate=lowPowerMode?CONFIG_LOW_POWER_REDRAW_METERS:CONFIG_GPS_MIN_REDRAW_METERS;
      if(!hasRenderedPoint||distanceMeters(lastRenderedPoint,point)>=redrawGate||regained){
        screenDirty=true;lastRenderedPoint=point;hasRenderedPoint=true;
      }
    }
  }
  updateOffRoute();
  if(page==Page::Elevation)updateElevation();
  if(page==Page::Health||page==Page::Emergency||page==Page::Coordinates||page==Page::Elevation) {
    const uint32_t interval=lowPowerMode?5000UL:2000UL;
    if(millis()-lastDetailRefresh>=interval){lastDetailRefresh=millis();screenDirty=true;}
  }else if(page==Page::Daylight&&millis()-lastDetailRefresh>=60000UL){
    lastDetailRefresh=millis();screenDirty=true;
  }
  if(page==Page::Compass&&!Backcountry::compassCalibration().active&&millis()-lastCompassSample>=500UL){
    lastCompassSample=millis();float h;
    const bool valid=navigationHeading(h);
    if(valid!=headingAvailable){headingAvailable=valid;screenDirty=true;}
    if(valid&&(!isfinite(lastHeading)||fabsf(Backcountry::relativeBearing(h,lastHeading))>=5)){
      lastHeading=h;screenDirty=true;
    }
  }
  if(notice[0]&&(int32_t)(millis()-noticeUntil)>=0){notice[0]=0;screenDirty=true;}
}

void zoom(bool in) {
  view.metersPerPixel *= in ? 0.65f : 1.54f;
  view.metersPerPixel = constrain(view.metersPerPixel, CONFIG_MIN_METERS_PER_PIXEL, CONFIG_MAX_METERS_PER_PIXEL);
}

void selectDestination(const SearchResult &result) {
  destination.active = true; destination.point = result.point;
  strncpy(destination.name, result.name, sizeof(destination.name) - 1);
  view.center = result.point; following = false; page = Page::Map;
  if(sdReady)maps.selectFor(view.center);
}

void beginEditor(EditTarget target,Page returnTo,const char *initial="") {
  editTarget=target;editorReturn=returnTo;editorKeyboardPage=0;
  snprintf(editText,sizeof(editText),"%s",initial);page=Page::Editor;
}
bool requireFix() {
  if(!gpsHasFix){showNotice("Fresh GPS fix required");return false;}
  if(!sdReady){showNotice("SD card required");return false;}return true;
}
void markWaypoint(NavigationData::WaypointType type,const char *label) {
  if(markNeedsFix&&!requireFix())return;
  if(!sdReady){showNotice("SD card required");return;}
  if(navigation.saveWaypoint(type,markPoint,label,gpsNavigation.utcTimeValue())){page=Page::Map;showNotice("Waypoint saved");}
  else showNotice(navigation.lastError);
}
void openMark() {
  if(!requireFix())return;
  markPoint=lastGpsPoint;markNeedsFix=true;listOffset=0;page=Page::Mark;sidebarOpen=false;
}
void openMapMark(const GeoPoint &point) {
  if(!sdReady){showNotice("SD card required");return;}
  markPoint=point;markNeedsFix=false;listOffset=0;page=Page::Mark;sidebarOpen=false;
}
bool handlePager(uint16_t x,uint16_t y,uint8_t &offset,uint16_t total) {
  if(y<screenHeight()-52)return false;
  const uint8_t size=listPageSize();
  if(x<90)offset=offset>=size?offset-size:0;
  else if(x>screenWidth()-90 && offset+size<total)offset+=size;
  return true;
}
void exportCoordinates() {
  const GeoPoint p=displayedPosition();char utm[64],mgrs[64],text[240];
  Backcountry::formatCoordinates(p,utm,sizeof(utm),mgrs,sizeof(mgrs));
  snprintf(text,sizeof(text),"%.6f, %.6f\n%s\n%s\n%s\n",p.latE6/1000000.0,p.lonE6/1000000.0,utm,mgrs,
           gpsHasFix?"Live GPS fix":hasAcceptedGpsPoint?"Last fix - stale":"Map center - no GPS fix");
  Serial.print(text);
  bool saved=false;
  if(sdReady){SD.mkdir("/waypoints");File file=SD.open("/waypoints/coordinates.txt",FILE_WRITE);
    if(file){file.print(text);file.close();saved=true;}}
  showNotice(saved?"Coordinates exported to SD and USB":"Coordinates sent to USB Serial Monitor");
}
void startNewHike() {
  if(!requireFix())return;
  SD.mkdir("/tracks");
  char backup[96];snprintf(backup,sizeof(backup),"%s.bak",CONFIG_TRACK_LOG_PATH);
  if(SD.exists(CONFIG_TRACK_LOG_PATH)||SD.exists(backup)) {
    char archive[80];uint16_t suffix=0;
    char archiveBackup[96];
    do {
      snprintf(archive,sizeof(archive),"/tracks/hike_%lu_%lu_%u.csv",
               (unsigned long)gpsNavigation.utcDateValue(),(unsigned long)gpsNavigation.utcTimeValue(),suffix++);
      snprintf(archiveBackup,sizeof(archiveBackup),"%s.bak",archive);
    } while((SD.exists(archive)||SD.exists(archiveBackup))&&suffix<1000);
    const bool hadLive=SD.exists(CONFIG_TRACK_LOG_PATH);
    if(hadLive&&!SD.rename(CONFIG_TRACK_LOG_PATH,archive)){showNotice("Could not archive previous track");return;}
    // Recovery journals belong to that hike too. Leaving one at current.csv.bak
    // would cause the next startup to restore the previous hike as the new one.
    if(SD.exists(backup)&&!SD.rename(backup,archiveBackup)){
      if(hadLive)SD.rename(archive,CONFIG_TRACK_LOG_PATH);
      trackRecording=false;showNotice("Could not archive track backup");return;
    }
  }
  navigation.backtrackActive=false;
  if(!navigation.loadBreadcrumbs()){
    trackRecording=false;showNotice(navigation.lastError);return;
  }
  lastTrackLog=0;trackBreakNext=false;
  if(!navigation.setHome(lastGpsPoint,"Hike start",gpsNavigation.utcTimeValue())){
    trackRecording=false;showNotice(navigation.lastError);return;
  }
  trackRecording=true;
  if(!logTrackPoint(lastGpsPoint)){trackRecording=false;return;}
  showNotice("New hike started; old track archived");
}
void handleMapTouch(uint16_t x,uint16_t y) {
  const int16_t width=screenWidth(),height=screenHeight();
  if(sidebarOpen){
    const int16_t w=min((int16_t)272,(int16_t)(width-30));
    if(x>=w){sidebarOpen=false;return;}
    if(y>=height-52){
      const uint8_t n=listPageSize();
      if(x<90)menuOffset=menuOffset>=n?menuOffset-n:0;
      else if(x>w-90&&menuOffset+n<kMenuCount)menuOffset+=n;
      return;
    }
    if(y<50)return;
    const uint8_t i=menuOffset+(y-50)/listRowHeight();
    if(i>=kMenuCount||y>=50+listPageSize()*listRowHeight())return;
    sidebarOpen=false;listOffset=0;
    switch(i){
      case 0:settingsOffset=0;page=Page::Settings;break;
      case 1:
        if(!routeFollowing)loadRoute();
        if(routeLoaded){routeFollowing=!routeFollowing;if(routeFollowing)navigation.backtrackActive=false;}
        else showNotice("Add /routes/active.gpx on SD");
        break;
      case 2:if(navigation.backtrackActive)navigation.backtrackActive=false;else startBacktrack();break;
      case 3:openMark();break;
      case 4:beginEditor(EditTarget::Bookmark,Page::Map,"Map bookmark");break;
      case 5:loadBookmarks();page=Page::Bookmarks;break;
      case 6:page=Page::Coordinates;break;
      case 7:populateRouteElevation();page=Page::Elevation;break;
      case 8:page=Page::Compass;lastHeading=NAN;break;
      case 9:page=Page::Health;break;
      case 10:navigation.readWeatherNote(weatherNote,sizeof(weatherNote));page=Page::Daylight;break;
      case 11:page=Page::Emergency;break;
      case 12:startNewHike();break;
    }return;
  }
  if(y>=height-(gloveControls?60:44)&&x>=width-96){page=Page::Emergency;return;}
  if(y<(gloveControls?56:42)&&x<44){sidebarOpen=true;return;}
  if(y<(gloveControls?56:42)&&x>=44&&x<(isPortrait()?136:170)){page=Page::Search;refreshSearch();return;}
  const int16_t size=touchTargetSize(),cx=width-size-8;
  const int16_t cy=height-(gloveControls?196:158),bh=gloveControls?58:38,gap=gloveControls?6:4;
  if(x>=cx&&y>=cy&&y<cy+bh){zoom(true);return;}
  if(x>=cx&&y>=cy+bh+gap&&y<cy+2*bh+gap){zoom(false);return;}
  if(x>=cx-(gloveControls?70:54)&&x<cx&&y>=cy+bh+gap&&y<cy+2*bh+gap)locate();
}
void handleSettingsTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=Page::Map;return;}
  if(handlePager(x,y,settingsOffset,kSettingCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t i=settingsOffset+(y-50)/listRowHeight();if(i>=kSettingCount)return;
  if(i<kLayerCount)layers.*(kSettings[i].field)=!(layers.*(kSettings[i].field));
  else switch(i-kLayerCount){
    case 0:setDisplayRotation(isPortrait()?1:0);break;
    case 1:imperialUnits=!imperialUnits;break;
    case 2:lowPowerMode=!lowPowerMode;setBacklight();break;
    case 3:gloveControls=!gloveControls;break;
    case 4:theme=(theme+1)%3;applyTheme();setBacklight();break;
    case 5:utcOffsetMinutes+=60;if(utcOffsetMinutes>840)utcOffsetMinutes=-720;break;
    case 6:
      if(trackRecording){trackRecording=false;break;}
      if(navigation.backtrackActive){showNotice("Stop Backtrack before recording");break;}
      if(!sdReady){showNotice("SD card required for recording");break;}
      if(!navigation.loadBreadcrumbs()){showNotice(navigation.lastError);break;}
      trackRecording=true;trackBreakNext=navigation.breadcrumbCount>0;break;
  }
  saveSettings();
}
void handleBookmarksTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=Page::Map;return;}
  if(handlePager(x,y,listOffset,bookmarkCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t i=listOffset+(y-50)/listRowHeight();if(i>=bookmarkCount)return;
  view.center=bookmarks[i].center;view.metersPerPixel=constrain(bookmarks[i].metersPerPixel,CONFIG_MIN_METERS_PER_PIXEL,CONFIG_MAX_METERS_PER_PIXEL);
  following=false;if(sdReady)maps.selectFor(view.center);page=Page::Map;
}
void handleMarkTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=Page::Map;return;}
  if(handlePager(x,y,listOffset,8)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t i=listOffset+(y-50)/listRowHeight();if(i>=8)return;
  if(i<5)markWaypoint((NavigationData::WaypointType)i,NavigationData::waypointTypeLabel((NavigationData::WaypointType)i));
  else if(i==5)beginEditor(EditTarget::Waypoint,Page::Mark);
  else if(i==6){
    if(markNeedsFix&&!requireFix())return;
    if(navigation.setHome(markPoint,"Home",gpsNavigation.utcTimeValue())){page=Page::Map;showNotice("Home location saved");}
    else showNotice(navigation.lastError);
  }else{navigation.loadWaypoints();listOffset=0;page=Page::Waypoints;}
}
void handleWaypointsTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=Page::Map;return;}
  if(handlePager(x,y,listOffset,navigation.waypointCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t i=listOffset+(y-50)/listRowHeight();if(i>=navigation.waypointCount)return;
  const auto &w=navigation.waypoints[i];
  destination.active=true;destination.point=w.point;snprintf(destination.name,sizeof(destination.name),"%s",w.label);
  view.center=w.point;following=false;if(sdReady)maps.selectFor(view.center);page=Page::Map;
}
void handleEditorTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=editorReturn;return;}
  size_t n=strlen(editText);
  const size_t cap=editTarget==EditTarget::Waypoint?39:editTarget==EditTarget::Bookmark?27:
                   editTarget==EditTarget::Search?sizeof(searchQuery)-1:sizeof(editText)-1;
  if(y>=screenHeight()-58){
    const int16_t w=(screenWidth()-40)/4;
    if(x<(gloveControls?8+w:82)){if(n<cap){editText[n]=' ';editText[n+1]=0;}}
    else if(x<(gloveControls?16+2*w:165)){if(n)editText[n-1]=0;}
    else if(gloveControls&&x<32+3*w){editorKeyboardPage=(editorKeyboardPage+1)%3;}
    else if(x>=(gloveControls?32+3*w:screenWidth()-100)){
      if(editTarget==EditTarget::Waypoint)markWaypoint(NavigationData::WaypointType::Custom,editText[0]?editText:"Custom pin");
      else if(editTarget==EditTarget::Bookmark){if(saveBookmark(editText)){loadBookmarks();page=Page::Map;}}
      else if(editTarget==EditTarget::Search){
        snprintf(searchQuery,sizeof(searchQuery),"%s",editText);refreshSearch();page=Page::Search;
      }
      else{
        if(navigation.saveWeatherNote(editText)){snprintf(weatherNote,sizeof(weatherNote),"%s",editText);page=Page::Daylight;}
        else showNotice(navigation.lastError);
      }
    }return;
  }
  const int16_t top=screenHeight()-216;if(y<top||y>=top+152)return;
  if(gloveControls){
    const char *keys="1234567890QWERTYUIOPASDFGHJKLZXCVBNM.-/";
    const uint8_t row=(y-top)/50;const int16_t kw=(screenWidth()-16)/6;
    if(x<8||x>=8+kw*6||row>=3)return;
    const size_t i=editorKeyboardPage*18+row*6+(x-8)/kw;
    if(i<strlen(keys)&&n<cap){editText[n]=keys[i];editText[n+1]=0;}return;
  }
  const char *rows[]={"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM"};
  const uint8_t row=(y-top)/38,length=strlen(rows[row]);const int16_t kw=(screenWidth()-16)/length;
  if(x<8)return;const uint8_t i=(x-8)/kw;
  if(i<length&&n<cap){editText[n]=rows[row][i];editText[n+1]=0;}
}
void handleDetailTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){Backcountry::cancelCompassCalibration();page=Page::Map;return;}
  if(page==Page::Coordinates){
    if(y>=screenHeight()-50){if(gpsHasFix)openMark();else openMapMark(displayedPosition());}
    else if(y>=screenHeight()-100)exportCoordinates();
  }else if(page==Page::Daylight&&y>=screenHeight()-50)beginEditor(EditTarget::Weather,Page::Daylight,weatherNote);
  else if(page==Page::Compass&&y>=screenHeight()-56){
    const auto calibration=Backcountry::compassCalibration();
    if(calibration.active){
      if(x<screenWidth()/2)Backcountry::cancelCompassCalibration();
      else if(calibration.ready)saveCompassCalibration();
      else showNotice("Complete a full level rotation first");
    }else if(!Backcountry::beginCompassCalibration())showNotice(Backcountry::compassCalibrationMessage());
    lastCalibrationDraw=0;lastHeading=NAN;
  }
  else if(page==Page::Emergency&&y>=screenHeight()-50){
    if(requireFix()){
      if(navigation.setHome(lastGpsPoint,"Home",gpsNavigation.utcTimeValue()))showNotice("Home location saved");
      else showNotice(navigation.lastError);
    }
  }
}

void handleSearchTouch(uint16_t x, uint16_t y) {
  if(y<48&&x<100){page=Page::Map;return;}
  if(y>=48&&y<94){beginEditor(EditTarget::Search,Page::Search,searchQuery);return;}
  const uint8_t rows=(screenHeight()-152)/listRowHeight(),total=searchQuery[0]?searchCount:6;
  if(y>=screenHeight()-52){
    if(x<90)listOffset=listOffset>=rows?listOffset-rows:0;
    else if(x>screenWidth()-90&&listOffset+rows<total)listOffset+=rows;
    else if(x>=screenWidth()/2-44&&x<=screenWidth()/2+44){searchQuery[0]=0;refreshSearch();}
    return;
  }
  if(y<100||y>=100+rows*listRowHeight())return;
  const uint8_t i=listOffset+(y-100)/listRowHeight();if(i>=total)return;
  if(searchQuery[0])selectDestination(searchResults[i]);
  else{
    const char *categories[]={"water","camp","trailhead","parking","summit","shelter"};
    snprintf(searchQuery,sizeof(searchQuery),"%s",categories[i]);refreshSearch();
  }
}

bool isMapControl(uint16_t x,uint16_t y) {
  if(sidebarOpen||y<(gloveControls?56:42))return true;
  if(y>=screenHeight()-(gloveControls?60:44)&&x>=screenWidth()-96)return true;
  const int16_t size=touchTargetSize(),cx=screenWidth()-size-8;
  const int16_t cy=screenHeight()-(gloveControls?196:158),bh=gloveControls?58:38,gap=gloveControls?6:4;
  return (x>=cx&&y>=cy&&y<cy+2*bh+gap)||
    (x>=cx-(gloveControls?70:54)&&x<cx&&y>=cy+bh+gap&&y<cy+2*bh+gap);
}
void pollCompassCalibration() {
  const auto before=Backcountry::compassCalibration();
  if(!before.active)return;
  if(page!=Page::Compass){Backcountry::cancelCompassCalibration();return;}
  if(millis()-lastCalibrationSample<50UL)return;
  lastCalibrationSample=millis();Backcountry::sampleCompassCalibration();
  const auto after=Backcountry::compassCalibration();
  if(after.ready!=before.ready||after.samples-lastCalibrationDraw>=8){
    lastCalibrationDraw=after.samples;screenDirty=true;
  }
}
void pollTouch() {
  uint16_t x=0,y=0;
  const auto touch=capacitiveTouch.read(x,y,screenRotation,CONFIG_TOUCH_SWAP_AXES,
                                       CONFIG_TOUCH_INVERT_X,CONFIG_TOUCH_INVERT_Y);
  if(touch==CapacitiveTouch::Result::Invalid){
    mapGesture.active=false;touchWasDown=false;lastMapTap=0;return;
  }
  const bool down=touch==CapacitiveTouch::Result::Pressed;
  if(down&&!touchWasDown){
    if(page==Page::Map&&!isMapControl(x,y)){
      mapGesture=MapGesture{};mapGesture.active=true;mapGesture.startX=mapGesture.x=x;
      mapGesture.startY=mapGesture.y=y;mapGesture.started=millis();mapGesture.origin=view;
    }else switch(page){
      case Page::Map:handleMapTouch(x,y);break;
      case Page::Settings:handleSettingsTouch(x,y);break;
      case Page::Search:handleSearchTouch(x,y);break;
      case Page::Bookmarks:handleBookmarksTouch(x,y);break;
      case Page::Mark:handleMarkTouch(x,y);break;
      case Page::Waypoints:handleWaypointsTouch(x,y);break;
      case Page::Editor:handleEditorTouch(x,y);break;
      default:handleDetailTouch(x,y);break;
    }
    if(!mapGesture.active)screenDirty=true;
  }
  if(mapGesture.active&&page!=Page::Map)mapGesture.active=false;
  if(mapGesture.active&&down){
    mapGesture.x=x;mapGesture.y=y;
    const int16_t dx=(int16_t)x-mapGesture.startX,dy=(int16_t)y-mapGesture.startY;
    const int16_t threshold=gloveControls?12:8;
    if(dx*dx+dy*dy>=threshold*threshold){mapGesture.dragging=true;following=false;lastMapTap=0;}
    if(mapGesture.dragging){
      view.center=MapInteraction::panCenter(mapGesture.origin,dx,dy);
      if(millis()-mapGesture.lastDraw>=(lowPowerMode?180UL:100UL)){
        mapGesture.lastDraw=millis();screenDirty=true;
      }
    }else if(millis()-mapGesture.started>=(gloveControls?800UL:650UL)){
      const GeoPoint point=MapInteraction::pointAtScreen(view,mapGesture.startX,mapGesture.startY,screenWidth(),screenHeight());
      mapGesture.active=false;lastMapTap=0;openMapMark(point);screenDirty=true;
    }
  }
  if(!down&&touchWasDown&&mapGesture.active){
    if(mapGesture.dragging){
      if(sdReady)maps.selectFor(view.center);screenDirty=true;
    }else{
      const int16_t dx=(int16_t)mapGesture.x-lastMapTapX,dy=(int16_t)mapGesture.y-lastMapTapY;
      if(lastMapTap&&millis()-lastMapTap<400UL&&dx*dx+dy*dy<24*24){
        MapInteraction::zoomAtScreen(view,0.65f,mapGesture.x,mapGesture.y,screenWidth(),screenHeight(),
          CONFIG_MIN_METERS_PER_PIXEL,CONFIG_MAX_METERS_PER_PIXEL);
        following=false;if(sdReady)maps.selectFor(view.center);screenDirty=true;lastMapTap=0;
      }else{lastMapTap=millis();lastMapTapX=mapGesture.x;lastMapTapY=mapGesture.y;}
    }
    mapGesture.active=false;
  }
  touchWasDown=down;
}
void pollPhysicalButtons() {
#if CONFIG_LOCATE_BUTTON_PIN >= 0 || CONFIG_BACK_BUTTON_PIN >= 0
  static uint32_t checked=0;static bool locateWas=false,backWas=false;
  if(millis()-checked<60)return;checked=millis();
#if CONFIG_LOCATE_BUTTON_PIN >= 0
  const bool locateDown=digitalRead(CONFIG_LOCATE_BUTTON_PIN)==LOW;
  if(locateDown&&!locateWas)locate();locateWas=locateDown;
#endif
#if CONFIG_BACK_BUTTON_PIN >= 0
  const bool backDown=digitalRead(CONFIG_BACK_BUTTON_PIN)==LOW;
  if(backDown&&!backWas){page=Page::Map;sidebarOpen=false;screenDirty=true;}backWas=backDown;
#endif
#endif
}
void loadMetadata() {
  File file=SD.open(CONFIG_MAPS_DIR "/metadata.cfg",FILE_READ);if(!file)return;
  char line[128];
  while(file.available()){
    size_t n=0;bool oversized=false;
    while(file.available()){
      BackgroundService::run();const int value=file.read();
      if(value<0){file.close();contourInterval=0;showNotice("Map metadata SD read failed");return;}
      if(value=='\n')break;if(value=='\r')continue;
      if(n+1<sizeof(line))line[n++]=(char)value;else oversized=true;
    }line[n]=0;
    if(oversized)continue;
    if(strncmp(line,"contour_interval_m=",19)==0)contourInterval=atof(line+19);
  }file.close();
}


}

void setup() {
  Serial.begin(115200);
  loadSettings();
#if CONFIG_BACKLIGHT_PIN >= 0
  pinMode(CONFIG_BACKLIGHT_PIN, OUTPUT);
#endif
  pinMode(CONFIG_SD_CS,OUTPUT);digitalWrite(CONFIG_SD_CS,HIGH);
  tft.init();
  // TFT_eSPI's ST7796 driver supplies the panel initialization. Sending a
  // second raw vendor sequence here corrupts this board's display memory.
  setDisplayRotation(screenRotation);
  setBacklight();
  tft.fillScreen(C_BG);
  if(!capacitiveTouch.begin(CONFIG_TOUCH_SDA_PIN,CONFIG_TOUCH_SCL_PIN))
    Serial.println("FT6336U touch unavailable: check I2C wiring/level shifting and module power");
  autoDetectGps();
  BackgroundService::setHook(serviceGpsBytes);
  sdReady = SD.begin(CONFIG_SD_CS, tft.getSPIinstance(), CONFIG_SD_HZ);
  if (sdReady) {
    loadRoute();
    loadBreadcrumbs();
    loadBookmarks();
    if(!navigation.loadWaypoints())showNotice(navigation.lastError);
    navigation.readWeatherNote(weatherNote,sizeof(weatherNote));
    loadMetadata();
    if (maps.begin()) maps.selectFor(view.center);
  }
  loadCompass();
#if CONFIG_LOCATE_BUTTON_PIN >= 0
  pinMode(CONFIG_LOCATE_BUTTON_PIN,INPUT_PULLUP);
#endif
#if CONFIG_BACK_BUTTON_PIN >= 0
  pinMode(CONFIG_BACK_BUTTON_PIN,INPUT_PULLUP);
#endif
#if CONFIG_CHARGE_DETECT_PIN >= 0
  pinMode(CONFIG_CHARGE_DETECT_PIN,INPUT);
#endif
  analogReadResolution(12);
#if CONFIG_BATTERY_ADC_PIN >= 0
  analogSetPinAttenuation(CONFIG_BATTERY_ADC_PIN,ADC_11db);
  pinMode(CONFIG_BATTERY_ADC_PIN, INPUT);
#endif
#if CONFIG_USB_POWER_DETECT_PIN >= 0
  pinMode(CONFIG_USB_POWER_DETECT_PIN, INPUT);
  lastUsbPowerSample = millis() - 250UL;
#endif
  lastBatterySample = millis() - 10000UL;
  updateBattery();
  if(!capacitiveTouch.healthy())showNotice("Touch unavailable - check I2C wiring");
  redraw();
}

void loop() {
  updateGps();
  updateBattery();
  pollTouch();
  pollPhysicalButtons();
  pollCompassCalibration();
  if (screenDirty) redraw();
  delay(lowPowerMode ? 15 : 5);
}
