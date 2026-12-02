// Private launcher, per-app settings, and waypoint action sheets.
void beginEditor(EditTarget target,Page returnTo,const char *initial);
bool handlePager(uint16_t x,uint16_t y,uint8_t &offset,uint16_t total);
void loadBookmarks();void populateRouteElevation();
extern bool driveAdvisoryAudio;
constexpr uint8_t kSystemSettingCount=6;
const char *appSettingNames[]={"Maps","Driving","Waypoints","Weather","Emergency","Bookmarks","Device"};
uint8_t waypointRow(uint8_t row){
  if(!favoritesFirst)return row;unsigned seen=0;
  for(unsigned pass=0;pass<2;++pass)for(unsigned i=0;i<navigation.waypointCount;++i)if(navigation.waypoints[i].favorite==(pass==0)){if(seen++==row)return i;}
  return row;
}
void renderLauncher(bool other){
  tft.fillScreen(C_BG);if(other)pageHeader("Other");else{tft.setTextColor(C_TEXT,C_BG);tft.drawString("Libremaps",16,10,4);}
  static const char *mainNames[]={"Maps","Driving","Waypoints","Compass","Settings","Other"};
  static const uint8_t mainIcons[]={0,12,1,2,5,13};
  static const char *otherNames[]={"Weather","Elevation","Emergency","Device","Bookmarks","Routes"};
  static const uint8_t otherIcons[]={4,9,8,10,7,6};
  const int cw=(screenWidth()-24)/2,ch=(screenHeight()-72)/3;
  for(unsigned i=0;i<6;++i){const int x=12+(i%2)*cw,y=56+(i/2)*ch,cx=x+cw/2,size=min(56,ch-23);
    const uint16_t color=theme==2?C_CARD:i==1?C_GOOD:i==4?C_MUTED:C_BLUE;
    tft.fillRoundRect(cx-size/2,y,size,size,12,color);drawAppSymbol(other?otherIcons[i]:mainIcons[i],cx,y+size/2,size,theme==2?C_TEXT:0xFFFF);
    tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString(other?otherNames[i]:mainNames[i],cx,y+size+3,2);
  }
}
void launchApp(unsigned index,bool other){
  appReturn=other?Page::Other:Page::Home;listOffset=settingsOffset=0;
  if(other)switch(index){
    case 0:page=Page::Daylight;break;case 1:populateRouteElevation();page=Page::Elevation;break;case 2:page=Page::Emergency;break;
    case 3:page=Page::Device;deviceReturn=Page::Other;deviceSdTotal=sdReady?SD.totalBytes():0;deviceSdUsed=sdReady?SD.usedBytes():0;break;
    case 4:loadBookmarks();page=Page::Bookmarks;break;case 5:pendingNavMode=NavigationSession::Mode::Driving;navigationReturn=Page::Other;page=Page::Navigate;break;
  }else switch(index){
    case 0:page=Page::Map;break;case 1:page=Page::Driving;break;case 2:if(sdReady&&!navigation.loadWaypoints())showNotice(navigation.lastError);page=Page::Waypoints;break;
    case 3:page=Page::Compass;lastHeading=NAN;break;case 4:page=Page::SystemSettings;break;case 5:page=Page::Other;break;
  }
}
void handleLauncherTouch(uint16_t x,uint16_t y,bool other){
  if(other&&y<48&&x<100){openHome();return;}if(y<56)return;
  const int cw=(screenWidth()-24)/2,ch=(screenHeight()-72)/3;const unsigned row=(y-56)/ch,col=x>=12+cw?1:0;
  if(row<3&&x>=12&&x<screenWidth()-12)launchApp(row*2+col,other);
}
// Settings root: General, GPS, Wi-Fi, Power, Device information, Apps.
void renderSettingsRoot(){
  pageHeader("Settings");
  static const char *names[]={"General  >","GPS  >",nullptr,"Power  >","Device information","Apps  >"};
  for(unsigned row=0;row<listPageSize()&&settingsOffset+row<kSystemSettingCount;++row){const unsigned i=settingsOffset+row;const int y=50+row*listRowHeight();char text[80];
    if(i==2){if(WifiLink::connected())snprintf(text,sizeof(text),"Wi-Fi: %s",WiFi.SSID().c_str());else snprintf(text,sizeof(text),"Wi-Fi: %s",WifiLink::state.enabled?"not connected":"off");}
    else snprintf(text,sizeof(text),"%s",names[i]);
    roundedButton(10,y,screenWidth()-20,listRowHeight()-4,text);
  }listPager(settingsOffset,kSystemSettingCount);
}
void handleSettingsRoot(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=appReturn==Page::Map?Page::Map:Page::Home;return;}
  if(handlePager(x,y,settingsOffset,kSystemSettingCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned i=settingsOffset+(y-50)/listRowHeight();
  switch(i){
    case 0:page=Page::GeneralSettings;settingsOffset=0;return;
    case 1:appReturn=Page::SystemSettings;page=Page::Health;return;
    case 2:appReturn=Page::SystemSettings;page=Page::Wifi;if(WifiLink::state.enabled)WifiLink::startScan();return;
    case 3:page=Page::PowerSettings;settingsOffset=0;return;
    case 4:deviceReturn=Page::SystemSettings;page=Page::Device;deviceSdTotal=sdReady?SD.totalBytes():0;deviceSdUsed=sdReady?SD.usedBytes():0;return;
    case 5:page=Page::AppsSettings;settingsOffset=0;return;
    default:return;}
}
// General: orientation, appearance, local time, clock format, glove controls.
constexpr uint8_t kGeneralSettingCount=7;
void renderGeneralSettings(){
  pageHeader("General");
  for(unsigned row=0;row<listPageSize()&&settingsOffset+row<kGeneralSettingCount;++row){const unsigned i=settingsOffset+row;const int y=50+row*listRowHeight();char text[80];
    switch(i){case 0:snprintf(text,sizeof(text),"Orientation: %s",isPortrait()?"Portrait":"Landscape");break;case 1:snprintf(text,sizeof(text),"Appearance: %s",theme==0?"Light":theme==1?"Night":"Red");break;
      case 2:snprintf(text,sizeof(text),"Local time / UTC offset");break;case 3:snprintf(text,sizeof(text),"Clock: %s",clock24Hour?"24-hour":"12-hour");break;
      default:text[0]=0;}
    if(i==4)toggleRow(y,"Glove controls",gloveControls);
    else if(i==5)toggleRow(y,"Small status icons",smallStatusIcons);
    else if(i==6)toggleRow(y,"Auto time zone",autoZone);
    else roundedButton(10,y,screenWidth()-20,listRowHeight()-4,text);
  }listPager(settingsOffset,kGeneralSettingCount);
}
void handleGeneralSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::SystemSettings;settingsOffset=0;return;}
  if(handlePager(x,y,settingsOffset,kGeneralSettingCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned i=settingsOffset+(y-50)/listRowHeight();if(i>=kGeneralSettingCount)return;
  optionReturn=Page::GeneralSettings;optionOffset=0;
  switch(i){case 0:optionKind=UiOptions::Kind::Orientation;page=Page::Options;return;case 1:optionKind=UiOptions::Kind::Theme;page=Page::Options;return;
    case 2:optionKind=UiOptions::Kind::LocalTime;page=Page::Options;return;case 3:clock24Hour=!clock24Hour;break;case 4:gloveControls=!gloveControls;break;case 5:smallStatusIcons=!smallStatusIcons;break;case 6:autoZone=!autoZone;autoZoneDone=false;break;
    default:return;}
  saveSettings();
}
// Power: low power mode, and battery / power details.
void renderPowerSettings(){
  pageHeader("Power");
  toggleRow(50,"Low power mode",lowPowerMode);
  roundedButton(10,50+listRowHeight(),screenWidth()-20,listRowHeight()-4,"Battery / power  >");
}
void handlePowerSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::SystemSettings;settingsOffset=0;return;}
  if(y<50||y>=50+2*listRowHeight())return;
  const unsigned i=(y-50)/listRowHeight();
  if(i==0){lowPowerMode=!lowPowerMode;setBacklight();saveSettings();return;}
  healthDetailsReturn=Page::PowerSettings;page=Page::HealthDetails;listOffset=0;
}
void renderAppsSettings(){pageHeader("Apps");for(unsigned row=0;row<listPageSize()&&settingsOffset+row<7;++row)roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,appSettingNames[settingsOffset+row]);listPager(settingsOffset,7);}
unsigned appSettingsRows(){static const unsigned counts[]={9,7,3,2,2,2,2};return counts[appSettingsIndex];}
void renderAppSettings(){
  pageHeader(appSettingNames[appSettingsIndex]);const unsigned count=appSettingsRows();
  static const char *maps[]={"Map appearance / detail","Map layers","Spoken navigation","Voice volume","Top bar in Maps","Compass / calibration","Elevation / terrain","Search: category + nearest tiles","Navigation / routes"};
  static const char *driving[]={"Driving tools","Automatic profiles","Driving sounds","Camera warnings","Approach filtering","Mapped speed assistant","Voice volume"};
  static const char *waypoints[]={"Open saved waypoints","Map waypoint labels","Favorites first"};
  static const char *daylight[]={"Local UTC offset","Edit saved weather note"};
  static const char *emergency[]={"Set Home at fresh GPS fix","GPS / power details"};
  static const char *bookmarks[]={"Saved map bookmarks","Save current map view"};
  static const char *device[]={"Device / storage / cache","Low power"};
  const char **labels=appSettingsIndex==0?maps:appSettingsIndex==1?driving:appSettingsIndex==2?waypoints:appSettingsIndex==3?daylight:appSettingsIndex==4?emergency:appSettingsIndex==5?bookmarks:device;
  for(unsigned row=0;row<listPageSize()&&settingsOffset+row<count;++row){unsigned i=settingsOffset+row;int y=50+row*listRowHeight();bool toggle=false,on=false;
    if(appSettingsIndex==0&&(i==2||i==4)){toggle=true;on=i==2?voiceEnabled:showMapsStatusBar;}
    if(appSettingsIndex==1&&i>=2&&i<=5){toggle=true;on=i==2?cameraSound:i==3?cameraWarnings:i==4?directionAware:speedAssistant;}
    if(appSettingsIndex==2&&i>=1){toggle=true;on=i==1?showWaypointLabels:favoritesFirst;}
    if(appSettingsIndex==6&&i==1){toggle=true;on=lowPowerMode;}
    if(toggle)toggleRow(y,labels[i],on);else roundedButton(10,y,screenWidth()-20,listRowHeight()-4,labels[i]);
  }listPager(settingsOffset,count);
}
void handleAppsSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::SystemSettings;settingsOffset=0;return;}if(handlePager(x,y,settingsOffset,7)||y<50||y>=50+listPageSize()*listRowHeight())return;
  unsigned i=settingsOffset+(y-50)/listRowHeight();if(i>=7)return;appSettingsIndex=i;settingsOffset=0;page=Page::AppSettings;
}
void handleAppSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::AppsSettings;settingsOffset=0;return;}const unsigned count=appSettingsRows();if(handlePager(x,y,settingsOffset,count)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned i=settingsOffset+(y-50)/listRowHeight();if(i>=count)return;appReturn=Page::AppSettings;optionReturn=Page::AppSettings;optionOffset=0;
  auto volume=[](){optionKind=UiOptions::Kind::Volume;page=Page::Options;};
  switch(appSettingsIndex){
    case 0:if(i==0){mapSettingsReturn=Page::AppSettings;settingsOffset=0;page=Page::Settings;}else if(i==1){settingsOffset=0;layerSettingsReturn=Page::AppSettings;page=Page::Layers;}
      else if(i==2){voiceEnabled=!voiceEnabled;if(!voiceEnabled&&!cameraAudio&&!driveAdvisoryAudio)voice.stop();}else if(i==3)volume();else if(i==4)showMapsStatusBar=!showMapsStatusBar;
      else if(i==5){page=Page::Compass;lastHeading=NAN;}else if(i==6){populateRouteElevation();page=Page::Elevation;}else if(i==8){pendingNavMode=NavigationSession::Mode::Driving;navigationReturn=Page::AppSettings;page=Page::Navigate;}else showNotice("Search checks all indexed feature categories");break;
    case 1:if(i==0){driveToolsReturn=Page::AppSettings;driveToolDirectReturn=false;driveToolOffset=0;page=Page::DriveTools;}else if(i==1){driveToolsReturn=Page::AppSettings;driveToolDirectReturn=true;driveTool=1;driveToolOffset=0;page=Page::DriveTool;}else if(i==2){cameraSound=!cameraSound;if(!cameraSound&&(cameraAudio||driveAdvisoryAudio))voice.stop();}
      else if(i==3)cameraWarnings=!cameraWarnings;else if(i==4)directionAware=!directionAware;else if(i==5)speedAssistant=!speedAssistant;else volume();break;
    case 2:if(i==0){if(sdReady)navigation.loadWaypoints();listOffset=0;page=Page::Waypoints;}else if(i==1)showWaypointLabels=!showWaypointLabels;else favoritesFirst=!favoritesFirst;break;
    case 3:if(i==0){optionKind=UiOptions::Kind::LocalTime;page=Page::Options;}else beginEditor(EditTarget::Weather,Page::AppSettings,weatherNote);break;
    case 4:if(i==0){if(gpsHasFix&&!gpsPositionRejected&&sdReady){if(navigation.setHome(gpsNavigation.position(),"Home",gpsNavigation.utcTimeValue()))showNotice("Home saved");else showNotice(navigation.lastError);}else showNotice("Fresh GPS and SD are required");}else page=Page::Health;break;
    case 5:if(i==0){loadBookmarks();listOffset=0;page=Page::Bookmarks;}else beginEditor(EditTarget::Bookmark,Page::AppSettings,"Map bookmark");break;
    case 6:if(i==0){deviceReturn=Page::AppSettings;page=Page::Device;listOffset=0;deviceSdTotal=sdReady?SD.totalBytes():0;deviceSdUsed=sdReady?SD.usedBytes():0;}else{lowPowerMode=!lowPowerMode;setBacklight();}break;
  }saveSettings();
}
void renderWaypointList(){
  pageHeader("Waypoints");
  for(unsigned row=0;row<listPageSize()&&listOffset+row<navigation.waypointCount+1;++row){const unsigned position=listOffset+row,y=50+row*listRowHeight();
    if(!position){roundedButton(10,y,screenWidth()-20,listRowHeight()-4,"+ Mark waypoint");continue;}
    const auto &w=navigation.waypoints[waypointRow(position-1)];char label[72];snprintf(label,sizeof(label),"%s%s: %s",w.favorite?"* ":"",NavigationData::waypointTypeLabel(w.type),w.label);
    roundedButton(10,y,screenWidth()-70,listRowHeight()-4,label);roundedButton(screenWidth()-56,y,46,listRowHeight()-4,"");
    for(int dot=-1;dot<=1;++dot)tft.fillCircle(screenWidth()-33+dot*8,y+(listRowHeight()-4)/2,2,C_TEXT);
  }listPager(listOffset,navigation.waypointCount+1);
}
void renderWaypointActions(){
  pageHeader("Waypoint");if(waypointSelected>=navigation.waypointCount)return;const auto &w=navigation.waypoints[waypointSelected];
  const char *actions[]={"Rename",waypointDeleteUntil&&(int32_t)(waypointDeleteUntil-millis())>0?"Tap again to delete":"Delete","Move on map",w.favorite?"Remove favorite":"Favorite","Hide on SD card"};
  for(unsigned row=0;row<listPageSize()&&listOffset+row<5;++row)roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,actions[listOffset+row]);listPager(listOffset,5);
}
void handleWaypointActions(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::Waypoints;listOffset=0;return;}
  if(waypointSelected>=navigation.waypointCount){page=Page::Waypoints;return;}
  if(handlePager(x,y,listOffset,5)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned i=listOffset+(y-50)/listRowHeight();const auto w=navigation.waypoints[waypointSelected];
  if(i==0)beginEditor(EditTarget::RenameWaypoint,Page::WaypointActions,w.label);
  else if(i==1){if(waypointDeleteUntil&&(int32_t)(waypointDeleteUntil-millis())>0){if(navigation.removeWaypoint(waypointSelected,false)){page=Page::Waypoints;listOffset=0;}else showNotice(navigation.lastError);waypointDeleteUntil=0;}else waypointDeleteUntil=millis()+4000;}
  else if(i==2){waypointMovePoint=w.point;waypointMoving=true;waypointDragging=false;view.center=w.point;view.metersPerPixel=CONFIG_WAYPOINT_METERS_PER_PIXEL;following=false;sidebarOpen=false;if(sdReady)maps.selectFor(view.center);page=Page::Map;}
  else if(i==3){if(!navigation.editWaypoint(waypointSelected,nullptr,nullptr,!w.favorite))showNotice(navigation.lastError);}
  else if(i==4){if(navigation.removeWaypoint(waypointSelected,true)){page=Page::Waypoints;listOffset=0;showNotice("Waypoint stored in hidden SD archive");}else showNotice(navigation.lastError);}
}
void drawWaypointMove(){
  if(!waypointMoving)return;int16_t x,y;project(waypointMovePoint,view,x,y);tft.fillCircle(x,y,10,C_ALERT);tft.drawCircle(x,y,13,C_CARD);
  tft.fillRoundRect(8,screenHeight()-82,screenWidth()-16,66,8,C_CARD);tft.setTextColor(C_TEXT,C_CARD);drawFittedText("Drag the red pin to move this waypoint",16,screenHeight()-79,screenWidth()-32,1);
  roundedButton(16,screenHeight()-62,(screenWidth()-40)/2,40,"Cancel");roundedButton(24+(screenWidth()-40)/2,screenHeight()-62,(screenWidth()-40)/2,40,"Save");
}
void waypointMovePress(uint16_t x,uint16_t y){
  if(y>=screenHeight()-62&&y<screenHeight()-22){
    if(x<screenWidth()/2){waypointMoving=waypointDragging=false;page=Page::Waypoints;listOffset=0;}
    else if(navigation.editWaypoint(waypointSelected,nullptr,&waypointMovePoint,navigation.waypoints[waypointSelected].favorite)){waypointMoving=waypointDragging=false;page=Page::Waypoints;listOffset=0;}
    else showNotice(navigation.lastError);return;
  }
  int16_t px,py;project(waypointMovePoint,view,px,py);const int dx=int(x)-px,dy=int(y)-py;
  if(dx*dx+dy*dy<=28*28){waypointDragging=true;return;}
  // Drag empty map to pan; this does not alter the waypoint until Save.
  mapGesture=MapGesture{};mapGesture.active=true;mapGesture.startX=mapGesture.x=x;mapGesture.startY=mapGesture.y=y;mapGesture.started=millis();mapGesture.origin=view;
}
