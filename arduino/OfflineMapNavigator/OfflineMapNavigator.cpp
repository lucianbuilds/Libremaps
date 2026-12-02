#include <Arduino.h>
#include "config.h"
#if CONFIG_BOARD_PROFILE == 1
#include <SD_MMC.h>
#define SD SD_MMC
#else
#include <SD.h>
#endif
#include <SPI.h>
#include "NavigatorDisplay.h"
#include "DisplaySurface.h"
#include "ReceiverStatus.h"
#include "WifiLink.h"
#include "NetCheck.h"
#include "SerialDebug.h"
#include "WeatherSync.h"
#include <esp_wifi.h>
#include <esp_bt.h>
#include <TinyGPSPlus.h>
#include <Preferences.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif
#include <math.h>
#include <time.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_random.h>
#endif

#include "MapStore.h"
#include "MapQuality.h"
#include "TouchGuard.h"
#include "UiOptions.h"
#include "DeviceTelemetry.h"
#include "SearchIndex.h"
#include "BackcountryTools.h"
#include "NavigationData.h"
#include "ScanlineFill.h"
#include "MapInteraction.h"
#include "BackgroundService.h"
#include "CapacitiveTouch.h"
#if CONFIG_BOARD_PROFILE == 1
#include "S3CapacitiveTouch.h"
#endif
#include "GpsFixFilter.h"
#include "GpsNavigation.h"
#include "GpsStream.h"
#include "GpsBaudScanner.h"
#include "GpsConfigurator.h"
#include "GpsPins.h"
#include "OfflineRouter.h"
#include "NavigationSession.h"
#include "VoicePlayer.h"
#include "CameraAlerts.h"
#include "DrivingDashboard.h"
#include "MeshtasticClient.h"
#include "MeshStore.h"

namespace {
uint16_t C_BG = 0xEF7D, C_CARD = 0xFFFF, C_TEXT = 0x18E3, C_MUTED = 0x7BEF;
uint16_t C_BLUE = 0x1D7F, C_WATER = 0x9E7F, C_PARK = 0xAF37, C_ROAD = 0xFFFF;
uint16_t C_MAJOR_ROAD = 0xFD20, C_TRAIL = 0xAD55, C_RIVER = 0x5DDF;
uint16_t C_BOUNDARY = 0xBDF7, C_CONTOUR = 0xD69A, C_ALERT = 0xD000, C_GOOD = 0x0480;

enum class Page : uint8_t { Home, Other, AppsSettings, AppSettings, WaypointActions, Driving, DriveTools, DriveTool, SystemSettings, Navigate, Radio, RadioInbox, RadioMessage, RadioNodes, RadioNode, RadioSettings, RadioChannels, RadioConfirm, RadioConnect, Map, Settings, Layers, Options, GpsSettings, NumberPad, HealthDetails, Device, Legend, Search, Bookmarks, Waypoints, Mark,
                          Coordinates, Elevation, Compass, Emergency, Health, Daylight, Editor, Setup, Wifi, GeneralSettings, PowerSettings, WifiNetwork, PhoneHotspot };
enum class EditTarget : uint8_t { Waypoint, Bookmark, Weather, Search, MeshMessage, DriveFence, RenameWaypoint, WifiPassword };
using GpsProtocol=GpsStream::Protocol;
using Bookmark = NavigationData::MapBookmark;

using AppDisplay=DisplaySurface<NavigatorDisplay>;
AppDisplay tft;
TwoWire touchWire(0); // Compass uses I2C controller 1, independently.
#if CONFIG_BOARD_PROFILE == 1
S3CapacitiveTouch capacitiveTouch(touchWire);
#else
CapacitiveTouch capacitiveTouch(touchWire);
#endif
HardwareSerial gpsPort(2);
HardwareSerial meshPort(1);
MeshtasticClient meshClient;
MeshStore meshStore(SD);
int8_t meshRxPin=CONFIG_MESH_RX_PIN,meshTxPin=CONFIG_MESH_TX_PIN;
uint32_t meshBaud=CONFIG_MESH_BAUD;
bool meshPortOpen=false,meshSaveHistory=false,meshHistoryLoaded=false,meshHistoryFailed=false,editingMeshPin=false;
uint8_t meshChannel=0;
uint32_t meshRecipient=MeshtasticClient::Broadcast,meshSelectedMessage=0,meshSelectedNode=0;
uint32_t meshMessageRows[MeshtasticClient::MaxMessages]{},meshNodeRows[MeshtasticClient::MaxNodes]{};
char meshDraft[MeshtasticClient::MaxPayload+1]{};
Page meshChannelReturn=Page::RadioConfirm,meshConfirmReturn=Page::Radio;
TinyGPSPlus gps;
UbxReceiver ubxReceiver;
GpsStream gpsStream(gps,ubxReceiver);
GpsBaudScanner gpsBaudScanner;
GpsConfigurator gpsConfigurator;
int8_t gpsRxPin=CONFIG_GPS_RX_PIN,gpsTxPin=CONFIG_GPS_TX_PIN;
bool gpsAutoBaud=CONFIG_GPS_AUTO_DETECT,gpsCommands=false;
bool gpsViaGateway=CONFIG_GPS_SOURCE_GATEWAY&&CONFIG_MESH_EXTERNAL_NODE_ENABLED;
uint32_t gpsPreferredBaud=CONFIG_GPS_BAUD,gpsReceiverBaud=CONFIG_GPS_BAUD;
uint8_t gpsRequestedHz=1,gpsGnss=0,gpsPower=0;
bool editingGpsTx=false;
bool gpioReplace=true;
char gpioNumber[4]{};
GpsNavigation gpsNavigation(gps,&ubxReceiver);
bool gpsPositionRejected=false;
Preferences preferences;
MapStore maps(SD);
SearchIndex search(SD);
NavigationData navigation(SD);
OfflineRouter roadRouter(SD);
NavigationSession navSession;
VoicePlayer voice;
CameraAlerts cameraAlerts;
bool cameraWarnings=true,cameraSound=true,cameraAudio=false;
DrivingTrip drivingTrip;
uint8_t drivingScreen=0;
uint32_t tripResetUntil=0;
Drive::DashboardConfig driveDashboard;
Drive::Profiles driveProfiles;
Drive::Journal driveJournal;
Drive::Replay driveReplay;
Drive::Geofences driveFences;
Drive::SpeedLimits driveLimits;
Drive::SpeedWarning driveSpeedWarning;
Drive::DataHealth driveHealth;
Drive::Timeline driveTimeline;
CameraAlerts replayCameras;
bool directionAware=true,speedAssistant=true;
uint8_t driveManualTheme=0,driveTool=0,driveToolOffset=0,driveSelected=0;
uint32_t driveDeleteUntil=0;
GeoPoint driveFencePoint{};
char driveReminder[64]{};
bool driveReminderPending=false,driveSpeedPending=false;
bool showMapsStatusBar=true,showWaypointLabels=true,favoritesFirst=true,uiStarted=false;
bool wifiEnabled=false; // Future connectivity UI must explicitly enable this.
uint8_t appSettingsIndex=0,waypointSelected=0;
bool waypointMoving=false,waypointDragging=false;
GeoPoint waypointMovePoint{};
uint32_t waypointDeleteUntil=0,gpsByteAt=0,gpsMessageAt=0;
bool gpsByteSeen=false,gpsMessageSeen=false;
OfflineRouter::Fix roadFix;
NavigationSession::Mode pendingNavMode=NavigationSession::Mode::Driving;
bool voiceEnabled=true;
uint8_t voiceVolume=60;
Page appReturn=Page::Home,optionReturn=Page::Settings;
Page driveToolsReturn=Page::Driving;
bool driveToolDirectReturn=false;
Page healthDetailsReturn=Page::Health;
Page gpsSettingsReturn=Page::Health,deviceReturn=Page::Home,mapSettingsReturn=Page::Map,layerSettingsReturn=Page::Map,navigationReturn=Page::Map;
float roadProgress=NAN;
uint32_t roadOffSince=0,lastRoadPoll=0;
bool roadOffRoute=false,roadArrived=false,bootAreaFresh=false;
bool voiceWarned=false,endSpoken=false;
NavigationData::RouteProjection routePosition;
float routeProgress = NAN;

MapView view{{CONFIG_DEFAULT_LAT_E6, CONFIG_DEFAULT_LON_E6},
             CONFIG_DEFAULT_METERS_PER_PIXEL};
LayerSettings layers;
Destination destination;
SearchResult searchResults[CONFIG_MAX_SEARCH_RESULTS];
SearchResult searchWorking[CONFIG_MAX_SEARCH_RESULTS]; // published rows stay stable until redraw
uint8_t searchCount = 0;
char searchQuery[24]{};
Page page = Page::Home;
bool sdReady = false;
bool gpsHasFix = false;
bool following = true;
bool touchWasDown = false;
TouchGuard touchGuard;
DeviceTelemetry deviceTelemetry;
UiOptions::Kind optionKind=UiOptions::Kind::Orientation;
uint8_t optionOffset=0;
uint64_t deviceSdTotal=0,deviceSdUsed=0;
bool updateCheckRequested=false;  // set by the Device button; the check runs after the next redraw
bool weatherRequested=false;      // set by the Wi-Fi page; the download runs after the next redraw
uint32_t lastSearchDraw=0;
bool searchChanged=false;
bool sidebarOpen = false;
bool imperialUnits = CONFIG_DEFAULT_IMPERIAL_UNITS;
bool lowPowerMode = CONFIG_DEFAULT_LOW_POWER;
bool gloveControls = CONFIG_DEFAULT_GLOVE_CONTROLS;
bool clock24Hour = false;
bool wifiAtBoot = false;
bool lowDataMode = false;  // stored now; features that use the network will honour it
bool autoZone = true;             // General: UTC offset follows the position when online
bool autoZoneDone = false;        // the offset was looked up since Wi-Fi last joined
bool smallStatusIcons = false;  // General → Small status icons: the 20x12 satellite instead of the large one
uint8_t sdBusBits = 0;
bool routeLoaded = false;
bool trackRecording = true;
uint8_t screenRotation = CONFIG_SCREEN_ROTATION;
uint8_t mapQuality = MapQuality::normalized(CONFIG_DEFAULT_MAP_QUALITY);
bool qualitySliderActive = false;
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
uint8_t editorKeyboardPage = 0;  // glove mode: 18-key page within the layer
uint8_t keyboardLayer = 0;       // 0 uppercase, 1 lowercase, 2 symbols
// Glove mode keys for each layer, 18 per page (three pages each).
const char *gloveKeys(uint8_t layer){
  static const char *keys[]={"1234567890QWERTYUIOPASDFGHJKLZXCVBNM.-/","1234567890qwertyuiopasdfghjklzxcvbnm.-/","1234567890!@#$%^&*()-_=+[]{};:'\",.<>/?\\|`~"};
  return keys[layer];
}
// Standard mode rows for each layer.
const char *const *keyboardRows(uint8_t layer){
  static const char *rows[3][4]={{"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},
                                 {"1234567890","qwertyuiop","asdfghjkl","zxcvbnm"},
                                 {"1234567890","!@#$%^&*()","-_=+[]{};:","'\",.<>/?\\|`~"}};
  return rows[layer];
}
const char *keyboardLayerName(){static const char *names[]={"ABC","abc","#+="};return names[keyboardLayer];}
// Layer key: standard mode steps through the layers; glove mode steps through its pages, then the layers.
void advanceKeyboardLayer(){
  if(gloveControls&&++editorKeyboardPage<3)return;
  editorKeyboardPage=0;keyboardLayer=(keyboardLayer+1)%3;
}

struct MapLabel { int16_t x, y, width; char text[48]; };
struct RenderContext {
  AppDisplay *display; const MapView *view;
  MapLabel labels[64]; uint8_t labelCount = 0;
  GeoPoint polygonOrigin{};
  double polygonArea = 0, polygonLatMoment = 0, polygonLonMoment = 0;
  uint16_t polygonColor = 0;
  float polygonLeft=0,polygonRight=0,polygonTop=0,polygonBottom=0;
};
float distanceMeters(const GeoPoint &a, const GeoPoint &b);
void roundedButton(int16_t x,int16_t y,int16_t w,int16_t h,const char *label,uint16_t fill=C_CARD);
void drawWaypointMove();
void drawFittedText(const char *text,int16_t x,int16_t y,int16_t width,uint8_t font=2){
  char fitted[160];snprintf(fitted,sizeof(fitted),"%s",text);
  size_t n=strlen(fitted);
  if(tft.textWidth(fitted,font)>width){
    while(n){fitted[--n]=0;char candidate[164];snprintf(candidate,sizeof(candidate),"%s...",fitted);
      if(tft.textWidth(candidate,font)<=width){snprintf(fitted,sizeof(fitted),"%s",candidate);break;}}
  }
  if(width>0)tft.drawString(fitted,x,y,font);
}

int16_t screenWidth() { return tft.width(); }
int16_t screenHeight() { return tft.height(); }
bool isPortrait() { return screenHeight() > screenWidth(); }
ReceiverStatus::State gpsConnection(){
  if(gpsViaGateway){const bool recent=meshPortOpen&&meshClient.gatewayGps().recentReport(millis());return ReceiverStatus::classify(millis(),recent,millis(),recent,millis(),gpsHasFix,gpsPositionRejected);}
  return ReceiverStatus::classify(millis(),gpsByteSeen,gpsByteAt,gpsMessageSeen,gpsMessageAt,gpsHasFix,gpsPositionRejected);
}
int statusBarHeight(){return uiStarted&&(page!=Page::Map||showMapsStatusBar)?24:0;}
// Minutes since local midnight, shown in the chosen clock format.
void formatLocalClock(int minutesOfDay,char *text,size_t size) {
  const int hour=minutesOfDay/60,minute=minutesOfDay%60;
  if(clock24Hour)snprintf(text,size,"%02d:%02d",hour,minute);
  else snprintf(text,size,"%d:%02d %s",hour%12?hour%12:12,minute,hour<12?"AM":"PM");
}
// Large satellite, 24x22: solar panels, a body on an arm, and a dish at the top
// right with two broadcast arcs. The arcs are drawn as dots along each radius.
void drawSatelliteIconLarge(int16_t x,int16_t y,uint16_t color){
  const int16_t tipX=x+15,tipY=y+8;
  tft.drawLine(x+11,y+12,tipX,tipY,color);
  tft.drawLine(x+12,y+12,tipX+1,tipY,color);
  tft.fillCircle(tipX,tipY,2,color);
  for(int deg=0;deg<=90;deg+=10){
    const float rad=deg*0.017453292519943295f;
    for(int r:{4,7}){
      tft.fillCircle(tipX+lroundf(r*cosf(rad)),tipY-lroundf(r*sinf(rad)),1,color);
    }
  }
  tft.fillRect(x+7,y+12,5,6,color);
  tft.fillRect(x+9,y+14,2,2,C_BG);
  tft.fillRect(x+12,y+13,2,2,color);
  tft.fillRect(x,y+10,5,9,color);
  tft.fillRect(x+14,y+10,5,9,color);
  tft.drawFastVLine(x+2,y+10,9,C_BG);
  tft.drawFastHLine(x,y+14,5,C_BG);
  tft.drawFastVLine(x+16,y+10,9,C_BG);
  tft.drawFastHLine(x+14,y+14,5,C_BG);
}
// Small satellite, 20x12: solar panels with cell seams, arms to a body with a
// window, and a dish on a mast. Seams and the window use the background colour.
void drawSatelliteIcon(int16_t x,int16_t y,uint16_t color){
  tft.fillRect(x,y+4,5,8,color);
  tft.fillRect(x+15,y+4,5,8,color);
  tft.drawFastVLine(x+2,y+4,8,C_BG);
  tft.drawFastVLine(x+17,y+4,8,C_BG);
  tft.drawFastHLine(x,y+8,5,C_BG);
  tft.drawFastHLine(x+15,y+8,5,C_BG);
  tft.fillRect(x+5,y+7,2,2,color);
  tft.fillRect(x+13,y+7,2,2,color);
  tft.fillRect(x+7,y+5,6,6,color);
  tft.fillRect(x+9,y+7,2,2,C_BG);
  tft.drawFastVLine(x+10,y+2,3,color);
  tft.fillTriangle(x+5,y,x+15,y,x+10,y+3,color);
}
// Wi-Fi logo: a dot and three arcs; the first `level` arcs use `color`.
void drawWifiIcon(int16_t x,int16_t y,uint8_t level,uint16_t color){
  const int16_t cx=x+8,cy=y+12;
  tft.fillCircle(cx,cy,1,level?color:C_MUTED);
  const uint8_t radius[3]={4,8,12};
  for(uint8_t arc=0;arc<3;++arc){
    const uint16_t c=arc<level?color:C_MUTED;
    for(int deg=-45;deg<=45;deg+=5){
      const float rad=deg*0.017453292519943295f;
      tft.fillCircle(cx+lroundf(radius[arc]*sinf(rad)),cy-lroundf(radius[arc]*cosf(rad)),1,c);
    }
  }
}
// Padlock: closed shackle when secured, shackle lifted for an open network.
void drawLockIcon(int16_t x,int16_t y,bool secured,uint16_t color){
  tft.fillRoundRect(x,y+6,12,9,2,color);
  if(secured)tft.drawRoundRect(x+3,y,6,9,3,color);
  else tft.drawRoundRect(x+6,y,6,9,3,color);
}
// Key glyph, 14x8: a bow on the left, a shaft and two teeth.
void drawKeyIcon(int16_t x,int16_t y,uint16_t color){
  tft.drawCircle(x+3,y+4,3,color);
  tft.fillRect(x+6,y+3,8,2,color);
  tft.fillRect(x+10,y+5,2,2,color);
  tft.fillRect(x+12,y+5,2,3,color);
}
// Information glyph, 18x18: an "i" inside a circle.
void drawInfoIcon(int16_t x,int16_t y,uint16_t color){
  tft.drawCircle(x+9,y+9,8,color);
  tft.fillCircle(x+9,y+5,1,color);
  tft.fillRect(x+8,y+8,2,6,color);
}
void drawTopBar(){
  if(!statusBarHeight())return;const int saved=tft.contentOffset();tft.setContentOffset(0);
  tft.fillRect(0,0,screenWidth(),24,C_BG);tft.setTextSize(1);tft.setTextColor(C_TEXT,C_BG);
  char time[16]="--:--";GpsNavigation::Utc utc;
  if(gpsNavigation.utc(utc)){const int minutes=(utc.hour*60+utc.minute+utcOffsetMinutes+1440)%1440;formatLocalClock(minutes,time,sizeof(time));}
  // Without GPS, the clock set from the update server's Date header keeps the time.
  else if(NetCheck::clockValid){tm gmt{};time_t now=::time(nullptr);gmtime_r(&now,&gmt);const int minutes=(gmt.tm_hour*60+gmt.tm_min+utcOffsetMinutes+1440)%1440;formatLocalClock(minutes,time,sizeof(time));}
  tft.drawString(time,8,6,1);const auto state=gpsConnection();const int x=(screenWidth()-168)/2;
  tft.setTextColor(state==ReceiverStatus::State::Locked?C_TEXT:C_ALERT,C_BG);tft.drawString(ReceiverStatus::label(state),x,7,1);
  const unsigned bars=ReceiverStatus::bars(state,gpsNavigation.satellites(),gpsNavigation.hdop());
  // GPS: satellite glyph, with three bars for signal strength (4 receiver levels mapped to 3).
  const uint16_t satColor=state==ReceiverStatus::State::Locked?C_TEXT:C_MUTED;
  if(smallStatusIcons)drawSatelliteIcon(x+104,8,satColor);
  else drawSatelliteIconLarge(x+100,2,satColor);
  const unsigned gpsLevel=(bars*3+3)/4;
  for(unsigned i=0;i<3;++i)tft.fillRoundRect(x+128+i*4,19-(i+1)*3,3,(i+1)*3,1,i<gpsLevel?C_GOOD:C_MUTED);
  // Wi-Fi logo appears only while connected; its arcs show signal strength.
  const unsigned wifi=WifiLink::bars();
  // Wi-Fi logo whenever the radio is on; arcs fill with signal strength (none when not joined).
  if(WifiLink::state.enabled)drawWifiIcon(x+156,6,wifi,wifi?C_GOOD:C_MUTED);
  char battery[12];if(usbPowerPresent)snprintf(battery,sizeof(battery),"USB");else if(batteryPercent>=0)snprintf(battery,sizeof(battery),"%.0f%%",batteryPercent);else snprintf(battery,sizeof(battery),"--");
  tft.setTextColor(C_TEXT,C_BG);tft.drawRightString(battery,screenWidth()-36,7,1);
  const int bx=screenWidth()-29;tft.drawRoundRect(bx,6,20,12,2,C_TEXT);tft.fillRect(bx+21,10,2,5,C_TEXT);
  if(batteryPercent>=0)tft.fillRect(bx+2,8,(int)(16*constrain(batteryPercent,0.0f,100.0f)/100),8,batteryPercent<=CONFIG_LOW_BATTERY_PERCENT?C_ALERT:C_GOOD);
  tft.setContentOffset(saved);
}
void pollTopBar(){
  static uint32_t checked=0,last=UINT32_MAX;const uint32_t now=millis();if(now-checked<1000)return;checked=now;
  GpsNavigation::Utc utc;const unsigned minute=gpsNavigation.utc(utc)?utc.hour*60+utc.minute:2047;
  const auto state=gpsConnection();const unsigned bars=ReceiverStatus::bars(state,gpsNavigation.satellites(),gpsNavigation.hdop());
  const unsigned battery=batteryPercent>=0?(unsigned)roundf(batteryPercent):127;
  const uint32_t key=minute|(uint32_t(state)<<11)|(bars<<14)|(battery<<17)|(uint32_t(usbPowerPresent)<<25)|(uint32_t(WifiLink::bars())<<26);
  if(key!=last){last=key;if(statusBarHeight())screenDirty=true;}
}

void showNotice(const char *text) {
  snprintf(notice, sizeof(notice), "%s", text);
  noticeUntil = millis() + 4000UL;
  screenDirty = true;
}

// ---- Modal alert dialog --------------------------------------------------
// showAlert() opens a centered rectangle with a title, a message and up to
// three buttons. A button runs its callback (nullptr is allowed) and closes the
// dialog. With no buttons it shows a single "Done". The box is sized from the
// live screen size, so it works in portrait and landscape. Taps outside the
// buttons are ignored while the dialog is open.
//
// Example:
//   static void openCameraList() { ... }
//   const AlertButton actions[] = {{"Open list", openCameraList}, {"Later", nullptr}};
//   showAlert("Camera nearby", "Speed camera 300 m ahead.", actions, 2);
struct AlertButton {
  const char *label;
  void (*action)();
};
constexpr uint8_t kAlertMaxButtons = 3;
constexpr uint8_t kAlertMessageLines = 3;
constexpr size_t kAlertLineBytes = 96;  // holds a full message line; was 48 and cut text at 47 chars
constexpr int16_t kAlertMaxWidth = 380;
struct AlertDialog {
  bool active = false;
  char title[32] = {0};
  char message[128] = {0};
  uint8_t count = 0;
  char labels[kAlertMaxButtons][24] = {};
  void (*actions[kAlertMaxButtons])() = {nullptr, nullptr, nullptr};
};
AlertDialog alertDialog;

struct AlertLayout {
  int16_t x, y, w, h;
  int16_t titleY, messageY, buttonY, buttonH;
};
AlertLayout alertLayout() {
  AlertLayout l{};
  const int16_t buttonH = gloveControls ? 56 : 42;
  const int16_t lineH = 18;
  l.w = min<int16_t>(screenWidth() - 24, kAlertMaxWidth);
  l.h = 12 + 28 + kAlertMessageLines * lineH + 12 + buttonH + 12;
  l.x = (screenWidth() - l.w) / 2;
  l.y = max<int16_t>(8, (screenHeight() - l.h) / 2);
  l.titleY = l.y + 12;
  l.messageY = l.titleY + 28;
  l.buttonH = buttonH;
  l.buttonY = l.y + l.h - 12 - buttonH;
  return l;
}
void alertButtonRect(const AlertLayout &l, uint8_t index, int16_t &x, int16_t &w) {
  const int16_t gap = 8;
  const int16_t count = alertDialog.count ? alertDialog.count : 1;
  const int16_t inner = l.w - 24;
  w = (inner - gap * (count - 1)) / count;
  x = l.x + 12 + index * (w + gap);
}
void closeAlert() {
  alertDialog.active = false;
  screenDirty = true;
  touchGuard.lock(millis());
}
void showAlert(const char *title, const char *message,
               const AlertButton *buttons = nullptr, uint8_t count = 0) {
  static const AlertButton done{"Done", nullptr};
  if (!buttons || count == 0) {
    buttons = &done;
    count = 1;
  }
  if (count > kAlertMaxButtons) count = kAlertMaxButtons;
  snprintf(alertDialog.title, sizeof(alertDialog.title), "%s", title ? title : "");
  snprintf(alertDialog.message, sizeof(alertDialog.message), "%s", message ? message : "");
  alertDialog.count = count;
  for (uint8_t i = 0; i < count; ++i) {
    snprintf(alertDialog.labels[i], sizeof(alertDialog.labels[i]), "%s", buttons[i].label);
    alertDialog.actions[i] = buttons[i].action;
  }
  alertDialog.active = true;
  screenDirty = true;
}
// Word-wraps text into lines of at most `width` pixels (font 2). Words longer
// than a line are cut by drawFittedText. Returns the number of lines used.
uint8_t wrapAlertText(const char *text, int16_t width, char lines[][kAlertLineBytes], uint8_t maxLines) {
  uint8_t used = 0;
  char current[kAlertLineBytes] = {0};
  const char *p = text;
  while (*p && used < maxLines) {
    while (*p == ' ') ++p;
    if (!*p) break;
    char word[kAlertLineBytes];
    size_t n = 0;
    while (*p && *p != ' ' && n + 1 < sizeof(word)) word[n++] = *p++;
    word[n] = 0;
    char candidate[kAlertLineBytes];
    if (current[0]) snprintf(candidate, sizeof(candidate), "%s %s", current, word);
    else snprintf(candidate, sizeof(candidate), "%s", word);
    if (tft.textWidth(candidate, 2) <= width || !current[0]) {
      snprintf(current, sizeof(current), "%s", candidate);
    } else {
      snprintf(lines[used++], kAlertLineBytes, "%s", current);
      snprintf(current, sizeof(current), "%s", word);
    }
  }
  if (current[0] && used < maxLines) snprintf(lines[used++], kAlertLineBytes, "%s", current);
  return used;
}
void drawAlertDialog() {
  if (!alertDialog.active) return;
  const AlertLayout l = alertLayout();
  tft.fillRoundRect(l.x, l.y, l.w, l.h, 10, C_CARD);
  tft.drawRoundRect(l.x, l.y, l.w, l.h, 10, C_MUTED);
  tft.setTextColor(C_TEXT, C_CARD);
  drawFittedText(alertDialog.title, l.x + 12, l.titleY, l.w - 24, 2);
  char lines[kAlertMessageLines][kAlertLineBytes];
  const uint8_t n = wrapAlertText(alertDialog.message, l.w - 24, lines, kAlertMessageLines);
  tft.setTextColor(C_MUTED, C_CARD);
  for (uint8_t i = 0; i < n; ++i) drawFittedText(lines[i], l.x + 12, l.messageY + i * 18, l.w - 24, 2);
  for (uint8_t i = 0; i < alertDialog.count; ++i) {
    int16_t bx, bw;
    alertButtonRect(l, i, bx, bw);
    // Labels are fitted to the button, so "Retry connection" fits in a three-button row.
    roundedButton(bx, l.buttonY, bw, l.buttonH, "", C_BG);
    tft.setTextColor(C_TEXT, C_BG);
    const int16_t textW = min<int16_t>(tft.textWidth(alertDialog.labels[i], 2), bw - 8);
    drawFittedText(alertDialog.labels[i], bx + (bw - textW) / 2, l.buttonY + (l.buttonH - 16) / 2, bw - 8, 2);
  }
}
void handleAlertTouch(int16_t x, int16_t y) {
  const AlertLayout l = alertLayout();
  for (uint8_t i = 0; i < alertDialog.count; ++i) {
    int16_t bx, bw;
    alertButtonRect(l, i, bx, bw);
    if (x >= bx && x < bx + bw && y >= l.buttonY && y < l.buttonY + l.buttonH) {
      void (*action)() = alertDialog.actions[i];
      closeAlert();
      if (action) action();
      return;
    }
  }
}
bool routingCachePaused=false;
void pauseMapCacheForRouting(bool paused){
  if(routingCachePaused==paused)return;
  maps.enableCache(paused?0:CONFIG_MAP_CACHE_BYTES);routingCachePaused=paused;
}
void stopNavigation(){
  navSession.stop();voice.stop();roadRouter.clear();roadFix={};roadProgress=NAN;
  pauseMapCacheForRouting(false);
  roadOffSince=0;roadOffRoute=roadArrived=false;
  voiceWarned=endSpoken=false;
  routeFollowing=false;navigation.backtrackActive=false;offRouteSince=0;offRouteAlert=false;
  screenDirty=true;
}
void openHome(){page=Page::Home;sidebarOpen=false;mapGesture.active=false;lastMapTap=0;screenDirty=true;}
void previewDestination(const GeoPoint &point,const char *name){
  stopNavigation();destination.active=true;destination.point=point;snprintf(destination.name,sizeof(destination.name),"%s",name);
  view.center=point;following=false;page=Page::Map;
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
// The Device page has two action buttons above its pager, so its list stops higher.
uint8_t devicePageSize() { return (screenHeight() - 160) / listRowHeight(); }
void pageHeader(const char *title) {
  tft.fillScreen(C_BG);
  // The back area remains glove sized even when the label is compact.
  const Page back=page==Page::Device?deviceReturn:page==Page::Settings?mapSettingsReturn:page==Page::Layers?Page::Map:page==Page::Navigate?navigationReturn:appReturn;
  const bool radioSubpage=page>Page::Radio&&page<=Page::RadioConnect;
  tft.setTextColor(C_TEXT,C_BG); tft.drawString(radioSubpage||page==Page::Options||page==Page::Editor||page==Page::Coordinates||page==Page::GpsSettings||page==Page::NumberPad||page==Page::HealthDetails?"< Back":back==Page::Home?"< Home":back==Page::Map?"< Map":"< Back",12,16,2);
  tft.setTextDatum(TL_DATUM);
  const int16_t titleWidth=screenWidth()-126;
  drawFittedText(title,114,16,titleWidth,2);
}
void listPagerSized(uint8_t offset,uint16_t total,uint8_t size) {
  char label[24]; snprintf(label,sizeof(label),"%u-%u / %u",offset+1,
      (unsigned)min((uint16_t)(offset+size),total),(unsigned)total);
  roundedButton(10,screenHeight()-48,72,40,"Prev");
  roundedButton(screenWidth()-82,screenHeight()-48,72,40,"Next");
  tft.setTextColor(C_MUTED,C_BG); tft.drawCentreString(label,screenWidth()/2,screenHeight()-34,2);
}
void listPager(uint8_t offset,uint16_t total) { listPagerSized(offset,total,listPageSize()); }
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
  if(view.metersPerPixel>=18.0f)return; // overview first: no dense labels at wide zoom
  if(!name[0]||ctx.labelCount>=MapQuality::labelLimit(mapQuality)||x<5||y<(gloveControls?96:76)||y>screenHeight()-90)return;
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
  NavigatorDisplay &d = *ctx->display;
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
      ctx->polygonLeft=ctx->polygonTop=1.0e12f;ctx->polygonRight=ctx->polygonBottom=-1.0e12f;
      ctx->polygonArea=ctx->polygonLatMoment=ctx->polygonLonMoment=0;
    }
    float previousX=0,previousY=0;
    for(uint16_t i=0;i<count;++i){
      float x,y;MapInteraction::project(points[i],*ctx->view,screenWidth(),screenHeight(),x,y);
      ctx->polygonLeft=min(ctx->polygonLeft,x);ctx->polygonRight=max(ctx->polygonRight,x);
      ctx->polygonTop=min(ctx->polygonTop,y);ctx->polygonBottom=max(ctx->polygonBottom,y);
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
      if(view.metersPerPixel>=18.0f&&
         ctx->polygonRight-ctx->polygonLeft<3&&ctx->polygonBottom-ctx->polygonTop<3)return true;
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
    // Keep chunk endpoints, points, trails and hazards exact. Skip only tiny
    // decorative line segments at lower quality; never simplify polygon rings.
    const uint8_t pixels=view.metersPerPixel>=18.0f?4:MapQuality::linePixels(mapQuality);
    if(i&&i+1<count&&geometry.kind==GeometryKind::Line&&pixels&&
       type!=FeatureType::Trail&&type!=FeatureType::Hazard&&
       abs(x-oldX)<pixels&&abs(y-oldY)<pixels)continue;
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
  tft.setTextDatum(TL_DATUM);
  const int16_t textWidth=tft.textWidth(label,2);
  drawFittedText(label,x+max((int16_t)8,(int16_t)((w-textWidth)/2)),y+(h-16)/2,w-16);
}

void toggleRow(int16_t y,const char *label,bool on){
  const int16_t h=listRowHeight()-4,w=gloveControls?60:50,sh=gloveControls?32:28;
  tft.fillRoundRect(10,y,screenWidth()-20,h,8,C_CARD);
  tft.setTextColor(C_TEXT,C_CARD);drawFittedText(label,20,y+(h-16)/2,screenWidth()-w-52);
  const int16_t x=screenWidth()-w-20,sy=y+(h-sh)/2;
  tft.fillRoundRect(x,sy,w,sh,sh/2,on?C_GOOD:C_MUTED);
  tft.fillCircle(on?x+w-sh/2:x+sh/2,sy+sh/2,sh/2-3,theme==2?C_TEXT:0xFFFF);
}

void setBacklight() {
#if CONFIG_BACKLIGHT_PIN >= 0
  const uint8_t brightness = driveProfiles.active!=Drive::Profiles::Kind::None?
    min(driveProfiles.brightness(),(uint8_t)(lowPowerMode?90:255)):
    theme ? (lowPowerMode ? 24 : 55) : (lowPowerMode ? 90 : CONFIG_BACKLIGHT_BRIGHTNESS);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  static bool attached=false;
  if(!attached)attached=ledcAttach(CONFIG_BACKLIGHT_PIN,CONFIG_BACKLIGHT_PWM_HZ,8);
  ledcWrite(CONFIG_BACKLIGHT_PIN, brightness);
#else
  ledcSetup(0, CONFIG_BACKLIGHT_PWM_HZ, 8);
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
  voiceEnabled=preferences.getBool("voice",true);voiceVolume=min((uint8_t)100,preferences.getUChar("volume",60));
  cameraWarnings=preferences.getBool("cameras",true);cameraSound=preferences.getBool("cameraSound",true);
  showMapsStatusBar=preferences.getBool("mapsTopBar",true);showWaypointLabels=preferences.getBool("wpLabels",true);favoritesFirst=preferences.getBool("wpFavFirst",true);
  driveProfiles.mode=(Drive::Profiles::Mode)min((uint8_t)4,preferences.getUChar("drvProfile",0));
  directionAware=preferences.getBool("drvDirection",true);speedAssistant=preferences.getBool("drvSpeed",true);
  driveFences.enabled=preferences.getBool("drvFences",true);
  driveFences.newRadius=preferences.getFloat("drvFenceRadius",250);if(!isfinite(driveFences.newRadius)||driveFences.newRadius<25||driveFences.newRadius>10000)driveFences.newRadius=250;
  driveDashboard.layout=preferences.getUChar("drvLayout",0);driveDashboard.favorites=preferences.getUChar("drvFavorites",63);
  for(unsigned i=0;i<4;++i){char key[12];snprintf(key,sizeof(key),"drvWidget%u",i);driveDashboard.widgets[i]=preferences.getUChar(key,driveDashboard.widgets[i]);}
  driveDashboard.sanitize();
  meshRxPin=preferences.getChar("meshRX",CONFIG_MESH_RX_PIN);meshTxPin=preferences.getChar("meshTX",CONFIG_MESH_TX_PIN);
  if(!GpsPins::pair(meshRxPin,meshTxPin)||meshTxPin<0){meshRxPin=CONFIG_MESH_RX_PIN;meshTxPin=CONFIG_MESH_TX_PIN;}
  meshBaud=preferences.getUInt("meshBaud",CONFIG_MESH_BAUD);
  bool meshKnownBaud=false;for(auto rate:UiOptions::bauds)if(meshBaud==rate)meshKnownBaud=true;if(!meshKnownBaud)meshBaud=CONFIG_MESH_BAUD;
  meshChannel=min((uint8_t)7,preferences.getUChar("meshChan",0));meshSaveHistory=preferences.getBool("meshLog",false);
  const GeoPoint saved{preferences.getInt("lastLat",CONFIG_DEFAULT_LAT_E6),preferences.getInt("lastLon",CONFIG_DEFAULT_LON_E6)};
  if(saved.latE6>=-90000000&&saved.latE6<=90000000&&saved.lonE6>=-180000000&&saved.lonE6<=180000000)view.center=saved;
  gpsRxPin=preferences.getChar("gpsRX",CONFIG_GPS_RX_PIN);gpsTxPin=preferences.getChar("gpsTX",CONFIG_GPS_TX_PIN);
  if(!GpsPins::pair(gpsRxPin,gpsTxPin)){gpsRxPin=CONFIG_GPS_RX_PIN;gpsTxPin=CONFIG_GPS_TX_PIN;}
  gpsAutoBaud=preferences.getBool("gpsAuto",CONFIG_GPS_AUTO_DETECT);
  gpsViaGateway=CONFIG_MESH_EXTERNAL_NODE_ENABLED&&preferences.getBool("gpsGateway",CONFIG_GPS_SOURCE_GATEWAY);
  gpsCommands=preferences.getBool("gpsCmd",false)&&gpsTxPin>=0;
  gpsPreferredBaud=preferences.getUInt("gpsPref",CONFIG_GPS_BAUD);
  bool knownBaud=false;for(auto baud:UiOptions::bauds)if(baud==gpsPreferredBaud)knownBaud=true;
  if(!knownBaud)gpsPreferredBaud=CONFIG_GPS_BAUD;
  gpsReceiverBaud=gpsPreferredBaud;
  gpsRequestedHz=preferences.getUChar("gpsHz",1);
  if(gpsRequestedHz!=1&&gpsRequestedHz!=2&&gpsRequestedHz!=5&&gpsRequestedHz!=10)gpsRequestedHz=1;
  gpsGnss=min((uint8_t)2,preferences.getUChar("gpsGNSS",0));gpsPower=min((uint8_t)1,preferences.getUChar("gpsPwr",0));
  imperialUnits = preferences.getBool("imperial", CONFIG_DEFAULT_IMPERIAL_UNITS);
  lowPowerMode = preferences.getBool("lowpower", CONFIG_DEFAULT_LOW_POWER);
  gloveControls = preferences.getBool("gloves", CONFIG_DEFAULT_GLOVE_CONTROLS);
  clock24Hour = preferences.getBool("clock24", false);
  wifiAtBoot = preferences.getBool("wifiBoot", false);
  lowDataMode = preferences.getBool("lowData", false);
  smallStatusIcons = preferences.getBool("smallIcons", false);
  autoZone = preferences.getBool("autoZone", true);
  WifiLink::loadSaved(preferences);
  mapQuality = MapQuality::normalized(preferences.getUChar("quality",CONFIG_DEFAULT_MAP_QUALITY));
  theme=min((uint8_t)2,preferences.getUChar("theme",0));
  driveManualTheme=theme;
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
  preferences.putBool("voice",voiceEnabled);preferences.putUChar("volume",voiceVolume);
  preferences.putBool("cameras",cameraWarnings);preferences.putBool("cameraSound",cameraSound);
  preferences.putBool("mapsTopBar",showMapsStatusBar);preferences.putBool("wpLabels",showWaypointLabels);preferences.putBool("wpFavFirst",favoritesFirst);
  preferences.putUChar("drvProfile",(uint8_t)driveProfiles.mode);
  preferences.putBool("drvDirection",directionAware);preferences.putBool("drvSpeed",speedAssistant);preferences.putBool("drvFences",driveFences.enabled);
  preferences.putFloat("drvFenceRadius",driveFences.newRadius);
  preferences.putUChar("drvLayout",driveDashboard.layout);preferences.putUChar("drvFavorites",driveDashboard.favorites);
  for(unsigned i=0;i<4;++i){char key[12];snprintf(key,sizeof(key),"drvWidget%u",i);preferences.putUChar(key,driveDashboard.widgets[i]);}
  preferences.putChar("meshRX",meshRxPin);preferences.putChar("meshTX",meshTxPin);preferences.putUInt("meshBaud",meshBaud);
  preferences.putUChar("meshChan",meshChannel);preferences.putBool("meshLog",meshSaveHistory);
  preferences.putChar("gpsRX",gpsRxPin);preferences.putChar("gpsTX",gpsTxPin);
  preferences.putBool("gpsGateway",gpsViaGateway);
  preferences.putBool("gpsAuto",gpsAutoBaud);preferences.putBool("gpsCmd",gpsCommands);
  preferences.putUInt("gpsPref",gpsPreferredBaud);
  preferences.putUChar("gpsHz",gpsRequestedHz);preferences.putUChar("gpsGNSS",gpsGnss);preferences.putUChar("gpsPwr",gpsPower);
  preferences.putUChar("quality",mapQuality);
  preferences.putBool("imperial", imperialUnits);
  preferences.putBool("lowpower", lowPowerMode);
  preferences.putBool("gloves", gloveControls);
  preferences.putBool("clock24", clock24Hour);
  preferences.putBool("wifiBoot", wifiAtBoot);
  preferences.putBool("lowData", lowDataMode);
  preferences.putBool("smallIcons", smallStatusIcons);
  preferences.putBool("autoZone", autoZone);
  preferences.putUChar("theme",driveProfiles.mode==Drive::Profiles::Mode::Manual?theme:driveManualTheme);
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
  // Guidance belongs to the live GPS fix, never the draggable viewport center.
  if(gpsHasFix&&!navSession.road()){int16_t fromX,fromY;project(lastGpsPoint,view,fromX,fromY);tft.drawLine(fromX,fromY,x,y,C_ALERT);}
  tft.fillCircle(x, y, 7, C_BLUE); tft.fillCircle(x, y, 3, C_CARD);
  const int16_t h=gloveControls?56:38,yPanel=screenHeight()-(gloveControls?60:49);
  const int16_t panelX=62,panelWidth=screenWidth()-108-panelX;
  tft.fillRoundRect(12,yPanel,44,h,8,C_ALERT);
  tft.drawLine(27,yPanel+h/2-6,41,yPanel+h/2+6,0xFFFF);
  tft.drawLine(27,yPanel+h/2+6,41,yPanel+h/2-6,0xFFFF);
  tft.fillRoundRect(panelX,yPanel,panelWidth,h,8,C_CARD);
  char message[40];
  const float meters = navSession.road()&&roadFix.valid?roadFix.remaining:destinationDistanceMeters();
  if (gpsHasFix) {
    char distance[16]; formatDistance(meters, distance, sizeof(distance));
    snprintf(message, sizeof(message), "%s", distance);
    if(navSession.road()&&roadFix.valid){
      const unsigned minutes=(unsigned)ceilf(roadFix.remaining/(navSession.mode()==NavigationSession::Mode::Driving?11.1f:1.25f)/60);
      snprintf(message,sizeof(message),"%s / ~%u min",distance,minutes);
    }
  }
  else snprintf(message, sizeof(message), "No fresh GPS fix");
  tft.setTextColor(C_TEXT,C_CARD);drawFittedText(destination.name,panelX+6,yPanel+3,panelWidth-12);
  tft.setTextColor(C_MUTED,C_CARD);drawFittedText(message,panelX+6,yPanel+23,panelWidth-12,1);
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
  if(navSession.road()&&roadRouter.state()==OfflineRouter::State::Ready){
    const auto *path=roadRouter.vertices();
    for(uint32_t i=1;i<roadRouter.count();++i){
      if((i&255)==0)BackgroundService::run();const GeoPoint line[]={path[i-1].point,path[i].point};drawGeoPath(line,2,C_BLUE,5);
    }
  }
  if (routeLoaded) {
    const GeoPoint northwest=MapInteraction::pointAtScreen(view,-5,-5,screenWidth(),screenHeight());
    const GeoPoint southeast=MapInteraction::pointAtScreen(view,screenWidth()+5,screenHeight()+5,screenWidth(),screenHeight());
    const int32_t west=northwest.lonE6<=southeast.lonE6?northwest.lonE6:-180000000L;
    const int32_t east=northwest.lonE6<=southeast.lonE6?southeast.lonE6:180000000L;
    if(!navigation.visitRouteSegments(southeast.latE6,west,northwest.latE6,east,drawOriginalRouteSegment,nullptr)){
      routeLoaded=false;stopNavigation();showNotice("Route data unavailable - reload GPX");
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
  if(navSession.road()){
    const int16_t y=gloveControls?58:42,h=gloveControls?80:70;
    const bool paused=!gpsHasFix||gpsPositionRejected;
    const uint16_t fill=theme==2?C_CARD:paused||roadOffRoute?C_ALERT:C_GOOD;
    tft.fillRoundRect(8,y,screenWidth()-16,h,10,fill);tft.setTextColor(theme==2?C_TEXT:0xFFFF,fill);
    if(paused){drawFittedText("GPS unavailable - guidance paused",20,y+12,screenWidth()-40);return;}
    if(roadOffRoute){drawFittedText("Off route - stop safely to recalculate",20,y+12,screenWidth()-40);return;}
    if(!roadFix.valid)return;
    char d[24];formatDistance(roadFix.toTurn,d,sizeof(d));
    const auto &cue=roadRouter.cue(roadFix.cue);
    const char *text=roadArrived?(roadRouter.endOffset()>30?"Road/path ends near destination":"You have arrived"):OfflineRouter::turnText(cue.turn);
    drawFittedText(text,20,y+8,screenWidth()-40,2);tft.drawString(d,20,y+29,4);
    drawFittedText(roadRouter.cueName(roadFix.cue),100,y+42,screenWidth()-128,2);
    return;
  }
  char text[80]{};
  if (navSession.active()&&navigation.backtrackActive && gpsHasFix) {
    char d[20]; formatDistance(navigation.backtrackRemaining(lastGpsPoint),d,sizeof(d));
    snprintf(text,sizeof(text),"Backtrack: %s to %s",d,navigation.backtrackSegmentOnly()?"gap":"start");
  } else if (navSession.active()&&routeFollowing && routeLoaded && gpsHasFix) {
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
    if(waypointMoving&&i==waypointSelected)continue;
    const auto &w=navigation.waypoints[i];
    int16_t x,y; project(w.point,view,x,y);
    if (x<0||x>=screenWidth()||y<36||y>=screenHeight()) continue;
    const uint16_t color=w.type==NavigationData::WaypointType::Hazard?C_ALERT:w.favorite?C_MAJOR_ROAD:C_BLUE;
    tft.fillCircle(x,y,5,color); tft.drawCircle(x,y,6,C_CARD);
    if(showWaypointLabels){tft.setTextColor(C_TEXT);drawFittedText(w.label,x+8,y-5,min((int16_t)120,(int16_t)(screenWidth()-x-12)),1);}
  }
  if (navigation.homeValid&&!(waypointMoving&&waypointSelected<navigation.waypointCount&&navigation.waypoints[waypointSelected].type==NavigationData::WaypointType::Home)) {
    int16_t x,y; project(navigation.home.point,view,x,y);
    tft.drawTriangle(x,y-8,x-8,y+2,x+8,y+2,C_MAJOR_ROAD);
    tft.drawRect(x-5,y+2,10,8,C_MAJOR_ROAD);
  }
}
const uint8_t kMenuCount=16;
const char *menuLabel(uint8_t index) {
  static const char *labels[]={"Map settings","Layers","Waypoints","GPX navigation","Backtrack",
    "Save map bookmark","Open bookmarks","Elevation / profile","Compass","GPS / battery",
    "Weather","Emergency / home","New hike (archive track)","Phone settings","Legend","Home screen"};
  if (index==3 && routeFollowing) return "End navigation";
  if (index==4 && navigation.backtrackActive) return "Stop backtrack";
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
void cameraStatus(char *text,size_t size){
  if(!cameraWarnings)snprintf(text,size,"Camera warnings off");
  else if(!gpsHasFix||gpsPositionRejected)snprintf(text,size,"Camera alerts: waiting for GPS");
  else if(!sdReady||cameraAlerts.failed)snprintf(text,size,"Camera data unavailable / read error");
  else if(!cameraAlerts.available)snprintf(text,size,"Camera database loading / missing");
  else if(cameraAlerts.warning>=0){
    char d[24];formatDistance(cameraAlerts.meters[cameraAlerts.warning],d,sizeof(d));
    snprintf(text,size,"%s nearby: %s",cameraAlerts.visible[cameraAlerts.warning].speed?"Speed camera":"ALPR",d);
  }else if(cameraAlerts.overflow)snprintf(text,size,"Dense area: nearest 64 retained");
  else snprintf(text,size,"No nearby camera in loaded data");
}
constexpr uint32_t kMapFrameBudgetMs=120;
void renderMap() {
  const uint32_t started=millis();
  static bool cached=false;
  static MapView cachedView{};
  static LayerSettings cachedLayers{};
  static uint8_t cachedQuality=0,cachedTheme=0,cachedRotation=0;
  static bool cachedImperial=false,cachedGloves=false;
  static uint32_t cachedGeneration=0;
  static int cachedOffset=-1;
  const bool cacheHit=cached&&sdReady&&cachedGeneration==maps.cacheGeneration()&&cachedView.center.latE6==view.center.latE6&&
      cachedView.center.lonE6==view.center.lonE6&&cachedView.metersPerPixel==view.metersPerPixel&&
      !memcmp(&cachedLayers,&layers,sizeof(layers))&&cachedQuality==mapQuality&&cachedTheme==theme&&
      cachedRotation==screenRotation&&cachedOffset==tft.contentOffset()&&cachedImperial==imperialUnits&&cachedGloves==gloveControls&&
      tft.restoreMapBackground();
  static RenderContext context{};context.display=&tft;context.view=&view;context.labelCount=0;
  bool validMap=cacheHit;
  if(!cacheHit){
    tft.fillScreen(C_BG);
    // At regional zoom show only major roads and water, rather than processing
    // optional detail/labels before the useful overview is visible.
    const uint8_t detailZoom=view.metersPerPixel>=18.0f?1:zoomLevel(view);
    // A frame stops after kMapFrameBudgetMs so touches are answered during a slow load.
    MapStore::frameDeadline=millis()+kMapFrameBudgetMs;
    validMap=sdReady&&maps.visitVisible(view,layers,drawFeature,&context,screenWidth(),screenHeight(),detailZoom,mapQuality,view.metersPerPixel>=18.0f);
    MapStore::frameDeadline=0;
    if(maps.truncated()){validMap=false;screenDirty=true;}  // a partial map is not cached; draw the rest next frame
  }
  tft.setTextColor(C_TEXT);tft.setTextSize(1);
  for(uint8_t i=0;i<context.labelCount;++i){const auto &l=context.labels[i];tft.drawString(l.text,l.x,l.y,2);}
  if(!cacheHit){
    cached=validMap&&tft.saveMapBackground();cachedView=view;cachedLayers=layers;
    cachedQuality=mapQuality;cachedTheme=theme;cachedRotation=screenRotation;
    cachedImperial=imperialUnits;cachedGloves=gloveControls;
    cachedGeneration=maps.cacheGeneration();cachedOffset=tft.contentOffset();
  }
  const uint32_t baseMapMs=millis()-started;
  drawRouteAndBreadcrumbs(); drawSavedWaypoints(); drawDestination(); drawBlueDot(); drawScale();
  if(cameraWarnings&&gpsHasFix&&!gpsPositionRejected){
    for(unsigned i=0;i<cameraAlerts.count;++i){
      const auto &c=cameraAlerts.visible[i];int16_t cx,cy;
      project({(int32_t)lround(c.lat*1e6),(int32_t)lround(c.lon*1e6)},view,cx,cy);
      if(cx<8||cy<48||cx>screenWidth()-8||cy>screenHeight()-60)continue;
      tft.fillCircle(cx,cy,7,C_ALERT);tft.setTextColor(C_CARD,C_ALERT);tft.drawCentreString(c.speed?"S":"F",cx,cy-5,1);
    }
  }
  hamburgerButton(); roundedButton(48,8,isPortrait()?80:112,gloveControls?44:26,"Search");
  drawTrailGuidance();
  // Waiting for GPS is a dialog, shown once per waiting period and closed
  // automatically when a trusted fix arrives. Other camera states stay in the bar.
  static const char kCameraAlertTitle[] = "Camera alerts";
  const bool waitingForGps=cameraWarnings&&(!gpsHasFix||gpsPositionRejected);
  static bool gpsWaitShown=false;
  if(waitingForGps){
    if(!gpsWaitShown){
      gpsWaitShown=true;
      showAlert(kCameraAlertTitle,"Waiting for a fresh GPS fix.");
    }
  }else if(gpsWaitShown){
    gpsWaitShown=false;
    if(alertDialog.active&&strcmp(alertDialog.title,kCameraAlertTitle)==0)closeAlert();
  }
  if(cameraWarnings){
    const bool near=cameraAlerts.warning>=0;
    if(!waitingForGps&&(near||!cameraAlerts.available||cameraAlerts.overflow)){
      char message[96];cameraStatus(message,sizeof(message));
      // Below navigation guidance, rather than painting over it in glove mode.
      const int16_t cy=navSession.active()?(gloveControls?144:118):76;
      tft.fillRoundRect(8,cy,screenWidth()-16,28,6,C_CARD);tft.setTextColor(near?C_ALERT:C_TEXT,C_CARD);drawFittedText(message,16,cy+7,screenWidth()-32,2);
    }
  }
  const int16_t size=touchTargetSize(),x=screenWidth()-size-8;
  const int16_t y=screenHeight()-(gloveControls?196:158);
  roundedButton(x,y,size,gloveControls?58:38,"+");
  roundedButton(x,y+(gloveControls?64:42),size,gloveControls?58:38,"-");
  locationButton(x-(gloveControls?70:54),y+(gloveControls?64:42),size,gloveControls?58:38);
  roundedButton(screenWidth()-100,screenHeight()-(gloveControls?60:44),92,gloveControls?56:40,
      navSession.active()?"End":destination.active?"Navigate":"SOS",navSession.active()?C_ALERT:C_CARD);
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
  else {tft.setTextColor(C_MUTED,C_BG);tft.drawString("(c) OpenStreetMap",12,screenHeight()-9,1);}
  drawWaypointMove();
  Serial.printf("[MAP] quality=%u cache=%s SD+map=%lu ms overlays=%lu ms\n",mapQuality,cacheHit?"hit":"miss",
                (unsigned long)baseMapMs,(unsigned long)(millis()-started-baseMapMs));
}
struct SettingLine {const char *label; bool LayerSettings::*field;};
constexpr SettingLine kSettings[]={
  {"Contour lines",&LayerSettings::contours},{"Street names",&LayerSettings::streetNames},
  {"Trails",&LayerSettings::trails},{"River names",&LayerSettings::riverNames},
  {"Bodies of water",&LayerSettings::water},{"County / boundaries",&LayerSettings::countyLines},
  {"Mountains",&LayerSettings::mountains},{"Summits",&LayerSettings::summits},
  {"Parks",&LayerSettings::parks},{"Railways",&LayerSettings::railways},
  {"Buildings / place dots",&LayerSettings::buildings},{"Terrain hazards",&LayerSettings::hazards}
};
constexpr uint8_t kLayerCount=sizeof(kSettings)/sizeof(kSettings[0]);
constexpr uint8_t kSettingCount=3;
constexpr uint8_t kMapSettingIds[]={0,2,7}; // quality, units, track recording
void renderLayers(){
  pageHeader("Layers");
  for(uint8_t row=0;row<listPageSize()&&settingsOffset+row<kLayerCount;++row){
    const auto &setting=kSettings[settingsOffset+row];
    toggleRow(50+row*listRowHeight(),setting.label,layers.*(setting.field));
  }
  listPager(settingsOffset,kLayerCount);
}
void renderSettings() {
  pageHeader("Map settings");
  for(uint8_t row=0;row<listPageSize() && settingsOffset+row<kSettingCount;++row) {
    uint8_t i=kMapSettingIds[settingsOffset+row];
    if(i==0){
      const int16_t y=50+row*listRowHeight(),left=24,right=screenWidth()-24;
      tft.fillRoundRect(10,y,screenWidth()-20,listRowHeight()-4,8,C_CARD);
      char text[48];snprintf(text,sizeof(text),"Quality: %s",MapQuality::name(mapQuality));
      tft.setTextColor(C_TEXT,C_CARD);tft.drawCentreString(text,screenWidth()/2,y+1,2);
      tft.drawString("Fast",left,y+18,1);tft.drawRightString("Full detail",right,y+18,1);
      const int16_t trackY=y+listRowHeight()-14,thumb=left+(right-left)*mapQuality/100;
      tft.drawFastHLine(left,trackY,right-left,C_MUTED);
      tft.drawFastHLine(left,trackY,thumb-left,C_BLUE);
      for(uint8_t step=0;step<5;++step)tft.fillCircle(left+(right-left)*step/4,trackY,2,C_MUTED);
      tft.fillCircle(thumb,trackY,7,C_BLUE);
      continue;
    }
    --i;
    char label[90];
    const int16_t y=50+row*listRowHeight();
    if(i==2||i==3||i==6){
      toggleRow(y,i==2?"Low power":i==3?"Glove controls":"Track recording",i==2?lowPowerMode:i==3?gloveControls:trackRecording);
      continue;
    }
    switch(i) {
      case 0: snprintf(label,sizeof(label),"Orientation: %s",isPortrait()?"Portrait":"Landscape");break;
      case 1: snprintf(label,sizeof(label),"Units: %s",imperialUnits?"Imperial":"Metric");break;
      case 4: snprintf(label,sizeof(label),"Theme: %s",theme==0?"Light":theme==1?"Night":"Red");break;
      case 5: {char zone[64];UiOptions::offsetLabel(utcOffsetMinutes,zone,sizeof(zone));snprintf(label,sizeof(label),"Time: %s",zone);break;}
      default:label[0]=0;break;
    }
    roundedButton(10,y,screenWidth()-20,listRowHeight()-4,label);
    // Chevron communicates a choice list instead of a cycling value.
    tft.fillTriangle(screenWidth()-27,y+15,screenWidth()-17,y+15,screenWidth()-22,y+21,C_MUTED);
  }
  listPager(settingsOffset,kSettingCount);
}
void renderSettingsRoot();
void renderSystemSettings(){renderSettingsRoot();}
void drawAppSymbol(uint8_t app,int16_t cx,int16_t cy,int16_t size,uint16_t ink){
  const int16_t r=size/3;
  switch(app){
    case 0: // Maps: location arrow
      tft.fillTriangle(cx,cy-r,cx-r,cy+r,cx,cy+r/2,ink);tft.fillTriangle(cx,cy-r,cx,cy+r/2,cx+r,cy+r,ink);break;
    case 1: // Waypoint pin
      tft.fillCircle(cx,cy-r/3,r*2/3,ink);tft.fillTriangle(cx-r/2,cy,cx+r/2,cy,cx,cy+r,ink);
      tft.fillCircle(cx,cy-r/3,r/4,theme==2?C_CARD:C_MAJOR_ROAD);break;
    case 2: // Compass
      tft.drawCircle(cx,cy,r,ink);tft.fillTriangle(cx,cy-r+3,cx-r/3,cy+r/2,cx+r/3,cy+r/2,ink);break;
    case 3: // GPS / power
      tft.drawRoundRect(cx-r,cy-r/2,2*r-2,r,3,ink);tft.fillRect(cx+r-1,cy-r/5,3,r*2/5,ink);
      tft.fillTriangle(cx+2,cy-r+1,cx-r/3,cy+1,cx+1,cy+1,ink);tft.fillTriangle(cx-1,cy+r-1,cx+r/3,cy-1,cx-2,cy-1,ink);break;
    case 4: // Daylight
      tft.fillCircle(cx,cy,r/2,ink);
      for(uint8_t i=0;i<8;++i){const float a=i*PI/4;tft.drawLine(cx+int(cosf(a)*r*.72f),cy+int(sinf(a)*r*.72f),cx+int(cosf(a)*r),cy+int(sinf(a)*r),ink);}break;
    case 5: // Settings gear
      tft.drawCircle(cx,cy,r*2/3,ink);tft.drawCircle(cx,cy,r/3,ink);
      for(uint8_t i=0;i<8;++i){const float a=i*PI/4;tft.drawLine(cx+int(cosf(a)*r*.65f),cy+int(sinf(a)*r*.65f),cx+int(cosf(a)*r),cy+int(sinf(a)*r),ink);}break;
    case 6: // Route with endpoints
      tft.drawLine(cx-r,cy+r,cx-r,cy-r/3,ink);tft.drawLine(cx-r,cy-r/3,cx+r,cy-r/3,ink);tft.drawLine(cx+r,cy-r/3,cx+r,cy-r,ink);
      tft.fillCircle(cx-r,cy+r,4,ink);tft.fillCircle(cx+r,cy-r,4,ink);break;
    case 7: // Bookmark ribbon
      tft.drawRect(cx-r*2/3,cy-r,r*4/3,r*3/2,ink);tft.drawLine(cx-r*2/3,cy+r/2,cx,cy+r/6,ink);tft.drawLine(cx+r*2/3,cy+r/2,cx,cy+r/6,ink);break;
    case 8: // Emergency
      tft.fillRect(cx-r/3,cy-r,r*2/3,2*r,ink);tft.fillRect(cx-r,cy-r/3,2*r,r*2/3,ink);break;
    case 9: // Elevation
      tft.drawTriangle(cx-r,cy+r,cx,cy-r,cx+r,cy+r,ink);tft.drawLine(cx-r/3,cy-r/3,cx,cy,ink);tft.drawLine(cx,cy,cx+r/3,cy-r/3,ink);break;
    case 10: // Device chip
      tft.drawRect(cx-r*2/3,cy-r*2/3,r*4/3,r*4/3,ink);
      for(int8_t i=-1;i<=1;++i){const int16_t p=i*r/3;tft.drawLine(cx+p,cy-r,cx+p,cy+r,ink);tft.drawLine(cx-r,cy+p,cx+r,cy+p,ink);}break;
    case 12:
      tft.drawCircle(cx,cy,r,ink);tft.drawLine(cx,cy,cx+r/2,cy-r/2,ink);tft.fillCircle(cx,cy,3,ink);break;
    case 13:
      for(unsigned i=0;i<4;++i)tft.fillRoundRect(cx-r+(i%2)*(r+2),cy-r+(i/2)*(r+2),r-2,r-2,3,ink);break;
    default: // Future mesh app, local placeholder only
      tft.drawTriangle(cx,cy-r,cx-r,cy+r,cx+r,cy+r,ink);
      tft.fillCircle(cx,cy-r,4,ink);tft.fillCircle(cx-r,cy+r,4,ink);tft.fillCircle(cx+r,cy+r,4,ink);break;
  }
}
#include "AppShellUI.h"
void renderHome(){renderLauncher(false);}
void drivingMetric(int x,int y,int w,int h,const char *label,const char *value){
  tft.fillRoundRect(x,y,w,h,10,C_CARD);tft.setTextColor(C_MUTED,C_CARD);
  drawFittedText(label,x+12,y+10,w-24,2);
  tft.setTextColor(C_TEXT,C_CARD);drawFittedText(value,x+12,y+min(38,h/2),w-24,4);
}
#include "DriveToolsUI.h"
void renderDriving(){
  const DrivingDashboard::Layout layout{screenWidth(),screenHeight()};
  const int w=layout.width,top=layout.top(),body=layout.contentHeight(),footer=layout.footer();
  static const char *names[]={"Speed","Cameras","Trip","Radar","Ahead","My dash"};
  tft.fillScreen(C_BG);roundedButton(8,8,68,36,"Home");
  tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString(names[drivingScreen],w/2,18,2);
  if(drivingScreen==2)roundedButton(80,8,60,36,tripResetUntil&&(int32_t)(tripResetUntil-millis())>0?"Again":"Reset");
  roundedButton(w-86,8,78,36,"Tools");
  const bool live=gpsHasFix&&!gpsPositionRejected;
  char text[112],value[48];const float kmph=live?freshGpsSpeedKmph():NAN;
  if(drivingScreen==0){
    const int speedHeight=body*2/3;
    tft.fillRoundRect(8,top,w-16,speedHeight,12,C_CARD);tft.setTextColor(live?C_BLUE:C_MUTED,C_CARD);
    if(isfinite(kmph))snprintf(value,sizeof(value),"%.0f",imperialUnits?kmph/1.609344f:kmph);else snprintf(value,sizeof(value),"--");
    tft.setTextSize(3);tft.drawCentreString(value,w/2,top+(speedHeight-104)/2,4);tft.setTextSize(1);
    tft.drawCentreString(imperialUnits?"MPH":"KM/H",w/2,top+speedHeight-25,2);
    char limit[32];driveSpeedText(driveCurrentLimit(),limit,sizeof(limit));
    tft.setTextColor(driveSpeedWarning.over?C_ALERT:C_MUTED,C_CARD);
    char limitLabel[48];snprintf(limitLabel,sizeof(limitLabel),"Limit %s",limit);drawFittedText(limitLabel,w-108,top+speedHeight-24,88,1);
    drawFittedText(driveProfiles.name(),20,top+speedHeight-24,80,1);
    cameraStatus(text,sizeof(text));
    const int y=top+speedHeight+8;
    tft.fillRoundRect(8,y,w-16,footer-y-8,10,C_CARD);tft.setTextColor(C_TEXT,C_CARD);
    drawFittedText(text,20,y+10,w-40,2);
    const float course=live?freshGpsCourseDegrees():NAN;
    if(isfinite(course)&&isfinite(kmph)&&kmph>=3)snprintf(text,sizeof(text),"GPS course %.0f deg",course);
    else snprintf(text,sizeof(text),"%s",live?"Course unavailable / stationary":"GPS unavailable - live values paused");
    tft.setTextColor(C_MUTED,C_CARD);drawFittedText(text,20,y+32,w-40,1);
  }else if(drivingScreen==1){
    cameraStatus(text,sizeof(text));tft.setTextColor(C_MUTED,C_BG);drawFittedText(text,12,top,w-24,2);
    const int cardHeight=(body-32)/2;
    for(unsigned type=0;type<2;++type){
      const int y=top+28+type*(cardHeight+4);int index=-1;
      if(live&&cameraWarnings&&cameraAlerts.available)for(unsigned i=0;i<cameraAlerts.count;++i)if(cameraAlerts.visible[i].speed==(type!=0)&&(index<0||cameraAlerts.meters[i]<cameraAlerts.meters[index]))index=i;
      tft.fillRoundRect(8,y,w-16,cardHeight,10,C_CARD);tft.setTextColor(type?C_BLUE:C_ALERT,C_CARD);
      drawFittedText(type?"Speed camera":"ALPR camera",20,y+8,w-40,2);
      if(index>=0)formatDistance(cameraAlerts.meters[index],value,sizeof(value));else snprintf(value,sizeof(value),"--");
      tft.setTextColor(C_TEXT,C_CARD);drawFittedText(value,20,y+30,w-40,cardHeight<76?2:4);
      tft.setTextColor(C_MUTED,C_CARD);drawFittedText(index>=0?cameraAlerts.visible[index].name:"No location in nearby loaded data",20,y+cardHeight-20,w-40,1);
    }
  }else if(drivingScreen==2){
    const int cw=layout.columnWidth(),ch=(body-30)/2;
    formatDistance(drivingTrip.meters,value,sizeof(value));drivingMetric(8,top,cw,ch,"Trip distance",value);
    const float average=drivingTrip.averageKmph();
    if(isfinite(average))snprintf(value,sizeof(value),"%.1f %s",imperialUnits?average/1.609344f:average,imperialUnits?"mph":"km/h");else snprintf(value,sizeof(value),"--");
    drivingMetric(16+cw,top,cw,ch,"Moving average",value);
    snprintf(value,sizeof(value),"%.0f %s",imperialUnits?drivingTrip.peakKmph/1.609344f:drivingTrip.peakKmph,imperialUnits?"mph":"km/h");
    drivingMetric(8,top+ch+6,cw,ch,"Peak speed",value);
    const uint64_t seconds=drivingTrip.movingMs/1000;
    snprintf(value,sizeof(value),"%lu:%02lu",(unsigned long)(seconds/3600),(unsigned long)((seconds/60)%60));
    drivingMetric(16+cw,top+ch+6,cw,ch,"Moving time h:mm",value);
    const bool near=live&&cameraWarnings&&cameraAlerts.warning>=0;
    if(near){
      cameraStatus(text,sizeof(text));tft.fillRoundRect(8,footer-24,w-16,20,5,C_ALERT);
      tft.setTextColor(0xFFFF,C_ALERT);drawFittedText(text,16,footer-22,w-32,2);
    }else{tft.setTextColor(C_MUTED,C_BG);drawFittedText("GPS speed estimates / this power session",12,footer-20,w-24,1);}
  }else renderDriveExtension(drivingScreen,layout);
  const int bw=(w-16)/4;
  roundedButton(8,footer,bw-4,48,"Prev");roundedButton(8+bw,footer,bw-4,48,"Map");
  roundedButton(8+2*bw,footer,bw-4,48,cameraSound?"Mute":"Sound");roundedButton(8+3*bw,footer,bw-4,48,"Next");
}
void renderNavigate(){
  pageHeader("Navigation");
  if(roadRouter.busy()){
    char text[64];snprintf(text,sizeof(text),"Finding offline route: %lu roads",(unsigned long)roadRouter.explored());
    if(roadRouter.state()==OfflineRouter::State::Loading)snprintf(text,sizeof(text),"%s (%u%%)",roadRouter.loadingStage(),roadRouter.loadingPercent());
    drawFittedText(text,16,85,screenWidth()-32);roundedButton(16,screenHeight()-62,screenWidth()-32,48,"Cancel",C_ALERT);return;
  }
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(destination.active?destination.name:"Choose a recorded route",16,50,screenWidth()-32);
  const char *modes[]={"Driving (offline roads)","Walking (roads / paths)","Follow /routes/active.gpx","Breadcrumb backtrack"};
  const int16_t rowHeight=min((int16_t)50,(int16_t)((screenHeight()-158)/4));
  for(uint8_t i=0;i<4;++i){char text[64];snprintf(text,sizeof(text),"%s %s",(uint8_t)pendingNavMode==i?"*":" ",modes[i]);roundedButton(12,78+i*rowHeight,screenWidth()-24,rowHeight-4,text);}
  tft.setTextColor(C_MUTED,C_BG);drawFittedText("Offline data can be incomplete. Follow signs.",12,screenHeight()-86,screenWidth()-24,1);
  roundedButton(12,screenHeight()-62,screenWidth()-24,48,navSession.active()?"End navigation":"Navigate",navSession.active()?C_ALERT:C_GOOD);
}
constexpr uint8_t kMeshHubCount=7,kMeshSettingCount=5;
const char *meshLinkLabel(){switch(meshClient.link()){
  case MeshtasticClient::Link::Ready:return "Connected to radio API";
  case MeshtasticClient::Link::Syncing:return "Synchronizing radio API";
  case MeshtasticClient::Link::NoRadio:return "No radio API response";
  default:return "Radio link off";
}}
void meshName(uint32_t id,char *text,size_t size){
  if(id==MeshtasticClient::Broadcast){snprintf(text,size,"Everyone on channel");return;}
  const auto *node=meshClient.findNode(id);
  if(node&&node->name[0])snprintf(text,size,"%s",node->name);
  else snprintf(text,size,"!%08lx",(unsigned long)id);
}
void meshTime(uint32_t epoch,char *text,size_t size){
  if(epoch<1577836800UL){snprintf(text,size,"Time not provided");return;}
  const time_t local=(time_t)epoch+utcOffsetMinutes*60;struct tm tm{};
  if(!gmtime_r(&local,&tm)){snprintf(text,size,"Time unavailable");return;}
  snprintf(text,size,"%04d-%02d-%02d %02d:%02d local",tm.tm_year+1900,tm.tm_mon+1,tm.tm_mday,tm.tm_hour,tm.tm_min);
}
void meshBody(const char *text,int16_t x,int16_t y,int16_t width,uint8_t maxLines){
  const char *p=text;
  for(uint8_t row=0;row<maxLines&&*p;++row){
    char line[240]{};size_t used=0;
    while(*p&&used+4<sizeof(line)){
      const uint8_t b=(uint8_t)*p;const uint8_t n=b>=0xf0?4:b>=0xe0?3:b>=0xc0?2:1;
      const size_t remaining=strlen(p);if(n>remaining){++p;continue;}
      memcpy(line+used,p,n);line[used+n]=0;
      if(used&&tft.textWidth(line,2)>width){line[used]=0;break;}
      used+=n;p+=n;
    }
    if(row+1==maxLines&&*p){snprintf(line+used,sizeof(line)-used,"...");drawFittedText(line,x,y+row*20,width);}
    else tft.drawString(line,x,y+row*20,2);
  }
}
void renderRadio(){
  pageHeader("Meshtastic");
  if(!CONFIG_MESH_EXTERNAL_NODE_ENABLED){
    tft.setTextColor(C_TEXT,C_BG);
    drawFittedText("External radio client disabled",16,64,screenWidth()-32);
    tft.setTextColor(C_MUTED,C_BG);
    drawFittedText("Enable the UART client in config.h",16,99,screenWidth()-32);
    drawFittedText("Requires a separate Meshtastic node",16,131,screenWidth()-32);
    drawFittedText("No radio initialized or transmitting",16,163,screenWidth()-32);
    drawFittedText("Maps and GPS remain available.",16,202,screenWidth()-32);
    return;
  }
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<kMeshHubCount;++row){
    const uint8_t i=listOffset+row;char label[90];
    switch(i){
      case 0:snprintf(label,sizeof(label),"%s: %s",meshPortOpen?"Disconnect":"Connect",meshLinkLabel());break;
      case 1:snprintf(label,sizeof(label),"Messages: %u (%u unread)",meshClient.messageCount(),meshClient.unreadCount());break;
      case 2:snprintf(label,sizeof(label),"Compose message");break;
      case 3:snprintf(label,sizeof(label),"Node reports: %u",meshClient.nodeCount());break;
      case 4:snprintf(label,sizeof(label),"Share GPS coordinates (review first)");break;
      case 5:snprintf(label,sizeof(label),"Choose channel: %u",meshChannel);break;
      default:snprintf(label,sizeof(label),"Radio connection / privacy settings");break;
    }roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,label);
  }listPager(listOffset,kMeshHubCount);
  tft.setTextColor(C_MUTED,C_BG);drawFittedText("Needs a separate node running Meshtastic.",12,screenHeight()-65,screenWidth()-24,1);
}
void renderRadioConnect(){
  pageHeader("Before connecting");char text[92];
  tft.setTextColor(C_TEXT,C_BG);
  drawFittedText("Configure the node BEFORE wiring",12,57,screenWidth()-24);
  tft.setTextColor(C_ALERT,C_BG);
  drawFittedText("PROTO mode only - not SIMPLE / TEXTMSG",12,88,screenWidth()-24,1);
  tft.setTextColor(C_MUTED,C_BG);
  drawFittedText("Wrong mode can broadcast UART/boot bytes.",12,110,screenWidth()-24,1);
  snprintf(text,sizeof(text),"ESP RX%d <- radio TX / ESP TX%d -> radio RX",meshRxPin,meshTxPin);
  drawFittedText(text,12,141,screenWidth()-24,1);
  snprintf(text,sizeof(text),"3.3V signals, common GND, %lu baud",(unsigned long)meshBaud);
  drawFittedText(text,12,164,screenWidth()-24,1);
  drawFittedText("The node controls its own LoRa settings.",12,195,screenWidth()-24,1);
  roundedButton(12,screenHeight()-58,screenWidth()-24,48,"Connect - PROTO configured",C_GOOD);
}
void renderRadioInbox(){
  pageHeader("Messages");memset(meshMessageRows,0,sizeof(meshMessageRows));
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<meshClient.messageCount();++row){
    const auto &m=*meshClient.message(listOffset+row);meshMessageRows[listOffset+row]=m.uid;
    const int16_t y=50+row*listRowHeight();char name[48],label[80];meshName(m.outgoing?m.to:m.from,name,sizeof(name));
    snprintf(label,sizeof(label),"%s%s %s",m.unread?"* ":"",m.outgoing?"To":"From",name);
    tft.fillRoundRect(10,y,screenWidth()-20,listRowHeight()-4,8,C_CARD);
    tft.setTextColor(m.unread?C_BLUE:C_TEXT,C_CARD);drawFittedText(label,18,y+3,screenWidth()-36);
    tft.setTextColor(C_MUTED,C_CARD);drawFittedText(m.text,18,y+24,screenWidth()-36,1);
  }
  if(!meshClient.messageCount()){tft.setTextColor(C_MUTED,C_BG);drawFittedText("No messages in the local inbox.",16,72,screenWidth()-32);}
  listPager(listOffset,meshClient.messageCount());
}
void renderRadioMessage(){
  pageHeader("Message");const auto *m=meshClient.findMessage(meshSelectedMessage);
  if(!m){tft.setTextColor(C_MUTED,C_BG);drawFittedText("Message no longer in the bounded inbox.",12,60,screenWidth()-24);return;}
  char text[96],name[48],date[48];meshName(m->outgoing?m->to:m->from,name,sizeof(name));
  snprintf(text,sizeof(text),"%s %s / channel %u",m->outgoing?"To":"From",name,m->channel);
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(text,12,50,screenWidth()-24);
  meshTime(m->time,date,sizeof(date));tft.setTextColor(C_MUTED,C_BG);drawFittedText(date,12,74,screenWidth()-24,1);
  snprintf(text,sizeof(text),"%s%s",MeshtasticClient::deliveryLabel(m->delivery),m->reason?" (radio error)":"");
  drawFittedText(text,12,94,screenWidth()-24,1);tft.setTextColor(C_TEXT,C_BG);
  meshBody(m->text,12,120,screenWidth()-24,(screenHeight()-188)/20);
  roundedButton(12,screenHeight()-58,screenWidth()-24,48,"Reply (review before send)");
}
void renderRadioNodes(){
  pageHeader("Node reports");memset(meshNodeRows,0,sizeof(meshNodeRows));
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<meshClient.nodeCount();++row){
    const auto &node=*meshClient.node(listOffset+row);meshNodeRows[listOffset+row]=node.id;
    char name[48],label[88];meshName(node.id,name,sizeof(name));snprintf(label,sizeof(label),"%s%s",name,node.hasPosition?" / reported position":"");
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,label);
  }
  if(!meshClient.nodeCount()){tft.setTextColor(C_MUTED,C_BG);drawFittedText("Connect a radio to read its node database.",12,65,screenWidth()-24);}
  listPager(listOffset,meshClient.nodeCount());
}
void renderRadioNode(){
  pageHeader("Node report");const auto *node=meshClient.findNode(meshSelectedNode);
  if(!node){tft.setTextColor(C_MUTED,C_BG);drawFittedText("Node no longer in the bounded cache.",12,60,screenWidth()-24);return;}
  char name[48],text[90];meshName(node->id,name,sizeof(name));tft.setTextColor(C_TEXT,C_BG);drawFittedText(name,12,50,screenWidth()-24);
  snprintf(text,sizeof(text),"Node !%08lx",(unsigned long)node->id);drawFittedText(text,12,80,screenWidth()-24);
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("Reported location (not live GPS)",12,110,1);
  if(node->hasPosition)snprintf(text,sizeof(text),"%.6f, %.6f",node->point.latE6/1000000.0,node->point.lonE6/1000000.0);
  else snprintf(text,sizeof(text),"No usable reported coordinates");
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(text,12,126,screenWidth()-24);
  meshTime(node->positionTime,text,sizeof(text));tft.setTextColor(C_MUTED,C_BG);drawFittedText(text,12,155,screenWidth()-24,1);
  drawFittedText("Reports can be old or inaccurate; verify identity.",12,180,screenWidth()-24,1);
  roundedButton(12,screenHeight()-108,screenWidth()-24,44,"Preview reported position on map");
  roundedButton(12,screenHeight()-58,screenWidth()-24,48,"Write message to this node");
}
void renderRadioSettings(){
  pageHeader("Radio settings");
  for(uint8_t row=0;row<listPageSize()&&settingsOffset+row<kMeshSettingCount;++row){
    const uint8_t i=settingsOffset+row;const int16_t y=50+row*listRowHeight();char label[96];
    if(i==3){toggleRow(y,"Save chats on SD (plain)",meshSaveHistory);continue;}
    if(i==0)snprintf(label,sizeof(label),"ESP RX <- Radio TX: GPIO%d",meshRxPin);
    else if(i==1)snprintf(label,sizeof(label),"ESP TX -> Radio RX: GPIO%d",meshTxPin);
    else if(i==2)snprintf(label,sizeof(label),"UART baud: %lu",(unsigned long)meshBaud);
    else snprintf(label,sizeof(label),"RX drops %lu / bad frames %lu",(unsigned long)meshClient.droppedFrames(),(unsigned long)meshClient.malformedFrames());
    roundedButton(10,y,screenWidth()-20,listRowHeight()-4,label);
  }listPager(settingsOffset,kMeshSettingCount);
  tft.setTextColor(C_MUTED,C_BG);drawFittedText("Radio UART stays off until Connect is pressed.",12,screenHeight()-65,screenWidth()-24,1);
}
void renderRadioChannels(){
  pageHeader("Radio channels");
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<8;++row){
    const uint8_t i=listOffset+row;const auto &c=meshClient.channel(i);char text[90];
    snprintf(text,sizeof(text),"%s[%u] %s%s",i==meshChannel?"* ":"",i,c.known?c.name:"Not reported",c.known&&!c.enabled?" (disabled)":"");
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,text);
  }listPager(listOffset,8);
}
void renderRadioConfirm(){
  pageHeader("Review message");char name[48],text[96];meshName(meshRecipient,name,sizeof(name));
  tft.setTextColor(C_TEXT,C_BG);snprintf(text,sizeof(text),"To: %s",name);drawFittedText(text,12,50,screenWidth()-24);
  snprintf(text,sizeof(text),"Channel %u: %s",meshChannel,meshClient.channel(meshChannel).known?meshClient.channel(meshChannel).name:"connect radio to verify");
  tft.setTextColor(C_MUTED,C_BG);drawFittedText(text,12,78,screenWidth()-24,1);
  drawFittedText("May be forwarded. Delivery is not guaranteed.",12,98,screenWidth()-24,1);
  tft.setTextColor(C_TEXT,C_BG);meshBody(meshDraft[0]?meshDraft:"Tap Edit to write a message.",12,124,screenWidth()-24,(screenHeight()-208)/20);
  tft.setTextColor(C_MUTED,C_BG);drawFittedText(meshLinkLabel(),12,screenHeight()-85,screenWidth()-24,1);
  const int16_t w=(screenWidth()-48)/4;
  roundedButton(12,screenHeight()-58,w,48,"Edit");roundedButton(20+w,screenHeight()-58,w,48,"Channel");
  roundedButton(28+2*w,screenHeight()-58,w,48,"Clear");roundedButton(36+3*w,screenHeight()-58,w,48,"Send",C_GOOD);
}
void renderOptions(){
  pageHeader(optionKind>=UiOptions::Kind::GpsSource?"GPS options":optionKind==UiOptions::Kind::LocalTime?"UTC region / offset":"Choose option");
  const int selected=optionKind==UiOptions::Kind::Orientation?screenRotation:
      optionKind==UiOptions::Kind::Units?imperialUnits:optionKind==UiOptions::Kind::Theme?theme:
      optionKind==UiOptions::Kind::GpsSource?gpsViaGateway:optionKind==UiOptions::Kind::GpsBaud?gpsPreferredBaud:optionKind==UiOptions::Kind::GpsReceiverBaud?gpsReceiverBaud:
      optionKind==UiOptions::Kind::GpsRate?gpsRequestedHz:optionKind==UiOptions::Kind::GpsGnss?gpsGnss:
      optionKind==UiOptions::Kind::GpsPower?gpsPower:optionKind==UiOptions::Kind::MeshBaud?meshBaud:optionKind==UiOptions::Kind::Volume?voiceVolume:utcOffsetMinutes;
  for(uint8_t row=0;row<listPageSize()&&optionOffset+row<UiOptions::count(optionKind);++row){
    const uint8_t index=optionOffset+row;char text[90],label[80];
    UiOptions::label(optionKind,index,label,sizeof(label));
    snprintf(text,sizeof(text),"%s %s",UiOptions::value(optionKind,index)==selected?"*":" ",label);
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,text);
  }
  listPager(optionOffset,UiOptions::count(optionKind));
  if(optionKind==UiOptions::Kind::LocalTime){
    tft.setTextColor(C_MUTED,C_BG);tft.drawCentreString("Fixed offset; adjust for DST",screenWidth()/2,screenHeight()-65,1);
  }
}

// Manual theme choice from Options or Setup; leaves any automatic drive theme.
void setManualTheme(uint8_t index){
  driveProfiles.mode=Drive::Profiles::Mode::Manual;driveProfiles.active=Drive::Profiles::Kind::None;
  theme=driveManualTheme=index;applyTheme();setBacklight();
}

// First-boot setup. Runs once, when flash has no "setupDone" key. Each step is
// one tap: the answer applies at once and the next step opens. Skip keeps the
// values in effect. Every answer stays editable in Settings.
constexpr uint8_t kSetupStepCount=8;
constexpr uint8_t kSetupZoneCount=4;
struct SetupZone{int16_t standardMinutes;const char *name;};
constexpr SetupZone kSetupZones[kSetupZoneCount]={{-480,"Pacific"},{-420,"Mountain"},{-360,"Central"},{-300,"Eastern"}};
uint8_t setupStep=0;
uint8_t setupZone=0;
bool setupDaylight=false;

void beginSetup(){
  page=Page::Setup;setupStep=0;setupZone=0;setupDaylight=false;
  sidebarOpen=false;
  for(uint8_t z=0;z<kSetupZoneCount;++z){
    if(utcOffsetMinutes==kSetupZones[z].standardMinutes){setupZone=z;break;}
    if(utcOffsetMinutes==kSetupZones[z].standardMinutes+60){setupZone=z;setupDaylight=true;break;}
  }
  screenDirty=true;
}
void finishSetup(bool completed){
  preferences.putBool("setupDone",true);
  saveSettings();
  page=Page::Map;screenDirty=true;touchGuard.lock(millis());
  if(completed)showNotice("Setup saved. Change these in Settings.");
}
void setupQuestion(uint8_t step,char *out,size_t size){
  static const char *questions[kSetupStepCount]={"Distance and speed units","Display theme","Clock format",
    "Time zone","Is daylight saving time in effect?",nullptr,"Camera warnings","Touch controls"};
  if(step==5){snprintf(out,size,"Is GPS TX wired to GPIO %d?",gpsRxPin);return;}
  snprintf(out,size,"%s",questions[step]);
}
uint8_t setupRowCount(uint8_t step){
  return step==1?3:step==3?kSetupZoneCount:2;
}
void setupLabel(uint8_t step,uint8_t row,char *out,size_t size){
  switch(step){
    case 0:UiOptions::label(UiOptions::Kind::Units,row,out,size);return;
    case 1:UiOptions::label(UiOptions::Kind::Theme,row,out,size);return;
    case 2:snprintf(out,size,"%s",row?"24-hour (14:30)":"12-hour (2:30 PM)");return;
    case 3:UiOptions::timeLabel(kSetupZones[row].standardMinutes,kSetupZones[row].name,out,size);return;
    case 4:snprintf(out,size,"%s",row?"Yes, add one hour":"No");return;
    case 5:snprintf(out,size,"%s",row?"No, set pin in GPS settings":"Yes");return;
    case 6:snprintf(out,size,"%s",row?"Off":"On");return;
    default:snprintf(out,size,"%s",row?"Glove mode (larger)":"Standard");return;
  }
}
bool setupSelected(uint8_t step,uint8_t row){
  switch(step){
    case 0:return imperialUnits==(row==1);
    case 1:return theme==row;
    case 2:return clock24Hour==(row==1);
    case 3:return setupZone==row;
    case 4:return setupDaylight==(row==1);
    case 6:return cameraWarnings==(row==0);
    case 7:return gloveControls==(row==1);
    default:return false;
  }
}
void setupAnswer(uint8_t step,uint8_t row){
  switch(step){
    case 0:imperialUnits=row==1;break;
    case 1:setManualTheme(row);break;
    case 2:clock24Hour=row==1;break;
    case 3:setupZone=row;break;
    case 4:setupDaylight=row==1;break;
    case 5:if(row==1)showNotice("Set the GPS pin in GPS settings");break;
    case 6:cameraWarnings=row==0;break;
    case 7:gloveControls=row==1;break;
  }
  utcOffsetMinutes=kSetupZones[setupZone].standardMinutes+(setupDaylight?60:0);
}
void setupRowRect(uint8_t row,uint8_t rows,int16_t &x,int16_t &y,int16_t &w,int16_t &h){
  const int16_t gap=6;
  h=listRowHeight()-4;
  if(rows==4){
    w=(screenWidth()-30)/2;x=10+(row%2)*(w+10);y=84+(row/2)*(h+gap);
  }else{
    w=screenWidth()-20;x=10;y=84+row*(h+gap);
  }
}
// The GPS pin question is skipped when a receiver is already reporting.
bool setupGpsDetected(){return gpsConnection()!=ReceiverStatus::State::Disconnected;}
bool setupStepSkipped(uint8_t step){return step==5&&setupGpsDetected();}
void advanceSetup(){
  if(setupStep+1>=kSetupStepCount){finishSetup(true);return;}
  ++setupStep;
  if(setupStepSkipped(setupStep))++setupStep;
  screenDirty=true;
}
void renderSetup(){
  tft.fillScreen(C_BG);
  char text[96];
  const bool skipped=setupGpsDetected();
  const uint8_t shown=setupStep+1-(skipped&&setupStep>5?1:0);
  snprintf(text,sizeof(text),"Setup %u of %u",shown,kSetupStepCount-(skipped?1:0));
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(text,12,16,screenWidth()-24,2);
  setupQuestion(setupStep,text,sizeof(text));
  tft.setTextColor(C_MUTED,C_BG);drawFittedText(text,12,46,screenWidth()-24,2);
  const uint8_t rows=setupRowCount(setupStep);
  for(uint8_t row=0;row<rows;++row){
    int16_t x,y,w,h;setupRowRect(row,rows,x,y,w,h);
    char label[80],full[96];
    setupLabel(setupStep,row,label,sizeof(label));
    snprintf(full,sizeof(full),"%s %s",setupSelected(setupStep,row)?"*":" ",label);
    roundedButton(x,y,w,h,full);
  }
  const int16_t bottom=screenHeight()-58,w2=(screenWidth()-30)/2;
  if(setupStep>0)roundedButton(10,bottom,w2,48,"Back");
  roundedButton(screenWidth()-10-w2,bottom,w2,48,"Skip setup");
}
void handleSetupTouch(uint16_t x,uint16_t y){
  const uint8_t rows=setupRowCount(setupStep);
  const int16_t bottom=screenHeight()-58,w2=(screenWidth()-30)/2;
  if(y>=bottom&&y<bottom+48){
    if(x>=10&&x<10+w2){
      if(setupStep>0){--setupStep;if(setupStepSkipped(setupStep)&&setupStep>0)--setupStep;screenDirty=true;}
    }
    else if(x>=screenWidth()-10-w2)finishSetup(false);
    return;
  }
  for(uint8_t row=0;row<rows;++row){
    int16_t rx,ry,rw,rh;setupRowRect(row,rows,rx,ry,rw,rh);
    if(x>=rx&&x<rx+rw&&y>=ry&&y<ry+rh){setupAnswer(setupStep,row);advanceSetup();return;}
  }
}

// Settings → Wi-Fi. Rows: Wi-Fi on/off, On at boot, Scan again, then networks.
// While a scan runs the button reads Scanning. Scanning.. Scanning... (400 ms steps).
uint32_t wifiScanPhase=0;
const char *wifiScanLabel(){
  static char label[16];
  snprintf(label,sizeof(label),"Scanning%.*s",(int)(wifiScanPhase%3)+1,"...");
  return label;
}
// Rows: Wi-Fi, On at boot, Low data mode, Phone hotspot, then (when on) Scan again and the networks.
uint16_t wifiRowCount(){return WifiLink::state.enabled?5+WifiLink::state.scannedCount:4;}
void renderWifi(){
  pageHeader("Wi-Fi");
  const uint16_t total=wifiRowCount();
  for(uint16_t row=0;row<listPageSize()&&listOffset+row<total;++row){
    const uint16_t index=listOffset+row;const int16_t y=50+row*listRowHeight();
    if(index==0){toggleRow(y,"Wi-Fi",WifiLink::state.enabled);continue;}
    if(index==1){toggleRow(y,"On at boot",wifiAtBoot);continue;}
    if(index==2){toggleRow(y,"Low data mode",lowDataMode);continue;}
    if(index==3){roundedButton(10,y,screenWidth()-20,listRowHeight()-4,"Phone hotspot  >");continue;}
    if(index==4){roundedButton(10,y,screenWidth()-20,listRowHeight()-4,WifiLink::state.scanning?wifiScanLabel():"Scan again");continue;}
    const WifiLink::Scanned &s=WifiLink::state.scanned[index-5];
    const bool current=WifiLink::connected()&&!strcmp(WiFi.SSID().c_str(),s.ssid);
    const int16_t w=screenWidth()-20,h=listRowHeight()-4,cy=y+h/2;
    roundedButton(10,y,w,h,"");
    tft.setTextColor(C_TEXT,C_CARD);
    // Room is kept for the key, lock and info glyphs on the right.
    const int16_t textX=10+(current?30:14);
    drawFittedText(s.ssid,textX,y+(h-16)/2,max<int16_t>(40,(10+w-84)-textX),2);
    if(current){
      tft.drawLine(22,cy,25,cy+3,C_GOOD);tft.drawLine(25,cy+3,31,cy-4,C_GOOD);
      tft.drawLine(22,cy+1,25,cy+4,C_GOOD);tft.drawLine(25,cy+4,31,cy-3,C_GOOD);
    }
    if(WifiLink::savedFor(s.ssid))drawKeyIcon(10+w-80,cy-4,C_TEXT);
    drawLockIcon(10+w-54,cy-7,s.secured,C_MUTED);
    drawInfoIcon(10+w-26,cy-9,C_TEXT);
  }
  // Below the last toggle row, so the hint does not cover a setting.
  if(!WifiLink::state.enabled){tft.setTextColor(C_MUTED,C_BG);drawFittedText("Turn Wi-Fi on to find networks.",12,50+4*listRowHeight()+12,screenWidth()-24,2);}
  listPager(listOffset,total);
}
// Network the user opened from its info icon. Stored by name, since scans reorder the list.
char wifiDetailSsid[33]={0};
const WifiLink::Scanned *scannedFor(const char *ssid){
  for(uint8_t i=0;i<WifiLink::state.scannedCount;++i)if(!strcmp(WifiLink::state.scanned[i].ssid,ssid))return &WifiLink::state.scanned[i];
  return nullptr;
}
// Joins a network: saved credentials first, then open networks, otherwise asks for a password.
void joinWifiNetwork(const char *ssid,bool secured){
  if(const WifiLink::Network *saved=WifiLink::savedFor(ssid)){WifiLink::connect(ssid,saved->password);showNotice("Connecting to Wi-Fi");return;}
  if(!secured){WifiLink::connect(ssid,"");showNotice("Connecting to Wi-Fi");return;}
  snprintf(WifiLink::state.pendingSsid,sizeof(WifiLink::state.pendingSsid),"%s",ssid);
  beginEditor(EditTarget::WifiPassword,Page::Wifi,"");
}
// Network page. The first four rows are the main details. "More" expands the extra
// details, and the join or disconnect action and Forget sit below it. The saved
// password is never shown.
const char *wifiGeneration(const wifi_ap_record_t &ap);
bool wifiNetworkMore=false;
bool wifiNetworkJoined(){return WifiLink::connected()&&!strcmp(WiFi.SSID().c_str(),wifiDetailSsid);}
bool wifiNetworkSaved(){return WifiLink::savedFor(wifiDetailSsid)!=nullptr;}
uint8_t wifiNetworkActionRow(){return wifiNetworkMore?13:5;}  // Join / Disconnect; Forget follows it
uint16_t wifiNetworkRowCount(){return wifiNetworkActionRow()+1+(wifiNetworkSaved()?1:0);}
void openWifiNetwork(const char *ssid){
  snprintf(wifiDetailSsid,sizeof(wifiDetailSsid),"%s",ssid);
  wifiNetworkMore=false;listOffset=0;page=Page::WifiNetwork;screenDirty=true;
}
// Label and value for detail row `index`. Joined-only values say so until joined.
void wifiNetworkDetail(uint8_t index,char *label,size_t labelSize,char *value,size_t valueSize){
  const bool joined=wifiNetworkJoined();
  wifi_ap_record_t ap{};
  const bool haveAp=joined&&esp_wifi_sta_get_ap_info(&ap)==ESP_OK;
  const WifiLink::Scanned *s=scannedFor(wifiDetailSsid);
  const bool known=haveAp||s;
  const int rssi=haveAp?ap.rssi:s?s->rssi:0;
  const uint8_t channel=haveAp?ap.primary:s?s->channel:0;
  snprintf(label,labelSize,"%s",""); snprintf(value,valueSize,"%s","");
  switch(index){
    case 0:snprintf(label,labelSize,"Network");snprintf(value,valueSize,"%s",wifiDetailSsid);break;
    case 1:snprintf(label,labelSize,"Connection type");snprintf(value,valueSize,"%s",channel?(channel<=14?"2.4 GHz":"5 GHz"):"Not in range");break;
    case 2:snprintf(label,labelSize,"Access point");snprintf(value,valueSize,"%s",haveAp?wifiGeneration(ap):"Shown when joined");break;
    case 3:snprintf(label,labelSize,"Signal strength");
      if(known)snprintf(value,valueSize,"%d%% (%d dBm)",constrain(2*(rssi+100),0,100),rssi);else snprintf(value,valueSize,"Not in range");break;
    case 5:snprintf(label,labelSize,"Board link");
      snprintf(value,valueSize,"%s",haveAp?(ap.phy_11n?"Wi-Fi 4 (802.11n)":ap.phy_11g?"Wi-Fi 3 (802.11g)":"Wi-Fi 1 (802.11b)"):"Shown when joined");break;
    case 6:snprintf(label,labelSize,"RSSI");
      if(known)snprintf(value,valueSize,"%d dBm",rssi);else snprintf(value,valueSize,"Not in range");break;
    case 7:snprintf(label,labelSize,"Channel");if(channel)snprintf(value,valueSize,"%u",channel);else snprintf(value,valueSize,"Unknown");break;
    case 8:snprintf(label,labelSize,"Maximum TX power");
      if(joined){int8_t quarterDbm=0;esp_wifi_get_max_tx_power(&quarterDbm);const float dbm=quarterDbm/4.0f,mw=powf(10.0f,dbm/10.0f);snprintf(value,valueSize,"%.0f mW (%.0f dBm)",mw,dbm);}
      else snprintf(value,valueSize,"Shown when joined");break;
    case 9:snprintf(label,labelSize,"Security");snprintf(value,valueSize,"%s",s?(s->secured?"Password protected":"Open"):"Not in range");break;
    case 10:snprintf(label,labelSize,"Saved");snprintf(value,valueSize,"%s",wifiNetworkSaved()?"Yes":"No");break;
    case 11:snprintf(label,labelSize,"Status");snprintf(value,valueSize,"%s",joined?"Connected":"Not connected");break;
    case 12:snprintf(label,labelSize,"Send / receive");snprintf(value,valueSize,"%s","Not reported by the driver");break;
    default:break;
  }
}
void renderWifiNetwork(){
  pageHeader("Wi-Fi network");
  const uint16_t total=wifiNetworkRowCount();
  const int16_t w=screenWidth()-20;
  for(uint16_t row=0;row<listPageSize()&&listOffset+row<total;++row){
    const uint16_t index=listOffset+row;const int16_t y=50+row*listRowHeight(),h=listRowHeight()-4;
    if(index==4){roundedButton(10,y,w,h,wifiNetworkMore?"More  -":"More  +");continue;}
    if(index==wifiNetworkActionRow()){roundedButton(10,y,w,h,wifiNetworkJoined()?"Disconnect":"Join network");continue;}
    if(index==wifiNetworkActionRow()+1){roundedButton(10,y,w,h,"Forget network");continue;}
    char label[24],value[64];
    wifiNetworkDetail(uint8_t(index),label,sizeof(label),value,sizeof(value));
    roundedButton(10,y,w,h,"");
    tft.setTextColor(C_MUTED,C_CARD);drawFittedText(label,20,y+(h-16)/2,w/2-24,2);
    tft.setTextColor(C_TEXT,C_CARD);drawFittedText(value,10+w/2,y+(h-16)/2,w/2-14,2);
  }
  listPager(listOffset,total);
}
void handleWifiNetworkTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::Wifi;listOffset=0;screenDirty=true;return;}
  const uint16_t total=wifiNetworkRowCount();
  if(handlePager(x,y,listOffset,total)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint16_t index=listOffset+(y-50)/listRowHeight();
  if(index>=total)return;
  screenDirty=true;
  if(index==4){wifiNetworkMore=!wifiNetworkMore;return;}
  if(index==wifiNetworkActionRow()){
    if(wifiNetworkJoined()){WiFi.disconnect(false,true);showNotice("Disconnected");}
    else{const WifiLink::Scanned *s=scannedFor(wifiDetailSsid);joinWifiNetwork(wifiDetailSsid,s?s->secured:true);}
    return;
  }
  if(index==wifiNetworkActionRow()+1){
    if(wifiNetworkJoined())WiFi.disconnect(false,true);
    WifiLink::forget(wifiDetailSsid,preferences);
    showNotice("Network forgotten");page=Page::Wifi;listOffset=0;
  }
}
// Phone hotspot help: how to make an iPhone or Android hotspot the board can join.
constexpr uint8_t kHotspotLines=12;
void renderPhoneHotspot(){
  pageHeader("Phone hotspot");
  static const char *lines[kHotspotLines]={
    "iPhone",
    "Settings > Personal Hotspot",
    "Turn on Maximize Compatibility",
    "Turn on Allow Others to Join",
    "Android (names vary by phone)",
    "Settings > Network > Hotspot",
    "Set the band to 2.4 GHz",
    "Set security to WPA2 Personal",
    "Board",
    "Turn Wi-Fi on, then Scan again",
    "Tap the hotspot and enter it",
    "Password: letters, numbers, symbols"};
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<kHotspotLines;++row){
    const uint8_t index=listOffset+row;const int16_t y=50+row*listRowHeight();
    const bool heading=index==0||index==4||index==8;
    tft.setTextColor(heading?C_TEXT:C_MUTED,C_BG);
    drawFittedText(lines[index],12,y+(listRowHeight()-16)/2,screenWidth()-24,2);
  }
  listPager(listOffset,kHotspotLines);
}
void handlePhoneHotspotTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::Wifi;listOffset=0;screenDirty=true;return;}
  handlePager(x,y,listOffset,kHotspotLines);
}
void handleWifiTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=appReturn;return;}
  const uint16_t total=wifiRowCount();
  if(handlePager(x,y,listOffset,total)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint16_t index=listOffset+(y-50)/listRowHeight();
  if(index>=total)return;
  if(index==0){
    WifiLink::setEnabled(!WifiLink::state.enabled);
    if(WifiLink::state.enabled)WifiLink::startScan();
    screenDirty=true;return;
  }
  if(index==1){wifiAtBoot=!wifiAtBoot;saveSettings();screenDirty=true;return;}
  if(index==2){lowDataMode=!lowDataMode;saveSettings();screenDirty=true;return;}
  if(index==3){page=Page::PhoneHotspot;listOffset=0;screenDirty=true;return;}
  if(!WifiLink::state.enabled){showNotice("Turn Wi-Fi on first");return;}
  if(index==4){WifiLink::startScan();screenDirty=true;return;}
  const WifiLink::Scanned &s=WifiLink::state.scanned[index-5];
  // The info glyph (and the glyphs beside it) open the network page.
  // The info glyph opens connection details for the joined network, otherwise the network page.
  const bool joined=WifiLink::connected()&&!strcmp(WiFi.SSID().c_str(),s.ssid);
  if(x>=screenWidth()-50){openWifiNetwork(s.ssid);return;}
  if(joined){openWifiNetwork(s.ssid);return;}
  joinWifiNetwork(s.ssid,s.secured);
}

// Alert callbacks for a failed join. The dialog closes before these run.
void retryWifiConnection(){
  WifiLink::connect(WifiLink::state.pendingSsid,WifiLink::state.pendingPassword);
  showNotice("Connecting to Wi-Fi");
}
void reenterWifiPassword(){
  beginEditor(EditTarget::WifiPassword,Page::Wifi,"");
}
// Shows why the last join failed, with the fixes that apply to that cause.
void showWifiFailure(){
  const WifiLink::Failure failure=WifiLink::state.failure;
  WifiLink::state.failure=WifiLink::Failure::None;
  const char *ssid=WifiLink::state.pendingSsid;
  char message[128];
  switch(failure){
    case WifiLink::Failure::WrongPassword:
      snprintf(message,sizeof(message),"Incorrect password for %s.",ssid);break;
    case WifiLink::Failure::NotFound:
      snprintf(message,sizeof(message),"%s is not in range. Move closer, then scan again.",ssid);break;
    case WifiLink::Failure::Security:
      snprintf(message,sizeof(message),"%s uses security this board does not accept (code %u). Its router may use old WEP or WPA.",ssid,(unsigned)WifiLink::state.failureReason);break;
    case WifiLink::Failure::Timeout:
      snprintf(message,sizeof(message),"No answer from %s. The signal may be weak.",ssid);break;
    default:
      snprintf(message,sizeof(message),"Could not join %s (driver code %u).",ssid,(unsigned)WifiLink::state.failureReason);break;
  }
  if(failure==WifiLink::Failure::WrongPassword){
    static const AlertButton actions[]={{"Reenter password",reenterWifiPassword},{"Retry connection",retryWifiConnection},{"OK",nullptr}};
    showAlert("Wi-Fi failed",message,actions,3);
  }else{
    static const AlertButton actions[]={{"Retry connection",retryWifiConnection},{"OK",nullptr}};
    showAlert("Wi-Fi failed",message,actions,2);
  }
}

// Wi-Fi generation names for the highest mode in an access-point record.
const char *wifiGeneration(const wifi_ap_record_t &ap){
  return ap.phy_11ax?"Wi-Fi 6 (802.11ax)":ap.phy_11ac?"Wi-Fi 5 (802.11ac)":ap.phy_11n?"Wi-Fi 4 (802.11n)":
         ap.phy_11g?"Wi-Fi 3 (802.11g)":"Wi-Fi 1 (802.11b)";
}
// Joined network details, read from the driver's access-point record.

constexpr uint8_t kDeviceLineCount=27;
// Plain-language cause of the last restart: a crash or watchdog points to a bug.
const char *resetReasonText(esp_reset_reason_t reason){
  switch(reason){
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software reset";
    case ESP_RST_PANIC: return "crash (panic)";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout (power dip)";
    case ESP_RST_EXT: return "external reset";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "other";
  }
}
void renderDevice(){
  pageHeader("Device");
  for(uint8_t row=0;row<devicePageSize()&&listOffset+row<kDeviceLineCount;++row){
    const uint8_t index=listOffset+row;char value[90];const char *label="";
    switch(index){
      case 0:label="Chip";snprintf(value,sizeof(value),"%s (%u cores)",ESP.getChipModel(),ESP.getChipCores());break;
      case 1:label="Flash capacity";snprintf(value,sizeof(value),"%.1f MiB",ESP.getFlashChipSize()/1048576.0);break;
      case 2:label="Firmware size";snprintf(value,sizeof(value),"%.0f KiB",ESP.getSketchSize()/1024.0);break;
      case 3:label="CPU frequency";snprintf(value,sizeof(value),"%u MHz",ESP.getCpuFreqMHz());break;
      case 4:label="System CPU usage";if(isfinite(deviceTelemetry.cpuPercent()))snprintf(value,sizeof(value),"%.1f%%",deviceTelemetry.cpuPercent());
        else snprintf(value,sizeof(value),"Runtime stats unavailable");break;
      case 5:label="Free heap";snprintf(value,sizeof(value),"%.0f KiB",ESP.getFreeHeap()/1024.0);break;
      case 6:label="Lowest free heap";snprintf(value,sizeof(value),"%.0f KiB",ESP.getMinFreeHeap()/1024.0);break;
      case 7:label="PSRAM capacity";snprintf(value,sizeof(value),"%.1f MiB",ESP.getPsramSize()/1048576.0);break;
      case 8:label="Free PSRAM";snprintf(value,sizeof(value),"%.1f MiB",ESP.getFreePsram()/1048576.0);break;
      case 9:label="SD status";if(sdReady)snprintf(value,sizeof(value),"Mounted (%u-bit)",sdBusBits);else snprintf(value,sizeof(value),"Unavailable");break;
      case 10:label="SD capacity";snprintf(value,sizeof(value),"%.2f GiB",sdReady?SD.cardSize()/1073741824.0:0);break;
      case 11:label="SD filesystem";snprintf(value,sizeof(value),"%.2f GiB",deviceSdTotal/1073741824.0);break;
      case 12:label="SD used";snprintf(value,sizeof(value),"%.2f GiB",deviceSdUsed/1073741824.0);break;
      case 13:label="Uptime";snprintf(value,sizeof(value),"%lu min",(unsigned long)(millis()/60000));break;
      case 14:label="ESP-IDF";snprintf(value,sizeof(value),"%s",ESP.getSdkVersion());break;
      case 15:label="GPS drift filter";snprintf(value,sizeof(value),"%s",gpsNavigation.driftHeld()?"Stationary hold":"Ready / moving");break;
      case 16:label="Backlight PWM";snprintf(value,sizeof(value),"%u Hz",CONFIG_BACKLIGHT_PWM_HZ);break;
      case 17:label="Map tile cache (PSRAM)";snprintf(value,sizeof(value),"%.0f / %.0f KiB",maps.cachedBytes()/1024.0,CONFIG_MAP_CACHE_BYTES/1024.0);break;
      case 18:label="Tile cache hits / misses";snprintf(value,sizeof(value),"%lu / %lu",(unsigned long)maps.cacheHits(),(unsigned long)maps.cacheMisses());break;
      case 19:label="Offline road graph";snprintf(value,sizeof(value),"%s",roadRouter.busy()?"Loading / calculating":"Not loaded");break;
      case 20:label="Latest release (Libremaps)";snprintf(value,sizeof(value),"%s",NetCheck::last.latest[0]?NetCheck::last.latest:"Not checked");break;
      case 21:label="Installed / update check";snprintf(value,sizeof(value),"%s / %s",NetCheck::kFirmwareVersion,NetCheck::statusText(NetCheck::last.status));break;
      case 23:label="Map cache repairs / evictions";snprintf(value,sizeof(value),"%lu / %lu",(unsigned long)maps.cacheRepairs(),(unsigned long)maps.cacheEvictions());break;
      case 26:label="IP / DNS server / name lookup";snprintf(value,sizeof(value),"%s / %s / %s",WiFi.localIP().toString().c_str(),WiFi.dnsIP().toString().c_str(),NetCheck::lastDnsOk?"resolves":"failed");break;
      case 25:label="Last restart";snprintf(value,sizeof(value),"%s",resetReasonText(esp_reset_reason()));break;
      case 24:label="Clock source";snprintf(value,sizeof(value),"%s (sync %d, NTP %s)",NetCheck::clockSource,NetCheck::lastSyncCode,NetCheck::ntpStatusText());break;
      case 22:label="Navigation / voice";snprintf(value,sizeof(value),"%s / %s",navSession.active()?"Active":"Off",voice.busy()?"Speaking":voiceEnabled?"Ready":"Muted");break;
      default:label="";value[0]=0;break;
    }
    const int16_t y=50+row*listRowHeight();
    tft.setTextColor(C_MUTED,C_BG);drawFittedText(label,12,y,screenWidth()-24,1);
    tft.setTextColor(C_TEXT,C_BG);drawFittedText(value,12,y+15,screenWidth()-24);
  }
  listPagerSized(listOffset,kDeviceLineCount,devicePageSize());
  roundedButton(8,screenHeight()-96,screenWidth()/2-12,40,"Check for updates");
  roundedButton(screenWidth()/2+4,screenHeight()-96,screenWidth()/2-12,40,"Clear cache");
}
constexpr FeatureType kLegendTypes[]={FeatureType::RoadMajor,FeatureType::RoadMinor,FeatureType::Trail,
  FeatureType::Water,FeatureType::River,FeatureType::Park,FeatureType::Contour,FeatureType::Boundary,
  FeatureType::Mountain,FeatureType::Summit,FeatureType::Railway,FeatureType::Building,FeatureType::Poi,FeatureType::Hazard};
constexpr uint8_t kFeatureLegendCount=sizeof(kLegendTypes)/sizeof(kLegendTypes[0]);
constexpr uint8_t kLegendCount=kFeatureLegendCount+4;
const char *legendColorName(FeatureType type){
  if(theme==2){
    if(type==FeatureType::Water)return "Dark red";
    if(type==FeatureType::RoadMajor)return "Bright red";
    if(type==FeatureType::Hazard)return "Bright red";
    return "Red / muted red";
  }
  switch(type){
    case FeatureType::RoadMajor:return "Amber / orange";
    case FeatureType::RoadMinor:return theme?"Light gray":"White";
    case FeatureType::Water:return theme?"Dark blue":"Pale blue";
    case FeatureType::River:return "Blue";
    case FeatureType::Park:return theme?"Dark green":"Pale green";
    case FeatureType::Trail:case FeatureType::Mountain:return theme?"Light gray":"Gray";
    case FeatureType::Contour:return theme?"Dark gray":"Light gray";
    case FeatureType::Boundary:case FeatureType::Building:return theme?"Dark gray":"Light gray";
    case FeatureType::Hazard:return theme?"Light red":"Red";
    default:return theme?"Light gray":"Dark gray";
  }
}
void renderLegend(){
  pageHeader("Map legend");
  const char *labels[]={"Major roads / highways","Local roads","Trails / breadcrumbs","Water","Rivers","Parks",
    "Contours","Boundaries","Mountains","Summits","Railways","Buildings","Places","Hazards"};
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<kLegendCount;++row){
    const uint8_t index=listOffset+row;const int16_t y=50+row*listRowHeight();
    if(index>=kFeatureLegendCount){
      const uint8_t role=index-kFeatureLegendCount;
      const char *names[]={"GPS location","Destination / close X","Switch: on","Map background"};
      const uint16_t colors[]={C_BLUE,C_ALERT,C_GOOD,C_BG};
      const char *colorNames[]={theme==2?"Bright red":"Blue",theme==2?"Bright red":"Red",
        theme==2?"Red":"Green",theme==0?"Very light gray":theme==1?"Near black":"Black"};
      tft.fillRect(14,y+8,30,24,colors[role]);tft.drawRect(14,y+8,30,24,C_MUTED);
      tft.setTextColor(C_TEXT,C_BG);drawFittedText(names[role],56,y+2,screenWidth()-68);
      tft.setTextColor(C_MUTED,C_BG);drawFittedText(colorNames[role],56,y+22,screenWidth()-68,1);continue;
    }
    const auto type=kLegendTypes[index];
    const uint16_t color=colorFor(type);
    if(type==FeatureType::Water||type==FeatureType::Park||type==FeatureType::Building)tft.fillRect(14,y+10,30,20,color);
    else if(type==FeatureType::Hazard)tft.drawTriangle(28,y+6,14,y+30,42,y+30,color);
    else if(type==FeatureType::Summit||type==FeatureType::Poi||type==FeatureType::Mountain)tft.fillCircle(28,y+20,5,color);
    else for(uint8_t line=0;line<widthFor(type);++line)tft.drawFastHLine(14,y+19+line,30,color);
    tft.setTextColor(C_TEXT,C_BG);drawFittedText(labels[index],56,y+2,screenWidth()-68);
    tft.setTextColor(C_MUTED,C_BG);drawFittedText(legendColorName(type),56,y+22,screenWidth()-68,1);
  }
  listPager(listOffset,kLegendCount);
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
void renderWaypoints(){renderWaypointList();}
void renderCoordinates() {
  pageHeader("Coordinates");
  const GeoPoint p=displayedPosition();
  char text[80],utm[64],mgrs[64];
  snprintf(text,sizeof(text),"%.6f, %.6f",p.latE6/1000000.0,p.lonE6/1000000.0);
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("Latitude, longitude (WGS84 degrees)",12,50,1);
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(text,12,65,screenWidth()-24);
  Backcountry::formatCoordinates(p,utm,sizeof(utm),mgrs,sizeof(mgrs));
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("UTM: zone / hemisphere / easting / northing",12,94,1);
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(utm,12,108,screenWidth()-24);
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("MGRS: Military Grid Reference System",12,140,1);
  tft.setTextColor(C_TEXT,C_BG);drawFittedText(mgrs,12,154,screenWidth()-24);
  tft.setTextColor(gpsHasFix?C_GOOD:C_ALERT,C_BG);
  tft.drawString(gpsHasFix?"Live GPS fix":hasAcceptedGpsPoint?"LAST FIX - stale":"Map center - no GPS fix",12,186,2);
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
  if(hasAcceptedGpsPoint&&gpsNavigation.age()!=UINT32_MAX)snprintf(text,sizeof(text),"%s - trusted age %lu sec",gpsPositionRejected?"CHECK":gpsHasFix?"LIVE":"STALE",(unsigned long)(gpsNavigation.age()/1000));
  else snprintf(text,sizeof(text),"%s",hasAcceptedGpsPoint?"Last location - selected GPS not ready":"No GPS fix - coordinates are map center");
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
void renderHealthDetails() {
  pageHeader(healthDetailsReturn==Page::PowerSettings?"Battery / power":"GPS signal");
  char text[70];
  snprintf(text,sizeof(text),"%s / %lu",ReceiverStatus::label(gpsConnection()),(unsigned long)(gpsViaGateway?meshBaud:gpsBaud));detailLine(50,"Receiver",text);
  const int satellites=gpsNavigation.satellites();
  const bool usePdop=gpsNavigation.binarySource()||(!isfinite(gpsNavigation.hdop())&&isfinite(gpsNavigation.pdop()));
  const float hdop=usePdop?gpsNavigation.pdop():gpsNavigation.hdop();
  snprintf(text,sizeof(text),satellites>=0?"%d":"Unavailable",satellites);detailLine(78,"Satellites used",text);
  snprintf(text,sizeof(text),isfinite(hdop)?"%.1f (dilution)":"Unavailable",hdop);detailLine(106,usePdop?"PDOP":"HDOP",text);
  if(hasAcceptedGpsPoint&&gpsNavigation.age()!=UINT32_MAX)snprintf(text,sizeof(text),"%lus / %s / %lu rejected",(unsigned long)(gpsNavigation.age()/1000),gpsPositionRejected?"CHECK":gpsHasFix?"live":"STALE",(unsigned long)gpsNavigation.rejectedCount());else snprintf(text,sizeof(text),"No fix from selected source");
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
  detailLine(274,"Touch",capacitiveTouch.healthy()?"Capacitive / ready":"I2C unavailable",
             capacitiveTouch.healthy()?C_GOOD:C_ALERT);
}
constexpr uint8_t kGpsHubCount=3;
uint8_t gpsSettingCount(){return gpsViaGateway?5:13;}
void renderHealth(){
  pageHeader("GPS");
  const char *labels[]={"GPS signal / health","Coordinates","GPS settings / BN-220"};
  for(uint8_t row=0;row<listPageSize()&&listOffset+row<kGpsHubCount;++row)
    roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,labels[listOffset+row]);
  listPager(listOffset,kGpsHubCount);
}
void renderGpsSettings(){
  pageHeader("GPS settings");
  for(uint8_t row=0;row<listPageSize()&&settingsOffset+row<gpsSettingCount();++row){
    const uint8_t entry=settingsOffset+row;const int16_t y=50+row*listRowHeight();char label[100];
    if(!entry){roundedButton(10,y,screenWidth()-20,listRowHeight()-4,gpsViaGateway?"GPS source: XIAO gateway":"GPS source: Direct UART");continue;}
    if(gpsViaGateway){
      if(entry==1)snprintf(label,sizeof(label),"%s / GPS %s",meshLinkLabel(),gpsHasFix?"live":"waiting");
      else if(entry==2)snprintf(label,sizeof(label),"%s",wifiEnabled?(meshPortOpen?"Disconnect gateway UART":"Connect gateway UART"):"Radio / gateway setup disabled");
      else if(entry==3)snprintf(label,sizeof(label),"Requires XIAO gateway firmware + node GPS");
      else snprintf(label,sizeof(label),"OMG1 reports %lu / rejected %lu",(unsigned long)meshClient.gatewayGps().reports(),(unsigned long)meshClient.gatewayGps().rejected());
      roundedButton(10,y,screenWidth()-20,listRowHeight()-4,label);continue;
    }
    const uint8_t i=entry-1;
    if(i==2||i==4){toggleRow(y,i==2?"Auto baud detection":"GPS command link",i==2?gpsAutoBaud:gpsCommands);continue;}
    switch(i){
      case 0:snprintf(label,sizeof(label),"ESP RX <- GPS TX: GPIO%d",gpsRxPin);break;
      case 1:if(gpsTxPin<0)snprintf(label,sizeof(label),"ESP TX -> GPS RX: Disabled");else snprintf(label,sizeof(label),"ESP TX -> GPS RX: GPIO%d",gpsTxPin);break;
      case 3:snprintf(label,sizeof(label),"Preferred ESP baud: %lu",(unsigned long)gpsPreferredBaud);break;
      case 5:snprintf(label,sizeof(label),"Probe / identify receiver");break;
      case 6:snprintf(label,sizeof(label),"Set receiver baud: %lu",(unsigned long)gpsReceiverBaud);break;
      case 7:snprintf(label,sizeof(label),"Request update rate: %u Hz",gpsRequestedHz);break;
      case 8:snprintf(label,sizeof(label),"Choose constellations");break;
      case 9:snprintf(label,sizeof(label),"Choose GPS power mode");break;
      default:
        tft.setTextColor(C_MUTED,C_BG);tft.drawString(i==10?"Command status":"Receiver identity",12,y,1);
        tft.setTextColor(C_TEXT,C_BG);drawFittedText(i==10?gpsConfigurator.status():gpsConfigurator.model(),12,y+16,screenWidth()-24);continue;
    }
    roundedButton(10,y,screenWidth()-20,listRowHeight()-4,label);
  }
  listPager(settingsOffset,gpsSettingCount());
}
void renderNumberPad(){
  pageHeader(editingMeshPin?(editingGpsTx?"Mesh transmit GPIO":"Mesh receive GPIO"):editingGpsTx?"ESP transmit GPIO":"ESP receive GPIO");
  tft.setTextColor(C_TEXT,C_BG);tft.drawString(gpioNumber,16,58,4);
  if(editingGpsTx&&!editingMeshPin)roundedButton(screenWidth()-92,50,80,40,"Disable");
  tft.setTextColor(C_MUTED,C_BG);drawFittedText("Exposed GPIO43 / 44 / 45 / 46 only",12,98,screenWidth()-24,1);
  const int16_t width=(screenWidth()-32)/3,top=120;
  const char *keys[]={"1","2","3","4","5","6","7","8","9","Del","0","Save"};
  for(uint8_t i=0;i<12;++i)roundedButton(10+(i%3)*(width+4),top+(i/3)*42,width,38,keys[i]);
}
void formatClock(float utcMinutes,char *text,size_t size) {
  int local=((int)lroundf(utcMinutes)+utcOffsetMinutes)%1440;
  if(local<0)local+=1440;
  formatLocalClock(local,text,size);
}
void localDate(const GpsNavigation::Utc &utc,int &year,int &month,int &day) {
  year=utc.year;month=utc.month;day=utc.day;
  int minutes=utc.hour*60+utc.minute+utcOffsetMinutes;
  const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
  auto daysInMonth=[&](int m){return days[m-1]+(m==2&&(year%4==0&&(year%100!=0||year%400==0)));};
  if(minutes<0){if(--day==0){if(--month==0){month=12;--year;}day=daysInMonth(month);}}
  if(minutes>=1440){if(++day>daysInMonth(month)){day=1;if(++month==13){month=1;++year;}}}
}
// Forecast file status for the Weather page: its size if one is saved.
void weatherFileStatus(char *text,size_t size){
  const char *path=sdReady&&SD.exists(WeatherSync::kForecastPath)?WeatherSync::kForecastPath:sdReady&&SD.exists(WeatherSync::kMetPath)?WeatherSync::kMetPath:nullptr;
  if(!path){snprintf(text,size,"No forecast downloaded yet");return;}
  File file=SD.open(path,FILE_READ);
  snprintf(text,size,"Forecast saved: %.0f KiB (%s)",file?file.size()/1024.0:0.0,path==WeatherSync::kMetPath?"MET Norway":"Open-Meteo");
  if(file)file.close();
}
void renderDaylight() {
  pageHeader("Weather");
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
  char forecast[48];weatherFileStatus(forecast,sizeof(forecast));
  tft.setTextColor(C_MUTED,C_BG);tft.drawString(forecast,12,158,2);
  tft.setTextColor(C_TEXT,C_BG);
  for(uint8_t row=0;row<3;++row){
    char line[46]{};const size_t start=row*(isPortrait()?32:44);
    if(start<strlen(weatherNote))snprintf(line,sizeof(line),"%.*s",isPortrait()?32:44,weatherNote+start);
    tft.drawString(line,12,188+row*24,2);
  }
  // Left: 14-day forecast download (needs Wi-Fi). Right: the saved weather note.
  roundedButton(10,screenHeight()-50,(screenWidth()-30)/2,42,"Download forecast");
  roundedButton(20+(screenWidth()-30)/2,screenHeight()-50,(screenWidth()-30)/2,42,"Edit note");
}
void renderEditor() {
  pageHeader(editTarget==EditTarget::MeshMessage?"Message draft":editTarget==EditTarget::Weather?"Weather note":editTarget==EditTarget::Search?"Search":editTarget==EditTarget::WifiPassword?"Wi-Fi password":"Name");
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
    const char *keys=gloveKeys(keyboardLayer);
    const int16_t keyW=(screenWidth()-16)/6;
    for(uint8_t i=0;i<18;++i){const size_t k=editorKeyboardPage*18+i;if(k>=strlen(keys))break;
      char key[]={keys[k],0};roundedButton(8+(i%6)*keyW,top+(i/6)*50,keyW-4,46,key);
    }
  }else{
    const char *const *rows=keyboardRows(keyboardLayer);
    for(uint8_t row=0;row<4;++row){
      const uint8_t n=strlen(rows[row]);const int16_t keyW=(screenWidth()-16)/n;
      for(uint8_t i=0;i<n;++i){char key[]={rows[row][i],0};roundedButton(8+i*keyW,top+row*38,keyW-3,34,key);}
    }
  }
  // Bottom row has the same layout in both modes: layer, space, delete, save.
  const int16_t w=(screenWidth()-40)/4;
  char layer[12];
  if(gloveControls)snprintf(layer,sizeof(layer),"%s %u/3",keyboardLayerName(),(unsigned)editorKeyboardPage+1);
  else snprintf(layer,sizeof(layer),"%s",keyboardLayerName());
  roundedButton(8,screenHeight()-58,w,50,layer);
  roundedButton(16+w,screenHeight()-58,w,50,"Space");
  roundedButton(24+2*w,screenHeight()-58,w,50,"Delete");
  roundedButton(32+3*w,screenHeight()-58,w,50,editTarget==EditTarget::MeshMessage?"Review":editTarget==EditTarget::Search?"Search":"Save");
}

void refreshSearch() {
  const GeoPoint near=gpsHasFix&&!gpsPositionRejected?gpsNavigation.position():view.center;
  search.cancel();searchCount=0;searchChanged=false;lastSearchDraw=0;
  if(sdReady&&searchQuery[0])search.begin(searchQuery,searchWorking,CONFIG_MAX_SEARCH_RESULTS,&near);
  if(sdReady&&search.readFailed())showNotice("Search SD read failed - check card");
  listOffset=0;
}
void pollSearch(){
  if(page!=Page::Search){if(search.searching())search.cancel();return;}
  // Freeze the sorted list under a finger, so a newly found nearer result
  // cannot move a different item into the row the user is trying to select.
  if(!search.searching()||touchGuard.engaged())return;
  const bool wasSearching=search.searching();
  const uint8_t beforeProgress=search.progress();
  searchChanged=search.step()||searchChanged;
  if(search.readFailed()){showNotice("Search incomplete - SD read failed");searchCount=0;}
  if((searchChanged&&millis()-lastSearchDraw>=180)||wasSearching!=search.searching()||
     (beforeProgress!=search.progress()&&millis()-lastSearchDraw>=400)){
    searchCount=search.count();memcpy(searchResults,searchWorking,searchCount*sizeof(SearchResult));
    screenDirty=true;searchChanged=false;lastSearchDraw=millis();
  }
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
      drawFittedText(label,20,y+6,screenWidth()-40);tft.setTextColor(C_MUTED,C_CARD);
      tft.drawRightString(distance,screenWidth()-20,y+listRowHeight()-21,1);
    }
  }
  if(searchQuery[0]&&!searchCount){tft.setTextColor(C_MUTED,C_BG);tft.drawCentreString(search.readFailed()?"Search incomplete - check SD":search.searching()?"Searching map features...":"No matching map features",screenWidth()/2,118,2);}
  if(searchQuery[0]){
    char status[128];snprintf(status,sizeof(status),"%s | %s | %u%%",search.category(),search.phase(),search.progress());
    tft.setTextColor(C_MUTED,C_BG);drawFittedText(status,12,screenHeight()-65,screenWidth()-24,1);
  }
  roundedButton(10,screenHeight()-48,72,40,"Prev");
  roundedButton(screenWidth()/2-44,screenHeight()-48,88,40,"Clear");
  roundedButton(screenWidth()-82,screenHeight()-48,72,40,"Next");
}

void loadingScreen(const char *title,const char *stage,int percent=-1){
  tft.fillScreen(C_BG);tft.setTextSize(1);tft.setTextColor(C_TEXT,C_BG);
  tft.drawCentreString(title,screenWidth()/2,screenHeight()/2-48,2);
  tft.setTextColor(C_MUTED,C_BG);drawFittedText(stage,24,screenHeight()/2-12,screenWidth()-48);
  const int16_t width=screenWidth()-48,y=screenHeight()/2+24;
  tft.fillRoundRect(24,y,width,10,5,C_MUTED);
  if(percent>=0)tft.fillRoundRect(24,y,width*min(percent,100)/100,10,5,C_BLUE);
  else{
    // An activity marker, not a claimed percentage of map bytes processed.
    tft.fillRoundRect(24+width/3,y,width/3,10,5,C_BLUE);
    tft.setTextColor(C_MUTED,C_BG);tft.drawCentreString("Please wait...",screenWidth()/2,y+24,2);
  }
  drawTopBar();
  if(!tft.present())Serial.println("Loading screen QSPI transfer failed");
  BackgroundService::run();
}
void redraw() {
  tft.setContentOffset(statusBarHeight());
  static Page lastPresentedPage=Page::Home;
  const bool openingMap=page==Page::Map&&lastPresentedPage!=Page::Map;
  screenDirty=false;
  if(openingMap){
    Serial.println("[MAP] Opening maps");
    loadingScreen("Opening maps",sdReady?"Preparing offline tiles and layers":"Checking map storage");
  }
  switch(page){
    case Page::Home:renderHome();break;
    case Page::Other:renderLauncher(true);break;
    case Page::AppsSettings:renderAppsSettings();break;
    case Page::AppSettings:renderAppSettings();break;
    case Page::WaypointActions:renderWaypointActions();break;
    case Page::Driving:renderDriving();break;
    case Page::DriveTools:renderDriveTools();break;
    case Page::DriveTool:renderDriveTool();break;
    case Page::SystemSettings:renderSystemSettings();break;
    case Page::Navigate:renderNavigate();break;
    case Page::Radio:renderRadio();break;
    case Page::RadioConnect:renderRadioConnect();break;
    case Page::RadioInbox:renderRadioInbox();break;
    case Page::RadioMessage:renderRadioMessage();break;
    case Page::RadioNodes:renderRadioNodes();break;
    case Page::RadioNode:renderRadioNode();break;
    case Page::RadioSettings:renderRadioSettings();break;
    case Page::RadioChannels:renderRadioChannels();break;
    case Page::RadioConfirm:renderRadioConfirm();break;
    case Page::Map:renderMap();break;
    case Page::Settings:renderSettings();break;
    case Page::Layers:renderLayers();break;
    case Page::Options:renderOptions();break;
    case Page::Device:renderDevice();break;
    case Page::Legend:renderLegend();break;
    case Page::Search:renderSearch();break;
    case Page::Bookmarks:renderBookmarks();break;
    case Page::Mark:renderMark();break;
    case Page::Waypoints:renderWaypoints();break;
    case Page::Coordinates:renderCoordinates();break;
    case Page::Elevation:renderElevation();break;
    case Page::Compass:renderCompass();break;
    case Page::Emergency:renderEmergency();break;
    case Page::Health:renderHealth();break;
    case Page::HealthDetails:renderHealthDetails();break;
    case Page::GpsSettings:renderGpsSettings();break;
    case Page::NumberPad:renderNumberPad();break;
    case Page::Daylight:renderDaylight();break;
    case Page::Editor:renderEditor();break;
    case Page::Setup:renderSetup();break;
    case Page::Wifi:renderWifi();break;
    case Page::WifiNetwork:renderWifiNetwork();break;
    case Page::GeneralSettings:renderGeneralSettings();break;
    case Page::PowerSettings:renderPowerSettings();break;
    case Page::PhoneHotspot:renderPhoneHotspot();break;
  }
  drawAlertDialog();
  if(page!=Page::Map&&notice[0]&&(int32_t)(noticeUntil-millis())>0){
    tft.fillRoundRect(8,screenHeight()-102,screenWidth()-16,28,6,C_CARD);
    tft.setTextColor(C_TEXT,C_CARD);tft.drawCentreString(notice,screenWidth()/2,screenHeight()-95,2);
  }
  lastBatteryDrawn=batteryPercent;
  if(page!=Page::Home){
    tft.fillRoundRect(screenWidth()/2-28,screenHeight()-6,56,4,2,C_MUTED);
  }
  const uint32_t transferStarted=millis();
  drawTopBar();
  if(tft.present())lastPresentedPage=page;
  else{Serial.println("Display QSPI transfer failed");screenDirty=true;}
  if(openingMap)touchGuard.lock(millis());
  if(page==Page::Map)Serial.printf("[MAP] LCD transfer=%lu ms\n",(unsigned long)(millis()-transferStarted));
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
  gpsByteSeen=true;gpsByteAt=millis();
  const auto protocol=gpsStream.encode(byte);
  if(protocol!=GpsProtocol::Unknown){gpsProtocol=protocol;gpsMessageSeen=true;gpsMessageAt=millis();}
}
void beginGps(uint32_t baud) {
  if(gpsViaGateway)return;
  ubxReceiver.reset();gpsByteSeen=gpsMessageSeen=false;
  gpsNavigation.reset();gpsHasFix=false;gpsProtocol=GpsProtocol::Unknown;
  if(gps.location.isUpdated()){gps.location.lat();gps.location.lng();}
  gpsPort.end();
  gpsPort.setRxBufferSize(CONFIG_GPS_RX_BUFFER_BYTES);
  gpsPort.begin(baud, SERIAL_8N1, gpsRxPin, gpsCommands?gpsTxPin:-1);
  gpsBaud = baud;
}

void autoDetectGps() {
  // Discovery continues in updateGps without delaying startup or input. Repeat
  // until a checksummed protocol arrives, including receivers powered up late.
  gpsConfigurator.reset();
  gpsPort.end();ubxReceiver.reset();
  gpsNavigation.useGateway(gpsViaGateway?&meshClient.gatewayGps():nullptr);
  gpsHasFix=gpsPositionRejected=false;gpsProtocol=GpsProtocol::Unknown;
  if(gpsViaGateway){meshClient.gatewayGps().reset();return;}
  beginGps(gpsBaudScanner.start(millis(),gpsPreferredBaud,
                               gpsAutoBaud,CONFIG_GPS_DETECT_WINDOW_MS));
}
bool sendGpsCommand(const uint8_t *frame,size_t length,void*){
  if(gpsViaGateway||!gpsCommands||gpsTxPin<0)return false;
  const bool complete=gpsPort.write(frame,length)==length;
  gpsPort.flush();return complete;
}
void switchGpsBaud(uint32_t baud,void*){beginGps(baud);}
void gpsConfigPacket(uint8_t cls,uint8_t id,const uint8_t *data,uint16_t length,void*){
  gpsConfigurator.packet(cls,id,data,length);
}
void requestGpsConfig(GpsConfigurator::Operation operation,uint32_t value){
  if(gpsViaGateway){showNotice("Configure the receiver on the XIAO node");return;}
  if(!gpsConfigurator.start(operation,value,millis(),gpsCommands&&gpsTxPin>=0,gpsBaud))
    showNotice(gpsConfigurator.busy()?"GPS command already in progress":gpsConfigurator.status());
  else showNotice("Reading receiver; wait for verification");
}
void pollGpsConfiguration(){
  gpsConfigurator.tick(millis());bool success=false,recover=false;
  if(!gpsConfigurator.takeResult(success,recover))return;
  const auto operation=gpsConfigurator.operation();const uint32_t requested=gpsConfigurator.requested();
  char status[80];snprintf(status,sizeof(status),"%s",gpsConfigurator.status());
  if(success&&operation==GpsConfigurator::Operation::Baud){gpsPreferredBaud=gpsReceiverBaud=requested;saveSettings();}
  if(recover){
    // The receiver may already be at the new baud even if its ACK was lost.
    // Recover this session even when the user's normal auto-baud switch is off.
    gpsConfigurator.reset();
    beginGps(gpsBaudScanner.start(millis(),gpsBaud,true,CONFIG_GPS_DETECT_WINDOW_MS));
  }
  showNotice(status);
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
      routeLoaded=false;stopNavigation();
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
bool writeMeshFrame(const uint8_t *bytes,size_t length,void *){
  return CONFIG_MESH_EXTERNAL_NODE_ENABLED&&meshPortOpen&&meshPort.write(bytes,length)==length;
}
void saveMeshMessage(const MeshtasticClient::Message &message,void *){
  if(!meshSaveHistory||meshHistoryFailed)return;
  if(!sdReady||!meshStore.append(message)){
    meshHistoryFailed=true;showNotice("Chat SD save failed; messages remain in RAM");
  }
}
void loadMeshHistory(){
  if(!CONFIG_MESH_EXTERNAL_NODE_ENABLED)return;
  if(!meshSaveHistory||meshHistoryLoaded)return;
  meshHistoryLoaded=true;
  if(!sdReady){showNotice("No SD: chat history unavailable; inbox is in RAM");return;}
  // Do not restore old delivery states over live messages if logging was
  // enabled mid-session. Existing on-card history remains untouched.
  if(!meshClient.messageCount()&&!meshStore.load(meshClient)){
    meshHistoryFailed=true;showNotice("Chat history partly unreadable; check SD log");
  }
}
void disconnectMesh(){
  meshClient.disconnect();if(meshPortOpen){meshPort.end();meshPortOpen=false;}screenDirty=true;
}
void connectMesh(){
  if(!wifiEnabled){if(meshPortOpen)disconnectMesh();showNotice("Wireless is disabled; radio link stays off");return;}
  if(!CONFIG_MESH_EXTERNAL_NODE_ENABLED){showNotice("External radio client is disabled in config.h");return;}
  if(meshPortOpen){disconnectMesh();return;}
  if(!GpsPins::radioPair(meshRxPin,meshTxPin,gpsViaGateway?-1:gpsRxPin,gpsViaGateway?-1:gpsTxPin)){
    showNotice("Radio pin conflict / unsafe RX; default RX44 TX43");return;
  }
  loadMeshHistory();meshPort.setRxBufferSize(CONFIG_MESH_RX_BUFFER_BYTES);
  meshPort.begin(meshBaud,SERIAL_8N1,meshRxPin,meshTxPin);meshPortOpen=true;
  if(!meshClient.connect(millis(),esp_random())){meshPort.end();meshPortOpen=false;showNotice(meshClient.error());}
  screenDirty=true;
}
void pollMesh(){
  if(!wifiEnabled){if(meshPortOpen)disconnectMesh();return;}
  if(!CONFIG_MESH_EXTERNAL_NODE_ENABLED)return;
  meshClient.poll(millis());
  if(meshPortOpen&&meshClient.link()==MeshtasticClient::Link::NoRadio){meshPort.end();meshPortOpen=false;showNotice(meshClient.error());}
  static uint32_t generation=0;static uint8_t unread=0;
  const bool radioPage=page>=Page::Radio&&page<=Page::RadioConnect;
  if(generation!=meshClient.generation()&&!touchGuard.engaged()&&radioPage){generation=meshClient.generation();screenDirty=true;}
  if(unread!=meshClient.unreadCount()){unread=meshClient.unreadCount();if(page==Page::Home)screenDirty=true;}
}
void serviceGpsBytes(void *) {
  // Bound each service call; parsing bytes is safe during rendering, while
  // accepting positions and recording tracks belongs exclusively to updateGps.
  for (uint16_t n=0;!gpsViaGateway&&n<512 && gpsPort.available();++n) {
    const int value=gpsPort.read();
    if(value<0)break;
    parseGpsByte((uint8_t)value);
  }
  if(CONFIG_MESH_EXTERNAL_NODE_ENABLED&&meshPortOpen)for(uint16_t n=0;n<256&&meshPort.available();++n){
    const int value=meshPort.read();if(value<0)break;meshClient.ingest((uint8_t)value,millis());
  }
}
void updateGps() {
  serviceGpsBytes(nullptr);
  pollMesh();
  const uint32_t discoveredBaud=gpsViaGateway||gpsConfigurator.busy()?0:gpsBaudScanner.poll(millis(),gpsProtocol!=GpsProtocol::Unknown);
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
  if(!newFix||gpsPositionRejected||update.trackGap)drivingTrip.pause();
  if(!newFix||gpsPositionRejected||update.trackGap){driveJournal.pause();driveFences.gap();}
  if(newFix&&received)drivingTrip.sample(millis(),freshGpsSpeedKmph());
  if(newFix&&received)driveObserve(millis(),point,freshGpsSpeedKmph(),freshGpsCourseDegrees());
  static bool previousUtcValid=false;
  GpsNavigation::Utc utc;
  const bool utcValid=gpsNavigation.utc(utc);
  if(utcValid!=previousUtcValid&&page==Page::Daylight)screenDirty=true;
  previousUtcValid=utcValid;
  static uint32_t shownGatewayReports=UINT32_MAX,shownGatewayRejected=UINT32_MAX;
  if(gpsViaGateway&&page==Page::GpsSettings&&!touchGuard.engaged()&&
     (shownGatewayReports!=meshClient.gatewayGps().reports()||shownGatewayRejected!=meshClient.gatewayGps().rejected())&&
     millis()-lastDetailRefresh>=(lowPowerMode?5000UL:2000UL)){
    shownGatewayReports=meshClient.gatewayGps().reports();shownGatewayRejected=meshClient.gatewayGps().rejected();
    lastDetailRefresh=millis();screenDirty=true;
  }
  if(newFix&&received){
    const float delta=hasAcceptedGpsPoint?distanceMeters(lastGpsPoint,point):1.0e6f;
    const float speed=isfinite(freshGpsSpeedKmph())?freshGpsSpeedKmph():0;
    const float gate=speed<CONFIG_GPS_STATIONARY_SPEED_KMPH?CONFIG_GPS_STATIONARY_DEADBAND_METERS:3;
    if(!hasAcceptedGpsPoint||delta>=gate||regained||reacquired){
      lastGpsPoint=point;hasAcceptedGpsPoint=true;
      static uint32_t lastSavedFix=0;
      if(!lastSavedFix||millis()-lastSavedFix>=300000UL){
        preferences.putInt("lastLat",point.latE6);preferences.putInt("lastLon",point.lonE6);lastSavedFix=millis();
      }
      if(following)view.center=point;
      if(sdReady&&following)maps.selectFor(view.center);
      if(sdReady&&!bootAreaFresh){
        maps.selectFor(point);
        for(uint8_t tile=0;tile<CONFIG_BOOT_NEIGHBOR_TILES;++tile)maps.prefetchNearby();
        bootAreaFresh=true;
      }
      // Elevation changes count only alongside accepted movement, reducing GPS noise.
      lastElevationSample=millis()-10000UL;updateElevation();
      const bool returning=navigation.backtrackActive;
      if(navigation.updateBacktrack(point,CONFIG_BACKTRACK_ARRIVAL_METERS))screenDirty=true;
      if(returning&&!navigation.backtrackActive){
        navSession.stop();voice.stop();
        showNotice(navigation.lastError[0]?navigation.lastError:"Backtrack complete; recording paused");
      }
      logTrackPoint(point);
      const float redrawGate=lowPowerMode?CONFIG_LOW_POWER_REDRAW_METERS:CONFIG_GPS_MIN_REDRAW_METERS;
      if(!hasRenderedPoint||distanceMeters(lastRenderedPoint,point)>=redrawGate||regained){
        if(page!=Page::Driving)screenDirty=true;lastRenderedPoint=point;hasRenderedPoint=true;
      }
    }
  }
  updateOffRoute();
  if(page==Page::Elevation)updateElevation();
  if(page==Page::HealthDetails||page==Page::Emergency||page==Page::Coordinates||page==Page::Elevation||page==Page::Device) {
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
  previewDestination(result.point,result.name);
  if(sdReady)maps.selectFor(view.center);
}

void beginEditor(EditTarget target,Page returnTo,const char *initial="") {
  editTarget=target;editorReturn=returnTo;editorKeyboardPage=0;keyboardLayer=0;
  snprintf(editText,sizeof(editText),"%s",initial);page=Page::Editor;
}
bool requireFix() {
  if(!gpsHasFix){showNotice(gpsConnection()==ReceiverStatus::State::Disconnected?"No GPS data - check receiver / wiring":"GPS connected - waiting for a trusted fix");return false;}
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
  stopNavigation();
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
void sayNavigation(const char *path){
  if(!navSession.active()||!gpsHasFix||gpsPositionRejected||!voiceEnabled||voice.busy())return;
  if(!voice.play(SD,touchWire,path,navSession.active(),voiceEnabled,voiceVolume)&&voice.error()[0]&&!voiceWarned){
    Serial.printf("[VOICE] %s\n",voice.error());showNotice("Voice unavailable; see /audio WAV files");voiceWarned=true;
  }
}
void beginNavigation(){
  if(!requireFix())return;
  const auto mode=pendingNavMode;
  if((mode==NavigationSession::Mode::Driving||mode==NavigationSession::Mode::Walking)&&!destination.active){
    showNotice("Choose a search result or waypoint first");return;
  }
  stopNavigation();
  if(mode==NavigationSession::Mode::Backtrack){
    startBacktrack();if(navigation.backtrackActive){destination.active=false;navSession.start(mode);page=Page::Map;}return;
  }
  if(mode==NavigationSession::Mode::Gpx){
    loadRoute();if(!routeLoaded){showNotice("Add /routes/active.gpx to SD");return;}
    destination.active=false;navSession.start(mode);routeFollowing=true;routeProgress=NAN;routePosition={};locate();page=Page::Map;
    showNotice("GPX following; no road-junction turn commands");return;
  }
  // Route packs are NEVER opened by boot, map rendering, search or preview.
  pauseMapCacheForRouting(true);routeLoaded=false;
  showNotice("Loading road routing data...");redraw();
  if(!roadRouter.beginAsync(lastGpsPoint,destination.point,mode==NavigationSession::Mode::Driving)){
    pauseMapCacheForRouting(false);showNotice(roadRouter.error());return;
  }
  navSession.start(mode);roadProgress=NAN;roadFix={};lastRoadPoll=0;page=Page::Navigate;
}
void handleNavigateTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){if(roadRouter.busy())stopNavigation();page=navigationReturn;return;}
  if(y>=screenHeight()-62){
    if(navSession.active()){stopNavigation();page=Page::Map;return;}beginNavigation();return;
  }
  if(roadRouter.busy()||navSession.active())return;
  const int16_t height=min((int16_t)50,(int16_t)((screenHeight()-158)/4));
  if(y>=78&&y<78+4*height)pendingNavMode=(NavigationSession::Mode)((y-78)/height);
}
void pollNavigation(){
  if(!navSession.active()){if(voice.busy()&&!cameraAudio&&!driveAdvisoryAudio)voice.stop();return;}
  if(!gpsHasFix||gpsPositionRejected)voice.stop();
  if(!navSession.road())return; // GPX/backtrack retain their original-point guidance.
  if(roadRouter.busy()){
    // Batch cheap reads/validation without adding the loop's sleep per chunk.
    // Yield to normal touch/GPS polling after at most 8 batches or ~4 ms;
    // an individual SD read/open can still take longer on a slow/failing card.
    const uint32_t loadStarted=millis();
    for(uint8_t batch=0;batch<8&&roadRouter.state()==OfflineRouter::State::Loading&&millis()-loadStarted<4;++batch)roadRouter.step();
    if(roadRouter.state()==OfflineRouter::State::Searching)roadRouter.step();
    if(roadRouter.state()==OfflineRouter::State::Failed){
      char message[88];snprintf(message,sizeof(message),"%s",roadRouter.error());stopNavigation();showNotice(message);return;
    }
    static uint32_t lastProgressDraw=0;
    static uint32_t shownExplored=0;static uint8_t shownPercent=255;
    static auto shownState=OfflineRouter::State::Empty;
    const bool progressChanged=shownExplored!=roadRouter.explored()||shownPercent!=roadRouter.loadingPercent()||shownState!=roadRouter.state();
    if(page==Page::Navigate&&progressChanged&&millis()-lastProgressDraw>=300){
      screenDirty=true;lastProgressDraw=millis();shownExplored=roadRouter.explored();
      shownPercent=roadRouter.loadingPercent();shownState=roadRouter.state();
    }
    if(roadRouter.state()==OfflineRouter::State::Ready){
      pauseMapCacheForRouting(false); // finish() already freed graph/search state
      if(page==Page::Navigate)page=Page::Map;following=true;view.center=lastGpsPoint;
      view.metersPerPixel=navSession.mode()==NavigationSession::Mode::Driving?4.0f:2.0f;
      screenDirty=true;showNotice("Route uses nearest road/path nodes; follow signs");
    }else return;
  }
  if(roadRouter.state()!=OfflineRouter::State::Ready||millis()-lastRoadPoll<500)return;
  lastRoadPoll=millis();if(!gpsHasFix||gpsPositionRejected)return;
  if(roadArrived){
    // The trip is finished, even if the user leaves its summary on screen.
    // Do not issue fresh off-route/turn alerts while walking away afterwards.
    if(!endSpoken&&!voice.busy()){sayNavigation("/audio/route_ends.wav");endSpoken=true;}
    return;
  }
  const auto before=roadFix;
  const float course=isfinite(freshGpsSpeedKmph())&&freshGpsSpeedKmph()>=3?freshGpsCourseDegrees():NAN;
  static GeoPoint projectedPoint{};static float projectedCourse=NAN;
  if(!roadFix.valid||projectedPoint.latE6!=lastGpsPoint.latE6||projectedPoint.lonE6!=lastGpsPoint.lonE6||
      isfinite(course)!=isfinite(projectedCourse)||(isfinite(course)&&fabsf(Backcountry::relativeBearing(course,projectedCourse))>=25)){
    roadFix=roadRouter.project(lastGpsPoint,roadProgress,course);projectedPoint=lastGpsPoint;projectedCourse=course;
  }if(!roadFix.valid)return;
  roadProgress=roadFix.progress;
  const bool previousOff=roadOffRoute;
  if(roadFix.off>CONFIG_OFF_ROUTE_METERS){if(!roadOffSince)roadOffSince=millis();roadOffRoute=millis()-roadOffSince>=CONFIG_OFF_ROUTE_DELAY_MS;}
  else{roadOffSince=0;roadOffRoute=false;}
  // Arrival needs the FINAL node, not only projection near a crossing/loop.
  const auto *path=roadRouter.vertices();
  const bool atEnd=roadFix.remaining<20&&Backcountry::distanceMeters(lastGpsPoint,path[roadRouter.count()-1].point)<30&&!roadOffRoute;
  if(atEnd&&!roadArrived){roadArrived=true;voice.stop();screenDirty=true;}
  if(!voice.busy()){
    if(navSession.offRoutePrompt(true,roadOffRoute))sayNavigation("/audio/off_route.wav");
    else if(!roadArrived&&roadFix.off<=CONFIG_OFF_ROUTE_METERS&&
        navSession.prompt(roadFix.cue,roadFix.toTurn,isfinite(freshGpsSpeedKmph())?freshGpsSpeedKmph()/3.6f:0,true,roadOffRoute)){
      const auto turn=roadRouter.cue(roadFix.cue).turn;
      if(turn!=OfflineRouter::Turn::End){
        const char *clip=OfflineRouter::voiceFile(turn);
        if(!navSession.immediate()){
          if(turn==OfflineRouter::Turn::Left)clip="/audio/prepare_left.wav";
          else if(turn==OfflineRouter::Turn::Right)clip="/audio/prepare_right.wav";
          else clip="/audio/maneuver_ahead.wav";
        }sayNavigation(clip);
      }
    }
  }
  if(!roadArrived)endSpoken=false;
  else if(!endSpoken&&!voice.busy()){sayNavigation("/audio/route_ends.wav");endSpoken=true;}
  if(!before.valid||before.cue!=roadFix.cue||fabsf(before.toTurn-roadFix.toTurn)>=10||
       fabsf(before.remaining-roadFix.remaining)>=10||previousOff!=roadOffRoute)screenDirty=true;
}
void handleDrivingTouch(uint16_t x,uint16_t y){
  const DrivingDashboard::Layout layout{screenWidth(),screenHeight()};
  if(y>=8&&y<44){
    if(x>=8&&x<76){openHome();return;}
    if(x>=screenWidth()-86&&x<screenWidth()-8){driveToolsReturn=Page::Driving;driveToolDirectReturn=false;page=Page::DriveTools;driveToolOffset=0;return;}
    if(drivingScreen==2&&x>=80&&x<140){
      // Ignore reset while moving or without a trustworthy speed sample.
      const float speed=freshGpsSpeedKmph();
      if(!gpsHasFix||gpsPositionRejected||!isfinite(speed)||speed>=3){showNotice("Stop with fresh GPS speed to reset trip");return;}
      if(tripResetUntil&&(int32_t)(tripResetUntil-millis())>0){drivingTrip.reset();tripResetUntil=0;}
      else tripResetUntil=millis()+4000;
    }
    return;
  }
  switch(layout.bottomAction(x,y)){
    case 0:drivingScreen=driveDashboard.cycle(drivingScreen,-1);tripResetUntil=0;break;
    case 1:page=Page::Map;break;
    case 2:cameraSound=!cameraSound;if(!cameraSound&&(cameraAudio||driveAdvisoryAudio))voice.stop();saveSettings();break;
    case 3:drivingScreen=driveDashboard.cycle(drivingScreen,1);tripResetUntil=0;break;
  }
}
void handleHomeTouch(uint16_t x,uint16_t y){handleLauncherTouch(x,y,false);}
void handleSystemSettingsTouch(uint16_t x,uint16_t y){handleSettingsRoot(x,y);}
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
    sidebarOpen=false;listOffset=0;appReturn=Page::Map;
    switch(i){
      case 0:settingsOffset=0;mapSettingsReturn=Page::Map;page=Page::Settings;break;
      case 1:settingsOffset=0;layerSettingsReturn=Page::Map;page=Page::Layers;break;
      case 2:if(sdReady)navigation.loadWaypoints();page=Page::Waypoints;break;
      case 3:if(navSession.active())stopNavigation();else{pendingNavMode=NavigationSession::Mode::Gpx;navigationReturn=Page::Map;page=Page::Navigate;}break;
      case 4:if(navSession.active())stopNavigation();else{pendingNavMode=NavigationSession::Mode::Backtrack;navigationReturn=Page::Map;page=Page::Navigate;}break;
      case 5:beginEditor(EditTarget::Bookmark,Page::Map,"Map bookmark");break;
      case 6:loadBookmarks();page=Page::Bookmarks;break;
      case 7:populateRouteElevation();page=Page::Elevation;break;
      case 8:page=Page::Compass;lastHeading=NAN;break;
      case 9:page=Page::Health;break;
      case 10:navigation.readWeatherNote(weatherNote,sizeof(weatherNote));page=Page::Daylight;break;
      case 11:page=Page::Emergency;break;
      case 12:startNewHike();break;
      case 13:settingsOffset=0;appReturn=Page::Map;page=Page::SystemSettings;break;
      case 14:page=Page::Legend;break;
      case 15:openHome();break;
    }return;
  }
  if(destination.active&&x>=12&&x<56&&y>=height-(gloveControls?60:49)){
    stopNavigation();destination.active=false;return;
  }
  if(y>=height-(gloveControls?60:44)&&x>=width-100){
    if(navSession.active())stopNavigation();else if(destination.active){pendingNavMode=NavigationSession::Mode::Driving;navigationReturn=Page::Map;page=Page::Navigate;}
    else page=Page::Emergency;return;
  }
  if(y<(gloveControls?56:42)&&x<44){sidebarOpen=true;mapGesture.active=false;return;}
  if(y<(gloveControls?56:42)&&x>=44&&x<(isPortrait()?136:170)){page=Page::Search;refreshSearch();return;}
  const int16_t size=touchTargetSize(),cx=width-size-8;
  const int16_t cy=height-(gloveControls?196:158),bh=gloveControls?58:38,gap=gloveControls?6:4;
  if(x>=cx&&y>=cy&&y<cy+bh){zoom(true);return;}
  if(x>=cx&&y>=cy+bh+gap&&y<cy+2*bh+gap){zoom(false);return;}
  if(x>=cx-(gloveControls?70:54)&&x<cx&&y>=cy+bh+gap&&y<cy+2*bh+gap)locate();
}
void handleSettingsTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=page==Page::Layers?layerSettingsReturn:mapSettingsReturn;return;}
  const uint8_t total=page==Page::Layers?kLayerCount:kSettingCount;
  if(handlePager(x,y,settingsOffset,total)||y<50||y>=50+listPageSize()*listRowHeight())return;
  if(page==Page::Layers){
    const uint8_t i=settingsOffset+(y-50)/listRowHeight();if(i>=kLayerCount)return;
    layers.*(kSettings[i].field)=!(layers.*(kSettings[i].field));saveSettings();return;
  }
  uint8_t i=settingsOffset+(y-50)/listRowHeight();if(i>=kSettingCount)return;
  i=kMapSettingIds[i];optionReturn=Page::Settings;
  if(i==0){
    qualitySliderActive=true;
    mapQuality=MapQuality::fromSlider(x,24,screenWidth()-24);
    return;
  }
  --i;
  switch(i){
    case 0:optionKind=UiOptions::Kind::Orientation;optionOffset=0;page=Page::Options;return;
    case 1:optionKind=UiOptions::Kind::Units;optionOffset=0;page=Page::Options;return;
    case 2:lowPowerMode=!lowPowerMode;setBacklight();break;
    case 3:gloveControls=!gloveControls;break;
    case 4:optionKind=UiOptions::Kind::Theme;optionOffset=0;page=Page::Options;return;
    case 5:
      optionKind=UiOptions::Kind::LocalTime;optionOffset=0;
      for(uint8_t zone=0;zone<UiOptions::count(optionKind);++zone)if(UiOptions::zones[zone].minutes==utcOffsetMinutes){optionOffset=(zone/listPageSize())*listPageSize();break;}
      page=Page::Options;return;
    case 6:
      if(trackRecording){trackRecording=false;break;}
      if(navigation.backtrackActive){showNotice("Stop Backtrack before recording");break;}
      if(!sdReady){showNotice("SD card required for recording");break;}
      if(!navigation.loadBreadcrumbs()){showNotice(navigation.lastError);break;}
      trackRecording=true;trackBreakNext=navigation.breadcrumbCount>0;break;
  }
  saveSettings();
}
void handleOptionsTouch(uint16_t x,uint16_t y){
  const bool gpsOption=optionKind>=UiOptions::Kind::GpsSource;
  if(y<48&&x<100){page=gpsOption?Page::GpsSettings:optionReturn;return;}
  if(handlePager(x,y,optionOffset,UiOptions::count(optionKind))||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t index=optionOffset+(y-50)/listRowHeight();if(index>=UiOptions::count(optionKind))return;
  switch(optionKind){
    case UiOptions::Kind::GpsSource:
      if(index&&!wifiEnabled){showNotice("Gateway radio setup is disabled for now");return;}
      if(index&&!CONFIG_MESH_EXTERNAL_NODE_ENABLED){showNotice("Enable the external node client in config.h first");return;}
      if(!index&&meshPortOpen&&!GpsPins::separate(gpsRxPin,gpsTxPin,meshRxPin,meshTxPin)){
        showNotice("Disconnect/reassign the radio before direct GPS");return;}
      if(gpsViaGateway!=(index==1)){
        stopNavigation();trackBreakNext=true;gpsViaGateway=index==1;autoDetectGps();
        showNotice(gpsViaGateway?"XIAO GPS: configure PROTO, then Connect":"Direct GPS UART selected");
      }settingsOffset=0;break;
    case UiOptions::Kind::Orientation:setDisplayRotation(index);settingsOffset=0;break;
    case UiOptions::Kind::Units:imperialUnits=index==1;break;
    case UiOptions::Kind::Theme:setManualTheme(index);break;
    case UiOptions::Kind::LocalTime:utcOffsetMinutes=UiOptions::zones[index].minutes;autoZone=false;break;
    case UiOptions::Kind::Volume:voiceVolume=index*20;if(!voiceVolume)voice.stop();break;
    case UiOptions::Kind::MeshBaud:
      if(meshPortOpen){showNotice("Disconnect the radio before changing UART baud");return;}
      meshBaud=UiOptions::bauds[index];break;
    case UiOptions::Kind::GpsBaud:gpsPreferredBaud=UiOptions::bauds[index];autoDetectGps();break;
    case UiOptions::Kind::GpsReceiverBaud:gpsReceiverBaud=UiOptions::bauds[index];requestGpsConfig(GpsConfigurator::Operation::Baud,gpsReceiverBaud);break;
    case UiOptions::Kind::GpsRate:gpsRequestedHz=UiOptions::rates[index];requestGpsConfig(GpsConfigurator::Operation::Rate,gpsRequestedHz);break;
    case UiOptions::Kind::GpsGnss:gpsGnss=index;requestGpsConfig(GpsConfigurator::Operation::Constellations,index);break;
    case UiOptions::Kind::GpsPower:gpsPower=index;requestGpsConfig(GpsConfigurator::Operation::Power,index);break;
  }
  saveSettings();page=gpsOption?Page::GpsSettings:optionReturn;
}
void handleGpsSettingsTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=gpsSettingsReturn;settingsOffset=listOffset=0;return;}
  if(handlePager(x,y,settingsOffset,gpsSettingCount())||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t entry=settingsOffset+(y-50)/listRowHeight();if(entry>=gpsSettingCount())return;
  if(gpsConfigurator.busy()){showNotice("Wait for the current GPS command");return;}
  if(!entry){optionKind=UiOptions::Kind::GpsSource;optionOffset=0;page=Page::Options;return;}
  if(gpsViaGateway){
    if(entry==2){if(!wifiEnabled)showNotice("Use Direct UART while radio setup is disabled");else if(meshPortOpen)disconnectMesh();else page=Page::RadioConnect;}
    else if(entry==3)showNotice("XIAO g1 firmware; GPS RX44 TX43, Enabled, 1s; fixed off");
    return;
  }
  const uint8_t i=entry-1;
  if(i<2){editingMeshPin=false;editingGpsTx=i==1;gpioReplace=true;snprintf(gpioNumber,sizeof(gpioNumber),"%d",editingGpsTx?gpsTxPin:gpsRxPin);page=Page::NumberPad;return;}
  if(i==2){gpsAutoBaud=!gpsAutoBaud;saveSettings();autoDetectGps();return;}
  if(i==4){if(gpsTxPin<0){showNotice("Choose an ESP TX pin first");return;}gpsCommands=!gpsCommands;saveSettings();autoDetectGps();return;}
  if(i==5){requestGpsConfig(GpsConfigurator::Operation::Probe,0);return;}
  if(i==3)optionKind=UiOptions::Kind::GpsBaud;
  else if(i==6)optionKind=UiOptions::Kind::GpsReceiverBaud;
  else if(i==7)optionKind=UiOptions::Kind::GpsRate;
  else if(i==8)optionKind=UiOptions::Kind::GpsGnss;
  else if(i==9)optionKind=UiOptions::Kind::GpsPower;
  else return;
  optionOffset=0;page=Page::Options;
}
void handleNumberPadTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=editingMeshPin?Page::RadioSettings:Page::GpsSettings;return;}
  if(editingGpsTx&&!editingMeshPin&&x>=screenWidth()-92&&y>=50&&y<90){snprintf(gpioNumber,sizeof(gpioNumber),"-1");return;}
  const int16_t width=(screenWidth()-32)/3;
  if(y<120||y>=288||x<10)return;
  const uint8_t col=(x-10)/(width+4),row=(y-120)/42;if(col>=3||((x-10)%(width+4))>=width)return;
  const uint8_t key=row*3+col;size_t n=strlen(gpioNumber);
  if(key==9){gpioReplace=false;if(n)gpioNumber[n-1]=0;return;}
  if(key==11){
    if(!n){showNotice("Enter a GPIO number");return;}
    if(editingMeshPin){
      const int value=atoi(gpioNumber),rx=editingGpsTx?meshRxPin:value,tx=editingGpsTx?value:meshTxPin;
      if(meshPortOpen){showNotice("Disconnect the radio before editing its pins");return;}
      if(!GpsPins::radioPair(rx,tx,gpsViaGateway?-1:gpsRxPin,gpsViaGateway?-1:gpsTxPin)){showNotice("Radio pin conflict / unsafe RX; default RX44 TX43");return;}
      meshRxPin=rx;meshTxPin=tx;saveSettings();page=Page::RadioSettings;return;
    }
    const int value=atoi(gpioNumber),rx=editingGpsTx?gpsRxPin:value,tx=editingGpsTx?value:gpsTxPin;
    if(!GpsPins::pair(rx,tx)){showNotice("Pin unavailable, input-only, or already assigned");return;}
    if(meshPortOpen&&!GpsPins::separate(rx,tx,meshRxPin,meshTxPin)){showNotice("Disconnect/reassign the radio before using its pins");return;}
    gpsRxPin=rx;gpsTxPin=tx;if(tx<0)gpsCommands=false;
    saveSettings();autoDetectGps();page=Page::GpsSettings;return;
  }
  if(gpioReplace||gpioNumber[0]=='-'||(!strcmp(gpioNumber,"0")))n=0;
  gpioReplace=false;
  if(n<2){gpioNumber[n]=key==10?'0':'1'+key;gpioNumber[n+1]=0;}
}
void handleBookmarksTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=appReturn;return;}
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
void handleWaypointsTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=appReturn;return;}
  if(handlePager(x,y,listOffset,navigation.waypointCount+1)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned row=listOffset+(y-50)/listRowHeight();if(row>navigation.waypointCount)return;
  if(!row){if(gpsHasFix)openMark();else openMapMark(view.center);return;}
  const uint8_t index=waypointRow(row-1);
  if(x>=screenWidth()-60){waypointSelected=index;waypointDeleteUntil=0;listOffset=0;page=Page::WaypointActions;return;}
  const auto &w=navigation.waypoints[index];previewDestination(w.point,w.label);
  view.center=w.point;view.metersPerPixel=constrain(CONFIG_WAYPOINT_METERS_PER_PIXEL,CONFIG_MIN_METERS_PER_PIXEL,CONFIG_MAX_METERS_PER_PIXEL);
  following=false;if(sdReady)maps.selectFor(view.center);page=Page::Map;
}
void handleEditorTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){page=editorReturn;if(page==Page::Search)refreshSearch();return;}
  size_t n=strlen(editText);
  const size_t cap=editTarget==EditTarget::RenameWaypoint?39:editTarget==EditTarget::DriveFence?31:editTarget==EditTarget::Waypoint?39:editTarget==EditTarget::Bookmark?27:
                   editTarget==EditTarget::Search?sizeof(searchQuery)-1:editTarget==EditTarget::WifiPassword?63:sizeof(editText)-1;
  if(y>=screenHeight()-58){
    const int16_t w=(screenWidth()-40)/4;
    if(x<16+w){advanceKeyboardLayer();}
    else if(x<24+2*w){if(n<cap){editText[n]=' ';editText[n+1]=0;}}
    else if(x<32+3*w){if(n)editText[n-1]=0;}
    else if(x>=32+3*w){
      if(editTarget==EditTarget::Waypoint)markWaypoint(NavigationData::WaypointType::Custom,editText[0]?editText:"Custom pin");
      else if(editTarget==EditTarget::Bookmark){if(saveBookmark(editText)){loadBookmarks();page=Page::Map;}}
      else if(editTarget==EditTarget::Search){
        snprintf(searchQuery,sizeof(searchQuery),"%s",editText);refreshSearch();page=Page::Search;
      }
      else if(editTarget==EditTarget::MeshMessage){snprintf(meshDraft,sizeof(meshDraft),"%s",editText);page=Page::RadioConfirm;}
      else if(editTarget==EditTarget::WifiPassword){
        WifiLink::connect(WifiLink::state.pendingSsid,editText);page=Page::Wifi;showNotice("Connecting to Wi-Fi");
      }
      else if(editTarget==EditTarget::RenameWaypoint){
        if(waypointSelected<navigation.waypointCount&&navigation.editWaypoint(waypointSelected,editText[0]?editText:"Waypoint",nullptr,navigation.waypoints[waypointSelected].favorite))page=Page::WaypointActions;
        else showNotice(navigation.lastError);
      }
      else if(editTarget==EditTarget::DriveFence){
        bool saved=false;
        if(driveEditingFence>=0&&(unsigned)driveEditingFence<driveFences.count){
          auto &f=driveFences.fences[driveEditingFence];char before[32];memcpy(before,f.label,32);snprintf(f.label,32,"%s",editText[0]?editText:"Reminder");saved=driveFences.save(SD);if(!saved)memcpy(f.label,before,32);
        }else saved=driveFences.add(SD,driveFencePoint,editText[0]?editText:"Reminder");
        if(saved){page=Page::DriveTool;showNotice("Geofence saved");}else showNotice("Geofence save failed / limit reached");
      }
      else{
        if(navigation.saveWeatherNote(editText)){snprintf(weatherNote,sizeof(weatherNote),"%s",editText);page=Page::Daylight;}
        else showNotice(navigation.lastError);
      }
    }return;
  }
  const int16_t top=screenHeight()-216;if(y<top||y>=top+152)return;
  if(gloveControls){
    const char *keys=gloveKeys(keyboardLayer);
    const uint8_t row=(y-top)/50;const int16_t kw=(screenWidth()-16)/6;
    if(x<8||x>=8+kw*6||row>=3)return;
    const size_t i=editorKeyboardPage*18+row*6+(x-8)/kw;
    if(i<strlen(keys)&&n<cap){editText[n]=keys[i];editText[n+1]=0;}return;
  }
  const char *const *rows=keyboardRows(keyboardLayer);
  const uint8_t row=(y-top)/38,length=strlen(rows[row]);const int16_t kw=(screenWidth()-16)/length;
  if(x<8)return;const uint8_t i=(x-8)/kw;
  if(i<length&&n<cap){editText[n]=rows[row][i];editText[n+1]=0;}
}
bool meshDraftFor(uint32_t recipient,Page returnTo){
  if(meshDraft[0]&&meshRecipient!=recipient){
    showNotice("Review or clear the existing draft first");page=Page::RadioConfirm;return false;
  }
  meshRecipient=recipient;meshConfirmReturn=returnTo;return true;
}
void handleRadioTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){
    if(page==Page::Radio)page=appReturn;
    else if(page==Page::RadioMessage)page=Page::RadioInbox;
    else if(page==Page::RadioNode)page=Page::RadioNodes;
    else if(page==Page::RadioChannels)page=meshChannelReturn;
    else if(page==Page::RadioConfirm)page=meshConfirmReturn;
    else page=Page::Radio;
    listOffset=settingsOffset=0;return;
  }
  if(!CONFIG_MESH_EXTERNAL_NODE_ENABLED)return;
  if(page==Page::RadioConnect){
    if(y>=screenHeight()-58&&x>=12&&x<screenWidth()-12){connectMesh();page=Page::Radio;listOffset=0;}
    return;
  }
  if(page==Page::RadioConfirm){
    if(y<screenHeight()-58)return;const int16_t w=(screenWidth()-48)/4;
    if(x>=12&&x<12+w)beginEditor(EditTarget::MeshMessage,Page::RadioConfirm,meshDraft);
    else if(x>=20+w&&x<20+2*w){meshChannelReturn=Page::RadioConfirm;listOffset=0;page=Page::RadioChannels;}
    else if(x>=28+2*w&&x<28+3*w){meshDraft[0]=0;page=Page::Radio;listOffset=0;showNotice("Message draft cleared");}
    else if(x>=36+3*w&&x<36+4*w){
      if(meshClient.sendText(meshRecipient,meshChannel,meshDraft,gpsNavigation.utcEpoch(),millis())){
        meshDraft[0]=0;listOffset=0;page=Page::RadioInbox;showNotice("Submitted to radio; not a delivery confirmation");
      }else showNotice(meshClient.error());
    }return;
  }
  if(page==Page::RadioMessage){
    if(y<screenHeight()-58)return;const auto *m=meshClient.findMessage(meshSelectedMessage);if(!m)return;
    const uint32_t recipient=m->outgoing?m->to:m->from;
    if(!meshDraftFor(recipient,Page::RadioMessage))return;
    meshChannel=m->channel;beginEditor(EditTarget::MeshMessage,Page::RadioConfirm,meshDraft);return;
  }
  if(page==Page::RadioNode){
    const auto *node=meshClient.findNode(meshSelectedNode);if(!node){showNotice("Node report no longer cached");return;}
    if(y>=screenHeight()-58){if(meshDraftFor(node->id,Page::RadioNode))beginEditor(EditTarget::MeshMessage,Page::RadioConfirm,meshDraft);}
    else if(y>=screenHeight()-108){
      if(!node->hasPosition){showNotice("This node has no usable reported location");return;}
      char name[48],label[40];meshName(node->id,name,sizeof(name));snprintf(label,sizeof(label),"Mesh report: %.25s",name);
      previewDestination(node->point,label);view.metersPerPixel=CONFIG_WAYPOINT_METERS_PER_PIXEL;
      if(sdReady)maps.selectFor(view.center);showNotice("Reported location may be stale - verify its time");
    }return;
  }
  uint8_t &offset=page==Page::RadioSettings?settingsOffset:listOffset;
  const uint16_t total=page==Page::Radio?kMeshHubCount:page==Page::RadioSettings?kMeshSettingCount:
      page==Page::RadioNodes?meshClient.nodeCount():page==Page::RadioChannels?8:meshClient.messageCount();
  if(handlePager(x,y,offset,total)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const uint8_t i=offset+(y-50)/listRowHeight();if(i>=total)return;
  if(page==Page::Radio){
    switch(i){
      case 0:if(meshPortOpen)disconnectMesh();else page=Page::RadioConnect;break;
      case 1:loadMeshHistory();listOffset=0;page=Page::RadioInbox;break;
      case 2:
        if(meshDraft[0]){meshConfirmReturn=Page::Radio;page=Page::RadioConfirm;}
        else if(meshDraftFor(MeshtasticClient::Broadcast,Page::Radio))beginEditor(EditTarget::MeshMessage,Page::RadioConfirm);
        break;
      case 3:listOffset=0;page=Page::RadioNodes;break;
      case 4:{
        if(!gpsHasFix||gpsPositionRejected){showNotice("Fresh accepted GPS fix required for sharing");return;}
        if(meshDraft[0]){page=Page::RadioConfirm;showNotice("Review or clear your existing draft first");return;}
        char date[48];meshTime(gpsNavigation.utcEpoch(),date,sizeof(date));
        snprintf(meshDraft,sizeof(meshDraft),"GPS snapshot: %.6f, %.6f at %s",lastGpsPoint.latE6/1000000.0,lastGpsPoint.lonE6/1000000.0,date);
        meshRecipient=MeshtasticClient::Broadcast;meshConfirmReturn=Page::Radio;page=Page::RadioConfirm;break;
      }
      case 5:meshChannelReturn=Page::Radio;listOffset=0;page=Page::RadioChannels;break;
      case 6:settingsOffset=0;page=Page::RadioSettings;break;
    }return;
  }
  if(page==Page::RadioInbox){
    meshSelectedMessage=meshMessageRows[i];if(!meshClient.findMessage(meshSelectedMessage)){showNotice("That message is no longer in the inbox");return;}
    meshClient.markRead(meshSelectedMessage);page=Page::RadioMessage;return;
  }
  if(page==Page::RadioNodes){
    meshSelectedNode=meshNodeRows[i];if(!meshClient.findNode(meshSelectedNode)){showNotice("That node report is no longer cached");return;}
    page=Page::RadioNode;return;
  }
  if(page==Page::RadioChannels){
    if(!meshClient.channel(i).known||!meshClient.channel(i).enabled){showNotice("Connect and choose an enabled radio channel");return;}
    meshChannel=i;saveSettings();page=meshChannelReturn;listOffset=0;return;
  }
  if(page==Page::RadioSettings){
    if(i==3){
      meshSaveHistory=!meshSaveHistory;saveSettings();
      if(meshSaveHistory){loadMeshHistory();for(uint8_t j=0;j<meshClient.messageCount();++j)saveMeshMessage(*meshClient.message(j),nullptr);
        showNotice(meshHistoryFailed?"Chat log needs attention; RAM inbox still works":"Chat history saved on SD without encryption");}
      return;
    }
    if(i==4){showNotice("RX drops can mean missed messages; reconnect to resync");return;}
    if(meshPortOpen){showNotice("Disconnect the radio before editing its UART");return;}
    if(i<2){editingMeshPin=true;editingGpsTx=i==1;gpioReplace=true;
      snprintf(gpioNumber,sizeof(gpioNumber),"%d",editingGpsTx?meshTxPin:meshRxPin);page=Page::NumberPad;
    }else{optionKind=UiOptions::Kind::MeshBaud;optionReturn=Page::RadioSettings;optionOffset=0;page=Page::Options;}
  }
}
void handleDetailTouch(uint16_t x,uint16_t y) {
  if(y<48&&x<100){Backcountry::cancelCompassCalibration();page=page==Page::Coordinates?Page::Health:page==Page::HealthDetails?healthDetailsReturn:page==Page::Device?deviceReturn:appReturn;settingsOffset=listOffset=0;return;}
  if(page==Page::Health){
    if(handlePager(x,y,listOffset,kGpsHubCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
    const uint8_t i=listOffset+(y-50)/listRowHeight();
    if(i==1)page=Page::Coordinates;else if(i==2){page=Page::GpsSettings;gpsSettingsReturn=Page::Health;settingsOffset=0;}else if(i==0){healthDetailsReturn=Page::Health;page=Page::HealthDetails;}
    listOffset=0;return;
  }
  if(page==Page::Device){
    if(y>=screenHeight()-100&&y<screenHeight()-52){
      if(x<screenWidth()/2){
        // Show "Checking..." on the next redraw; the request itself runs after that redraw.
        if(!updateCheckRequested){updateCheckRequested=true;NetCheck::last.status=NetCheck::Status::Checking;screenDirty=true;}
        return;
      }
      maps.clearCache();showNotice("Map cache cleared; SD will reload");return;
    }
    if(y>=screenHeight()-52){
      const uint8_t n=devicePageSize();
      if(x<90)listOffset=listOffset>=n?listOffset-n:0;
      else if(x>screenWidth()-90&&listOffset+n<kDeviceLineCount)listOffset+=n;
      screenDirty=true;
    }
    return;
  }
  if(page==Page::Legend){handlePager(x,y,listOffset,kLegendCount);return;}
  if(page==Page::Coordinates){
    if(y>=screenHeight()-50){if(gpsHasFix)openMark();else openMapMark(displayedPosition());}
    else if(y>=screenHeight()-100)exportCoordinates();
  }else if(page==Page::Daylight&&y>=screenHeight()-50){
    if(x<screenWidth()/2){
      if(!WifiLink::connected())showNotice("Join a Wi-Fi network first");
      else if(!weatherRequested){weatherRequested=true;showNotice("Downloading 14-day weather...");}
    }else beginEditor(EditTarget::Weather,Page::Daylight,weatherNote);
  }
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
  if(destination.active&&x>=12&&x<56&&y>=screenHeight()-(gloveControls?60:49))return true;
  if(y>=screenHeight()-(gloveControls?60:44)&&x>=screenWidth()-100)return true;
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
    touchGuard.lock(millis());
    if(qualitySliderActive){preferences.putUChar("quality",mapQuality);qualitySliderActive=false;}
    mapGesture.active=false;touchWasDown=false;lastMapTap=0;return;
  }
  const bool rawDown=touch==CapacitiveTouch::Result::Pressed;
  if(rawDown){if(y<tft.contentOffset()){touchGuard.lock(millis());touchWasDown=false;return;}y-=tft.contentOffset();}
  static uint16_t lastX=0,lastY=0;
  if(rawDown){lastX=x;lastY=y;}else{x=lastX;y=lastY;}
  const auto guarded=touchGuard.update(rawDown,true,millis());
  const bool down=guarded.down;
  if(alertDialog.active){
    // A modal dialog takes all taps until one of its buttons is pressed.
    if(guarded.pressed)handleAlertTouch(x,y);
    mapGesture.active=false;waypointDragging=false;
    touchWasDown=down;return;
  }
  if(qualitySliderActive){
    if(down&&page==Page::Settings){
      const uint8_t value=MapQuality::fromSlider(x,24,screenWidth()-24);
      if(value!=mapQuality){mapQuality=value;screenDirty=true;}
    }else{preferences.putUChar("quality",mapQuality);qualitySliderActive=false;}
    touchWasDown=down;
    return;
  }
  if(guarded.pressed){
    const Page beforePage=page;const bool beforeSidebar=sidebarOpen;
    if(page!=Page::Home&&y>=screenHeight()-12&&x>=screenWidth()/2-42&&x<=screenWidth()/2+42){openHome();}
    else if(page==Page::Map&&waypointMoving){waypointMovePress(x,y);}
    else if(page==Page::Map&&!isMapControl(x,y)){
      mapGesture=MapGesture{};mapGesture.active=true;mapGesture.startX=mapGesture.x=x;
      mapGesture.startY=mapGesture.y=y;mapGesture.started=millis();mapGesture.origin=view;
    }else switch(page){
      case Page::Home:handleHomeTouch(x,y);break;
      case Page::Other:handleLauncherTouch(x,y,true);break;
      case Page::AppsSettings:handleAppsSettings(x,y);break;
      case Page::AppSettings:handleAppSettings(x,y);break;
      case Page::WaypointActions:handleWaypointActions(x,y);break;
      case Page::Driving:handleDrivingTouch(x,y);break;
      case Page::DriveTools:handleDriveToolsTouch(x,y);break;
      case Page::DriveTool:handleDriveToolTouch(x,y);break;
      case Page::SystemSettings:handleSystemSettingsTouch(x,y);break;
      case Page::Navigate:handleNavigateTouch(x,y);break;
      case Page::Radio:case Page::RadioInbox:case Page::RadioMessage:case Page::RadioNodes:
      case Page::RadioNode:case Page::RadioSettings:case Page::RadioChannels:case Page::RadioConfirm:case Page::RadioConnect:handleRadioTouch(x,y);break;
      case Page::Map:handleMapTouch(x,y);break;
      case Page::Settings:handleSettingsTouch(x,y);break;
      case Page::Layers:handleSettingsTouch(x,y);break;
      case Page::Options:handleOptionsTouch(x,y);break;
      case Page::GpsSettings:handleGpsSettingsTouch(x,y);break;
      case Page::NumberPad:handleNumberPadTouch(x,y);break;
      case Page::Search:handleSearchTouch(x,y);break;
      case Page::Bookmarks:handleBookmarksTouch(x,y);break;
      case Page::Mark:handleMarkTouch(x,y);break;
      case Page::Waypoints:handleWaypointsTouch(x,y);break;
      case Page::Editor:handleEditorTouch(x,y);break;
      case Page::Setup:handleSetupTouch(x,y);break;
      case Page::Wifi:handleWifiTouch(x,y);break;
      case Page::WifiNetwork:handleWifiNetworkTouch(x,y);break;
      case Page::GeneralSettings:handleGeneralSettings(x,y);break;
      case Page::PowerSettings:handlePowerSettings(x,y);break;
      case Page::PhoneHotspot:handlePhoneHotspotTouch(x,y);break;
      default:handleDetailTouch(x,y);break;
    }
    if(!mapGesture.active)screenDirty=true;
    if(page!=beforePage||sidebarOpen!=beforeSidebar){
      touchGuard.lock(millis());touchWasDown=false;mapGesture.active=false;return;
    }
  }
  if(page!=Page::Map){mapGesture.active=false;waypointDragging=false;waypointMoving=false;}
  if(waypointDragging){
    if(down){waypointMovePoint=MapInteraction::pointAtScreen(view,constrain((int)x,8,screenWidth()-8),constrain((int)y,48,screenHeight()-96),screenWidth(),screenHeight());screenDirty=true;}
    else waypointDragging=false;
    touchWasDown=down;return;
  }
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
    }else if(!waypointMoving&&millis()-mapGesture.started>=(gloveControls?800UL:650UL)){
      const GeoPoint point=MapInteraction::pointAtScreen(view,mapGesture.startX,mapGesture.startY,screenWidth(),screenHeight());
      mapGesture.active=false;lastMapTap=0;openMapMark(point);screenDirty=true;
      touchGuard.lock(millis());touchWasDown=false;return;
    }
  }
  if(!down&&touchWasDown&&mapGesture.active){
    if(mapGesture.dragging){
      if(sdReady)maps.selectFor(view.center);screenDirty=true;
    }else if(!waypointMoving){
      const int16_t dx=(int16_t)mapGesture.x-lastMapTapX,dy=(int16_t)mapGesture.y-lastMapTapY;
      if(lastMapTap&&millis()-lastMapTap<400UL&&dx*dx+dy*dy<24*24){
        stopNavigation();destination.active=false;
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

void bootProgress(const char *stage,uint8_t percent){
  Serial.printf("[BOOT] %u%% %s\n",percent,stage);
  loadingScreen("Libremaps",stage,percent);
}
void setup() {
  // Wi-Fi stays off at boot unless the user chose "On at boot" in Settings.
  // Bluetooth stays disabled; Wi-Fi is started in setup() only when requested.
  esp_wifi_stop();
  if(esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_ENABLED)esp_bt_controller_disable();
  Serial.begin(115200);
  SerialDebug::begin();
  Serial.println("[BOOT] Initializing display");
#if CONFIG_BACKLIGHT_PIN >= 0
  pinMode(CONFIG_BACKLIGHT_PIN, OUTPUT);
#endif
#if CONFIG_BOARD_PROFILE == 0
  pinMode(CONFIG_SD_CS,OUTPUT);digitalWrite(CONFIG_SD_CS,HIGH);
#else
  pinMode(1,OUTPUT);digitalWrite(1,HIGH); // Unused audio amplifier disabled.
  Serial.println("OfflineMapNavigator: ES3C35P ST77922 QSPI / SDMMC / touch 0x55");
#endif
  if(!tft.init()){
    Serial.println("Display initialization failed; see the [LCD] diagnostic above");
    while(true)delay(100);
  }
  // The selected display backend owns initialization. Do not send another
  // panel's raw initialization sequence here.
  setDisplayRotation(screenRotation);
  setBacklight();
  bootProgress("Initializing config",10);
  loadSettings();if(wifiAtBoot)WifiLink::setEnabled(true);setDisplayRotation(screenRotation);setBacklight();
  bootProgress("Initializing touch",20);
  if(!capacitiveTouch.begin(CONFIG_TOUCH_SDA_PIN,CONFIG_TOUCH_SCL_PIN))
    Serial.println("Touch unavailable: check board profile, reset and I2C");
  bootProgress(gpsViaGateway?"Preparing XIAO GPS (Connect after PROTO setup)":"Starting GPS baud / protocol detection",28);
  gpsConfigurator.attach(sendGpsCommand,switchGpsBaud,nullptr);
  meshClient.attach(writeMeshFrame,nullptr);meshClient.setMessageHook(saveMeshMessage,nullptr);
  ubxReceiver.setPacketHook(gpsConfigPacket,nullptr);
  autoDetectGps();
  BackgroundService::setHook(serviceGpsBytes);
  bootProgress("Mounting SD card",36);
#if CONFIG_BOARD_PROFILE == 1
  // 4-bit SDMMC first. If the card or wiring rejects it, mount in 1-bit mode
  // so a data-line fault cannot take the whole card offline.
  sdReady=SD.setPins(CONFIG_SDMMC_CLK,CONFIG_SDMMC_CMD,CONFIG_SDMMC_D0,CONFIG_SDMMC_D1,CONFIG_SDMMC_D2,CONFIG_SDMMC_D3)&&SD.begin("/sdcard",false,false,20000);
  if(!sdReady){
    SD.end();
    sdReady=SD.setPins(CONFIG_SDMMC_CLK,CONFIG_SDMMC_CMD,CONFIG_SDMMC_D0)&&SD.begin("/sdcard",true,false,20000);
    Serial.println("[BOOT] SD 4-bit mount failed; using 1-bit");
    sdBusBits=sdReady?1:0;
  }else{
    sdBusBits=4;
    Serial.println("[BOOT] SD mounted in 4-bit mode");
  }
#else
  sdReady = SD.begin(CONFIG_SD_CS, tft.getSPIinstance(), CONFIG_SD_HZ);
#endif
  Serial.println(sdReady?"SD card mounted":"SD unavailable; UI will run without maps");
  if (sdReady) {
    bootProgress("Navigation data stays unloaded until Navigate",44);
    bootProgress("Loading breadcrumb track",53);
    loadBreadcrumbs();
    bootProgress("Loading map bookmarks",62);
    loadBookmarks();
    bootProgress("Loading waypoints",69);
    if(!navigation.loadWaypoints())showNotice(navigation.lastError);
    bootProgress("Loading terrain / weather metadata",76);
    navigation.readWeatherNote(weatherNote,sizeof(weatherNote));
    driveFences.load(SD);driveJournal.load(SD);
    loadMetadata();
    bootProgress("Loading maps",83);
    maps.enableCache(CONFIG_MAP_CACHE_BYTES);
    if (maps.begin()){
      maps.selectFor(view.center);
      bootProgress("Caching a few nearby map tiles",86);
      for(uint8_t tile=0;tile<CONFIG_BOOT_NEIGHBOR_TILES;++tile)maps.prefetchNearby();
    }
  }
  bootProgress("Initializing compass",89);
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
  bootProgress("Checking battery / power",94);
  updateBattery();
  if(!capacitiveTouch.healthy())showNotice("Touch unavailable - check I2C wiring");
  bootProgress(sdReady?"Opening home screen":"SD unavailable; opening home screen",98);
  touchGuard.lock(millis());
  if(!preferences.isKey("setupDone"))beginSetup();
  uiStarted=true;
  redraw();
}

// Keeps the system clock on GPS time while a fix exists. It stays set after the
// fix is lost, so the top bar keeps counting.
void updateClockFromGps(){
  static uint32_t nextAt=0;
  if(millis()<nextAt)return;
  nextAt=millis()+5000;
  GpsNavigation::Utc utc;
  if(gpsNavigation.utc(utc)&&utc.year>=2020&&
     NetCheck::setClockUtc(NetCheck::utcSeconds(utc.year,utc.month,utc.day,utc.hour,utc.minute,utc.second)))
    NetCheck::clockSource="GPS";
}
void loop() {
  SerialDebug::poll(preferences);
  deviceTelemetry.poll();
  updateGps();
  updateClockFromGps();
  // Joining Wi-Fi sets the clock from NTP and the update server, so time is known without GPS.
  static bool wasJoined=false;
  const bool joinedNow=WifiLink::connected();
  if(joinedNow&&!wasJoined)NetCheck::syncClock();
  wasJoined=joinedNow;
  // While joined but without a clock, retry every 10 seconds (NTP first, then the HTTPS sync).
  static uint32_t nextClockRetry=0;
  if(joinedNow&&!NetCheck::clockValid&&millis()>=nextClockRetry){nextClockRetry=millis()+10000UL;NetCheck::syncClock();}
  // Auto time zone: once per join, look up the UTC offset for the position (needs the clock for TLS).
  static uint32_t nextZone=0;
  if(!joinedNow)autoZoneDone=false;
  if(autoZone&&joinedNow&&!autoZoneDone&&NetCheck::clockValid&&millis()>=nextZone){
    nextZone=millis()+30000UL;
    const GeoPoint zp=displayedPosition();int minutes=0;
    if(WeatherSync::fetchUtcOffset(zp.latE6/1000000.0,zp.lonE6/1000000.0,minutes)){autoZoneDone=true;if(minutes!=utcOffsetMinutes){utcOffsetMinutes=(int16_t)minutes;saveSettings();screenDirty=true;}}
  }
  if(!NetCheck::clockValid&&time(nullptr)>=NetCheck::kMinValidTime){NetCheck::clockValid=true;NetCheck::clockSource="NTP";}
  // Checks the tile cache bookkeeping between frames, when no reader holds a lease.
  static uint32_t nextCacheCheck=0;
  if(millis()>=nextCacheCheck){nextCacheCheck=millis()+10000;maps.verifyCache();}
  pollTopBar();
  if(WifiLink::poll(preferences))screenDirty=true;
  if(WifiLink::state.failure!=WifiLink::Failure::None)showWifiFailure();
  if(page==Page::Wifi&&WifiLink::state.scanning){
    const uint32_t phase=millis()/400;
    if(phase!=wifiScanPhase){wifiScanPhase=phase;screenDirty=true;}
  }
  if(waypointDeleteUntil&&(int32_t)(waypointDeleteUntil-millis())<=0){waypointDeleteUntil=0;if(page==Page::WaypointActions)screenDirty=true;}
  if(!voice.busy())cameraAudio=driveAdvisoryAudio=false;
  pollGpsConfiguration();
  pollNavigation(); // Route prompts get the shared speaker before camera advisories.
  drivePoll(millis());
  const uint32_t now=millis();
  static uint32_t lastDrivingDraw=0,lastCameraEvaluation=0;
  if(page==Page::Driving&&now-lastDrivingDraw>=(lowPowerMode?1000UL:500UL)){
    lastDrivingDraw=now;screenDirty=true;
  }
  if(cameraWarnings&&sdReady&&gpsHasFix&&!gpsPositionRejected){
    const auto &fix=gpsNavigation.position();
    const double lat=fix.latE6/1e6,lon=fix.lonE6/1e6;
    const bool complete=cameraAlerts.poll(SD,lat,lon,now);
    if(complete||now-lastCameraEvaluation>=250){
      lastCameraEvaluation=now;cameraAlerts.evaluate(lat,lon,freshGpsCourseDegrees(),freshGpsSpeedKmph(),directionAware,driveProfiles.alertMeters());
      driveEvaluateCameras();
    }
    static uint32_t shownCameraGeneration=0;
    if(shownCameraGeneration!=cameraAlerts.generation){
      shownCameraGeneration=cameraAlerts.generation;
      if(page==Page::Map||page==Page::Driving)screenDirty=true;
    }
    if(cameraSound&&!voice.busy()&&cameraAlerts.canRemember()){
      const auto *candidate=cameraAlerts.pending<0?nullptr:&cameraAlerts.visible[cameraAlerts.pending];
      static uint32_t lastCameraAttempt=0;
      if(candidate&&millis()-lastCameraAttempt>=3000){
        lastCameraAttempt=millis();
        if(voice.playAlert(SD,touchWire,candidate->speed?"/audio/speed_camera.wav":"/audio/alpr_camera.wav",true,cameraSound,voiceVolume)){
          cameraAudio=true;cameraAlerts.acknowledge(*candidate,driveProfiles.alertMeters());cameraAlerts.pending=-1;
        }else if(voice.error()[0])Serial.printf("[CAMERA AUDIO] %s\n",voice.error());
      }
    }
  }else {cameraAlerts.pause();if(cameraAudio)voice.stop();}
  driveSpeak(now);
  updateBattery();
  pollTouch();
  pollSearch();
  pollPhysicalButtons();
  pollCompassCalibration();
  if (screenDirty&&!(touchGuard.engaged()&&(page==Page::RadioInbox||page==Page::RadioNodes))) redraw();
  if(updateCheckRequested){updateCheckRequested=false;NetCheck::check();screenDirty=true;}
  if(weatherRequested){
    weatherRequested=false;
    // Location is rounded to about 1 km by WeatherSync; it is the map centre or GPS fix.
    const GeoPoint p=displayedPosition();
    const NetFetch::Outcome outcome=WeatherSync::downloadForecast(p.latE6/1000000.0,p.lonE6/1000000.0,sdReady);
    char text[96];
    snprintf(text,sizeof(text),"Weather %s: %s (code %d, %.0f KiB)",outcome.result==NetFetch::Result::Ok?WeatherSync::lastSource:"",NetFetch::resultText(outcome.result),outcome.code,outcome.bytes/1024.0);
    showNotice(text);
  }
  static uint32_t lastPrefetch=0;
  if(sdReady&&page==Page::Map&&!sidebarOpen&&!roadRouter.busy()&&!screenDirty&&!touchGuard.engaged()&&view.metersPerPixel<18&&millis()-lastPrefetch>=500){
    lastPrefetch=millis();maps.prefetchNearby();
  }
  delay(lowPowerMode ? 15 : 5);
}
