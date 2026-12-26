// Private launcher, per-app settings, and waypoint action sheets.
void beginEditor(EditTarget target,Page returnTo,const char *initial);
namespace wx{void open();}
namespace online{void openCameraData();}
namespace mapdlui{void open(Page returnTo);}
namespace chatui{void open();}
namespace mathui{void open();}
namespace wo{void open();bool busy();}
namespace bike{void open();}
namespace help{void open();}
namespace trails{void open();}
namespace meshui{void open();}
bool handlePager(uint16_t x,uint16_t y,uint8_t &offset,uint16_t total);
void loadBookmarks();void populateRouteElevation();
extern bool driveAdvisoryAudio;
constexpr uint8_t kSystemSettingCount=12;
const char *appSettingNames[]={"Maps","Driving","Waypoints","Weather","Trails"};
constexpr uint8_t kAppSettingPages=5;
uint8_t waypointRow(uint8_t row){
  if(!favoritesFirst)return row;unsigned seen=0;
  for(unsigned pass=0;pass<2;++pass)for(unsigned i=0;i<navigation.waypointCount;++i)if(navigation.waypoints[i].favorite==(pass==0)){if(seen++==row)return i;}
  return row;
}
// Home screen: a flat list of apps shown in pages, swiped sideways. 6 per page, 4 with glove controls.
// Display order is the user's (Settings > General > Home screen > Arrange apps).
struct HomeApp{const char *name;uint8_t icon;};
// The row number is the app id, which saved layouts and Autostart use, so rows are never renumbered.
// Ids 7 to 11 (Elevation, Emergency, Device, Bookmarks, Routes) open from Settings.
static const HomeApp kHomeAppTable[kAppIds]={
  {"Maps",0},{"Driving",12},{"Waypoints",1},{"Compass",2},{"Settings",5},{"Workout",16},{"Weather",4},
  {"",0},{"",0},{"",0},{"",0},{"",0},{"Assistant",14},{"Calculator",15},{"Trails",17},{"Meshtastic",18},{"Bike",19}};
uint8_t homePerPage(){return gloveControls?4:6;}
uint8_t homePageCount(){return (kHomeApps+homePerPage()-1)/homePerPage();}
struct HomeGeom{int cols,rows,cw,ch,size;};
HomeGeom homeGeom(int reserve){
  HomeGeom g;g.cols=(isPortrait()||gloveControls)?2:3;g.rows=(homePerPage()+g.cols-1)/g.cols;
  g.cw=(screenWidth()-24)/g.cols;g.ch=(screenHeight()-56-reserve)/g.rows;g.size=min(gloveControls?72:56,g.ch-23);return g;
}
int homeSlotAt(const HomeGeom &g,int x,int y){
  if(x<12||x>=12+g.cols*g.cw||y<56)return -1;
  const int row=(y-56)/g.ch;if(row>=g.rows)return -1;
  const int slot=row*g.cols+(x-12)/g.cw;return slot<homePerPage()?slot:-1;
}
void drawHomeTile(uint8_t app,int x,int y,const HomeGeom &g){
  const int cx=x+g.cw/2;
  if(!appicons::draw(tft,kHomeAppTable[app].icon,cx-g.size/2,y,g.size,12,C_BG,theme==2)){  // no picture: tile and drawn symbol
    const bool mesh=kHomeAppTable[app].icon==18;  // Meshtastic green tile with a dark mark
    const uint16_t color=theme==2?C_CARD:mesh?meshui::rgb8(103,234,148):(app==1||app==14)?C_GOOD:app==4?C_MUTED:C_BLUE;
    tft.fillRoundRect(cx-g.size/2,y,g.size,g.size,12,color);
    drawAppSymbol(kHomeAppTable[app].icon,cx,y+g.size/2,g.size,theme==2?C_TEXT:mesh?meshui::rgb8(28,30,40):0xFFFF);
  }
  tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString(kHomeAppTable[app].name,cx,y+g.size+3,2);
}
void drawHomePage(int pageIndex,int dx,const HomeGeom &g,int skipOrder=-1){
  const int per=homePerPage();
  for(int s=0;s<per;++s){
    const int order=pageIndex*per+s;if(order>=kHomeApps)break;
    const int x=12+(s%g.cols)*g.cw+dx,y=56+(s/g.cols)*g.ch;
    if(x>=screenWidth()||x+g.cw<=0)continue;
    if(order==skipOrder){tft.drawRoundRect(x+g.cw/2-g.size/2,y,g.size,g.size,12,C_MUTED);continue;}
    drawHomeTile(homeOrder[order],x,y,g);
  }
}
struct HomeGesture{bool active=false,dragging=false,anim=false;int16_t startX=0,startY=0,x=0,y=0,offset=0,from=0,to=0;int8_t dir=0;uint32_t started=0,animStart=0,lastSeen=0;};
HomeGesture homeGest;
void renderHome(){
  tft.fillScreen(C_BG);tft.setTextColor(C_TEXT,C_BG);meshui::put("Libremaps",16,14,C_TEXT,meshui::Face::Title);
  const int count=homePageCount();if(homePageIndex>=count)homePageIndex=count-1;
  const HomeGeom g=homeGeom(22);const int off=homeGest.offset;
  drawHomePage(homePageIndex,off,g);
  if(off<0&&homePageIndex+1<count)drawHomePage(homePageIndex+1,off+screenWidth(),g);
  if(off>0&&homePageIndex>0)drawHomePage(homePageIndex-1,off-screenWidth(),g);
  if(count>1){
    const int y=screenHeight()-12,x0=screenWidth()/2-(count-1)*7;
    for(int i=0;i<count;++i){if(i==homePageIndex)tft.fillCircle(x0+i*14,y,4,C_TEXT);else tft.fillCircle(x0+i*14,y,3,C_MUTED);}
  }
}
void launchApp(uint8_t app){
  appReturn=Page::Home;listOffset=settingsOffset=0;
  switch(app){
    case 0:page=Page::Map;break;case 1:page=Page::Driving;break;
    case 2:if(sdReady&&!navigation.loadWaypoints())showNotice(navigation.lastError);page=Page::Waypoints;break;
    case 3:page=Page::Compass;lastHeading=NAN;break;case 4:page=Page::SystemSettings;break;case 5:wo::open();break;
    case 6:wx::open();break;
    case 12:chatui::open();break;case 13:mathui::open();break;case 14:trails::open();break;case 15:meshui::open();break;
    case 16:if(wo::busy()){showNotice("End the current workout first");wo::open();}else bike::open();break;
  }
}
static const uint8_t kVisibleApps[]={0,1,2,3,4,5,16,6,12,13,14,15};  // Bike is left out where it cannot run
void resetHomeOrder(){uint8_t used=0;for(uint8_t app:kVisibleApps)if(app!=16||kHomeApps==sizeof(kVisibleApps))homeOrder[used++]=app;}
void loadHomeOrder(){
  homeAnimate=preferences.getBool("homeAnim",true);
  // An older layout (16 apps) keeps its order; the apps that left Home are skipped.
  uint8_t saved[kAppIds]={};size_t n=preferences.getBytesLength("homeOrd2");
  if(n&&n<=kHomeApps)preferences.getBytes("homeOrd2",saved,n);  // shorter when an app was added since
  else{n=preferences.getBytesLength("homeOrd");if(n==16)preferences.getBytes("homeOrd",saved,n);else n=0;}
  uint8_t used=0;bool seen[kAppIds]={};
  auto add=[&](uint8_t app){if(used<kHomeApps&&app<kAppIds&&!seen[app]&&(app!=16||kHomeApps==sizeof(kVisibleApps))&&memchr(kVisibleApps,app,sizeof(kVisibleApps))){seen[app]=true;homeOrder[used++]=app;}};
  for(size_t i=0;i<n;++i)add(saved[i]);
  for(uint8_t app:kVisibleApps)add(app);  // anything missing goes last
}
void startHomeAnim(int dir){
  auto &g=homeGest;const int w=screenWidth();
  if(!homeAnimate){if(dir)homePageIndex+=dir;g.offset=0;screenDirty=true;return;}
  g.from=g.offset;g.to=dir==0?0:(dir>0?-w:w);g.dir=dir;
  if(g.from==g.to){homePageIndex+=dir;g.offset=0;screenDirty=true;return;}
  g.anim=true;g.animStart=millis();screenDirty=true;
}
// Ends a drag: picks the page the swipe landed on and slides there (or snaps back).
void finishHomeDrag(bool allowFlick){
  auto &g=homeGest;g.active=false;g.dragging=false;
  const int dx=(int)g.x-g.startX;int dir=0;
  const bool flick=allowFlick&&millis()-g.started<350&&abs(dx)>36;
  if(abs(dx)>=screenWidth()/4||flick)dir=dx<0?1:-1;
  const int target=homePageIndex+dir;if(target<0||target>=homePageCount())dir=0;
  startHomeAnim(dir);
}
// Called every loop: advances the slide animation with an ease-out curve.
void pollHomeAnim(){
  auto &g=homeGest;
  // The touch driver can drop a finger mid-swipe without reporting a release: settle instead of freezing.
  if(g.active&&g.dragging&&!g.anim&&millis()-g.lastSeen>120)finishHomeDrag(false);
  if(!g.anim)return;
  if(page!=Page::Home){g.anim=false;g.offset=0;return;}
  const float t=(millis()-g.animStart)/220.0f;
  if(t>=1.0f){g.anim=false;homePageIndex+=g.dir;g.offset=0;screenDirty=true;return;}
  const float inv=1.0f-t,eased=1.0f-inv*inv*inv;
  g.offset=(int16_t)(g.from+(g.to-g.from)*eased);screenDirty=true;
}
// Home touch: a horizontal drag pages, a tap launches. Called every poll while the Home page is up.
void homeTouch(bool pressed,bool down,uint16_t x,uint16_t y){
  auto &g=homeGest;
  if(g.anim){g.active=false;return;}
  if(pressed&&!g.active){g.active=true;g.dragging=false;g.startX=g.x=x;g.startY=g.y=y;g.started=g.lastSeen=millis();g.offset=0;}
  if(!g.active)return;
  g.lastSeen=millis();
  const int count=homePageCount();
  if(down){
    g.x=x;g.y=y;const int dx=(int)x-g.startX;
    if(!g.dragging&&abs(dx)>(gloveControls?18:12)&&abs(dx)>abs((int)y-g.startY))g.dragging=true;
    if(g.dragging&&homeAnimate){
      int off=dx;if((off>0&&homePageIndex==0)||(off<0&&homePageIndex+1>=count))off/=3;
      off=constrain(off,-(int)screenWidth(),(int)screenWidth());
      if(off!=g.offset){g.offset=off;screenDirty=true;}
    }
    return;
  }
  if(g.dragging){finishHomeDrag(true);return;}
  g.active=false;
  const HomeGeom geo=homeGeom(22);const int slot=homeSlotAt(geo,g.startX,g.startY);
  if(slot<0)return;const int order=homePageIndex*homePerPage()+slot;
  if(order<kHomeApps)launchApp(homeOrder[order]);
}
// Settings root. Emergency, bookmarks, routes and elevation used to be apps on Home.
void renderSettingsRoot(){
  pageHeader("Settings");
  static const char *names[]={"General  >","GPS  >",nullptr,"Power  >","Device information","Apps  >","Autostart  >","Help  >","Emergency  >","Bookmarks  >","Routes  >","Elevation  >"};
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
    case 6:page=Page::Autostart;return;
    case 7:help::open();return;
    case 8:appReturn=Page::SystemSettings;page=Page::Emergency;return;
    case 9:appReturn=Page::SystemSettings;loadBookmarks();listOffset=0;page=Page::Bookmarks;return;
    case 10:pendingNavMode=NavigationSession::Mode::Driving;navigationReturn=Page::SystemSettings;page=Page::Navigate;return;
    case 11:appReturn=Page::SystemSettings;populateRouteElevation();page=Page::Elevation;return;
    default:return;}
}
// General: orientation, appearance, local time, clock format, glove controls.
constexpr uint8_t kGeneralSettingCount=12;
static const uint8_t kGeneralOrder[kGeneralSettingCount]={10,11,1,0,2,3,6,4,7,8,5,9};
void renderGeneralSettings(){
  pageHeader("General");
  for(unsigned row=0;row<listPageSize()&&settingsOffset+row<kGeneralSettingCount;++row){const unsigned i=kGeneralOrder[settingsOffset+row];const int y=50+row*listRowHeight();char text[80];
    switch(i){case 0:snprintf(text,sizeof(text),"Orientation: %s",isPortrait()?"Portrait":"Landscape");break;case 1:snprintf(text,sizeof(text),"Appearance: %s",theme==0?"Light":theme==1?"Night":"Red");break;
      case 2:snprintf(text,sizeof(text),"Local time / UTC offset");break;case 3:snprintf(text,sizeof(text),"Clock: %s",clock24Hour?"24-hour":"12-hour");break;case 7:snprintf(text,sizeof(text),"Home screen  >");break;
      case 10:snprintf(text,sizeof(text),"Units: %s",imperialUnits?"Imperial (mi, ft)":"Metric (km, m)");break;
      case 11:{char name[16];UiOptions::label(UiOptions::Kind::Keyboard,keyboardLayout,name,sizeof(name));snprintf(text,sizeof(text),"Keyboard: %s",name);break;}
      default:text[0]=0;}
    if(i==4)toggleRow(y,"Glove controls",gloveControls);
    else if(i==5)toggleRow(y,"Small status icons",smallStatusIcons);
    else if(i==6)toggleRow(y,"Auto time zone",autoZone);
    else if(i==8)toggleRow(y,"Scrolling lists (off: Prev / Next)",scrollLists);
    else if(i==9)toggleRow(y,"Minor alerts (e.g. waiting for GPS)",minorAlerts);
    else roundedButton(10,y,screenWidth()-20,listRowHeight()-4,text);
  }listPager(settingsOffset,kGeneralSettingCount);
}
void handleGeneralSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::SystemSettings;settingsOffset=0;return;}
  if(handlePager(x,y,settingsOffset,kGeneralSettingCount)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned at=settingsOffset+(y-50)/listRowHeight();if(at>=kGeneralSettingCount)return;const unsigned i=kGeneralOrder[at];
  optionReturn=Page::GeneralSettings;optionOffset=0;
  switch(i){case 0:optionKind=UiOptions::Kind::Orientation;page=Page::Options;return;case 1:optionKind=UiOptions::Kind::Theme;page=Page::Options;return;
    case 2:optionKind=UiOptions::Kind::LocalTime;page=Page::Options;return;case 7:page=Page::HomeSettings;return;case 10:imperialUnits=!imperialUnits;break;case 11:optionKind=UiOptions::Kind::Keyboard;page=Page::Options;return;case 3:clock24Hour=!clock24Hour;break;case 4:gloveControls=!gloveControls;break;case 5:smallStatusIcons=!smallStatusIcons;break;case 6:autoZone=!autoZone;autoZoneDone=false;break;case 8:scrollLists=!scrollLists;listOffset=settingsOffset=optionOffset=menuOffset=0;break;case 9:minorAlerts=!minorAlerts;break;
    default:return;}
  saveSettings();
}
// Settings > Autostart: for a device left in a car or on a bike. Once the device has finished
// starting, it opens the chosen app by itself. Maps opens at the last known position.
void renderAutostart(){
  pageHeader("Autostart");
  const int rowH=listRowHeight(),W=screenWidth();
  toggleRow(50,"Autostart",autostartOn);
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("When the device has started, open:",12,50+rowH+2,2);
  static const char *names[]={"Maps (last known position)","Driving","Weather","Workout"};
  for(uint8_t i=0;i<4;++i){
    choiceRow(10,50+rowH+24+i*rowH,W-20,rowH-4,names[i],i==autostartApp);
  }
  tft.setTextColor(C_MUTED,C_BG);
  drawFittedText("Tap the bar at the bottom of any screen to go home.",12,50+rowH+28+4*rowH,W-24,1);
}
void handleAutostart(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::SystemSettings;settingsOffset=0;return;}
  const int rowH=listRowHeight();
  if(y>=50&&y<50+rowH){autostartOn=!autostartOn;saveSettings();return;}
  const int first=50+rowH+24;
  if(y>=first&&y<first+4*rowH){autostartApp=(uint8_t)((y-first)/rowH);saveSettings();}
}
// General > Home screen: swipe animation switch, drag-to-arrange, reset order.
struct HomeArrangeState{bool dragging=false;int from=-1;int16_t x=0,y=0;uint32_t hoverSince=0,lastDraw=0;uint8_t pageIndex=0;};
HomeArrangeState homeArr;
void renderHomeSettings(){
  pageHeader("Home screen");
  toggleRow(50,"Swipe animation",homeAnimate);
  roundedButton(10,50+listRowHeight(),screenWidth()-20,listRowHeight()-4,"Arrange apps  >");
  roundedButton(10,50+2*listRowHeight(),screenWidth()-20,listRowHeight()-4,"Reset app order");
  tft.setTextColor(C_MUTED,C_BG);tft.drawString("Swipe left or right on Home to change page.",12,56+3*listRowHeight(),1);
}
void handleHomeSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::GeneralSettings;settingsOffset=0;return;}
  if(y<50)return;const unsigned row=(y-50)/listRowHeight();
  switch(row){
    case 0:homeAnimate=!homeAnimate;saveSettings();break;
    case 1:homeArr=HomeArrangeState{};homeArr.pageIndex=homePageIndex;page=Page::HomeArrange;break;
    case 2:resetHomeOrder();saveSettings();showNotice("App order reset");break;
  }
}
void renderHomeArrange(){
  pageHeader("Arrange apps");
  const int count=homePageCount();if(homeArr.pageIndex>=count)homeArr.pageIndex=count-1;
  const HomeGeom g=homeGeom(56);
  drawHomePage(homeArr.pageIndex,0,g,homeArr.dragging?homeArr.from:-1);
  if(homeArr.dragging){
    const int slot=homeSlotAt(g,homeArr.x,homeArr.y);
    if(slot>=0&&homeArr.pageIndex*homePerPage()+slot<kHomeApps)
      tft.drawRoundRect(12+(slot%g.cols)*g.cw+2,56+(slot/g.cols)*g.ch,g.cw-4,g.ch-4,10,C_GOOD);
    drawHomeTile(homeOrder[homeArr.from],homeArr.x-g.cw/2,homeArr.y-g.size/2,g);
  }
  if(homeArr.pageIndex>0)roundedButton(10,screenHeight()-48,72,40,"Prev");
  if(homeArr.pageIndex+1<count)roundedButton(screenWidth()-82,screenHeight()-48,72,40,"Next");
  tft.setTextColor(C_MUTED,C_BG);tft.drawCentreString(homeArr.dragging?"Hold in a corner":"Drag an app",screenWidth()/2,screenHeight()-42,2);
}
void handleHomeArrange(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::HomeSettings;return;}
  const int count=homePageCount();
  if(y>=screenHeight()-48){
    if(x<82&&homeArr.pageIndex>0)--homeArr.pageIndex;else if(x>=screenWidth()-82&&homeArr.pageIndex+1<count)++homeArr.pageIndex;
    return;
  }
  const HomeGeom g=homeGeom(56);const int slot=homeSlotAt(g,x,y);if(slot<0)return;
  const int order=homeArr.pageIndex*homePerPage()+slot;
  if(order<kHomeApps){homeArr.dragging=true;homeArr.from=order;homeArr.x=x;homeArr.y=y;homeArr.hoverSince=0;}
}
// Follows the finger while an app is lifted, flips pages at the bottom corners, and drops on release.
void homeArrangeTrack(bool down,uint16_t x,uint16_t y){
  auto &a=homeArr;if(page!=Page::HomeArrange){a.dragging=false;return;}
  if(!a.dragging)return;
  const int count=homePageCount();
  if(down){
    a.x=x;a.y=y;int dir=0;
    if(y>=screenHeight()-56){if(x<110)dir=-1;else if(x>=screenWidth()-110)dir=1;}
    if(dir&&(dir<0?a.pageIndex>0:a.pageIndex+1<count)){
      if(!a.hoverSince)a.hoverSince=millis();
      else if(millis()-a.hoverSince>=500){a.pageIndex+=dir;a.hoverSince=millis()+300;screenDirty=true;}
    }else a.hoverSince=0;
    if(millis()-a.lastDraw>=40){a.lastDraw=millis();screenDirty=true;}
    return;
  }
  a.dragging=false;screenDirty=true;
  const HomeGeom g=homeGeom(56);const int slot=homeSlotAt(g,a.x,a.y);if(slot<0)return;
  int to=a.pageIndex*homePerPage()+slot;if(to>=kHomeApps)to=kHomeApps-1;if(to==a.from)return;
  const uint8_t moved=homeOrder[a.from];
  if(to<a.from)for(int i=a.from;i>to;--i)homeOrder[i]=homeOrder[i-1];else for(int i=a.from;i<to;++i)homeOrder[i]=homeOrder[i+1];
  homeOrder[to]=moved;saveSettings();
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
void renderAppsSettings(){pageHeader("Apps");for(unsigned row=0;row<listPageSize()&&settingsOffset+row<kAppSettingPages;++row)roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,appSettingNames[settingsOffset+row]);listPager(settingsOffset,kAppSettingPages);}
unsigned appSettingsRows(){static const unsigned counts[]={10,7,4,2,1};return counts[appSettingsIndex];}
void renderAppSettings(){
  pageHeader(appSettingNames[appSettingsIndex]);const unsigned count=appSettingsRows();
  static const char *maps[]={"Download maps (Wi-Fi)  >","Map detail and style","Map layers","Spoken navigation","Voice volume","Show status bar in Maps","Compass and calibration","About map search","Camera data download","Bookmark this map view"};
  static const char *driving[]={"Driving tools","Driving profile","Camera sounds","Camera warnings","Warn only for cameras ahead","Speed limit alerts","Voice volume"};
  static const char *waypoints[]={"Open saved waypoints","Map waypoint labels","Favorites first","Save Home at my position"};
  static const char *daylight[]={"Time zone","Weather note"};
  static const char *trailApp[]={"Hide roads (street-named map trails)"};
  const char **labels=appSettingsIndex==0?maps:appSettingsIndex==1?driving:appSettingsIndex==2?waypoints:appSettingsIndex==3?daylight:trailApp;
  for(unsigned row=0;row<listPageSize()&&settingsOffset+row<count;++row){unsigned i=settingsOffset+row;int y=50+row*listRowHeight();bool toggle=false,on=false;
    if(appSettingsIndex==0&&(i==3||i==5)){toggle=true;on=i==3?voiceEnabled:showMapsStatusBar;}
    if(appSettingsIndex==1&&i>=2&&i<=5){toggle=true;on=i==2?cameraSound:i==3?cameraWarnings:i==4?directionAware:speedAssistant;}
    if(appSettingsIndex==2&&(i==1||i==2)){toggle=true;on=i==1?showWaypointLabels:favoritesFirst;}
    if(appSettingsIndex==4){toggle=true;on=trailsHideRoads;}
    if(toggle)toggleRow(y,labels[i],on);else roundedButton(10,y,screenWidth()-20,listRowHeight()-4,labels[i]);
  }listPager(settingsOffset,count);
}
void handleAppsSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::SystemSettings;settingsOffset=0;return;}if(handlePager(x,y,settingsOffset,kAppSettingPages)||y<50||y>=50+listPageSize()*listRowHeight())return;
  unsigned i=settingsOffset+(y-50)/listRowHeight();if(i>=kAppSettingPages)return;appSettingsIndex=i;settingsOffset=0;page=Page::AppSettings;
}
void handleAppSettings(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::AppsSettings;settingsOffset=0;return;}const unsigned count=appSettingsRows();if(handlePager(x,y,settingsOffset,count)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned i=settingsOffset+(y-50)/listRowHeight();if(i>=count)return;appReturn=Page::AppSettings;optionReturn=Page::AppSettings;optionOffset=0;
  auto volume=[](){optionKind=UiOptions::Kind::Volume;page=Page::Options;};
  switch(appSettingsIndex){
    case 0:if(i==0)mapdlui::open(Page::AppSettings);else if(i==1){mapSettingsReturn=Page::AppSettings;settingsOffset=0;page=Page::Settings;}else if(i==2){settingsOffset=0;layerSettingsReturn=Page::AppSettings;page=Page::Layers;}
      else if(i==3){voiceEnabled=!voiceEnabled;if(!voiceEnabled&&!cameraAudio&&!driveAdvisoryAudio)voice.stop();}else if(i==4)volume();else if(i==5)showMapsStatusBar=!showMapsStatusBar;
      else if(i==6){page=Page::Compass;lastHeading=NAN;}else if(i==8)online::openCameraData();
      else if(i==9)beginEditor(EditTarget::Bookmark,Page::AppSettings,"Map bookmark");else showNotice("Search checks all indexed feature categories");break;
    case 1:if(i==0){driveToolsReturn=Page::AppSettings;driveToolDirectReturn=false;driveToolOffset=0;page=Page::DriveTools;}else if(i==1){driveToolsReturn=Page::AppSettings;driveToolDirectReturn=true;driveTool=1;driveToolOffset=0;page=Page::DriveTool;}else if(i==2){cameraSound=!cameraSound;if(!cameraSound&&(cameraAudio||driveAdvisoryAudio))voice.stop();}
      else if(i==3)cameraWarnings=!cameraWarnings;else if(i==4)directionAware=!directionAware;else if(i==5)speedAssistant=!speedAssistant;else volume();break;
    case 2:if(i==0){if(sdReady)navigation.loadWaypoints();listOffset=0;page=Page::Waypoints;}else if(i==1)showWaypointLabels=!showWaypointLabels;else if(i==2)favoritesFirst=!favoritesFirst;
      else if(gpsHasFix&&!gpsPositionRejected&&sdReady)showNotice(navigation.setHome(gpsNavigation.position(),"Home",gpsNavigation.utcTimeValue())?"Home saved":navigation.lastError);
      else showNotice("Fresh GPS and SD are required");break;
    case 3:if(i==0){optionKind=UiOptions::Kind::LocalTime;page=Page::Options;}else beginEditor(EditTarget::Weather,Page::AppSettings,weatherNote);break;
    case 4:trailsHideRoads=!trailsHideRoads;break;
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
  const char *actions[]={"Rename","Delete","Move on map",w.favorite?"Remove favorite":"Favorite","Hide on SD card"};
  for(unsigned row=0;row<listPageSize()&&listOffset+row<5;++row)roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,actions[listOffset+row]);listPager(listOffset,5);
}
void handleWaypointActions(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=Page::Waypoints;listOffset=0;return;}
  if(waypointSelected>=navigation.waypointCount){page=Page::Waypoints;return;}
  if(handlePager(x,y,listOffset,5)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned i=listOffset+(y-50)/listRowHeight();const auto w=navigation.waypoints[waypointSelected];
  if(i==0)beginEditor(EditTarget::RenameWaypoint,Page::WaypointActions,w.label);
  else if(i==1){
    static char message[96];snprintf(message,sizeof(message),"%s is removed from this device.",w.label);
    confirmDanger("Delete waypoint",message,"Delete",[](){if(navigation.removeWaypoint(waypointSelected,false)){page=Page::Waypoints;listOffset=0;}else showNotice(navigation.lastError);});
  }
  else if(i==2){waypointMovePoint=w.point;waypointMoving=true;waypointDragging=false;view.center=w.point;view.metersPerPixel=CONFIG_WAYPOINT_METERS_PER_PIXEL;following=false;sidebarOpen=false;if(sdReady)maps.selectFor(view.center);page=Page::Map;}
  else if(i==3){if(!navigation.editWaypoint(waypointSelected,nullptr,nullptr,!w.favorite))showNotice(navigation.lastError);}
  else if(i==4){if(navigation.removeWaypoint(waypointSelected,true)){page=Page::Waypoints;listOffset=0;showNotice("Waypoint stored in hidden SD archive");}else showNotice(navigation.lastError);}
}
void drawWaypointMove(){
  if(!waypointMoving)return;int16_t x,y;project(waypointMovePoint,view,x,y);tft.fillCircle(x,y,10,C_ALERT);tft.drawCircle(x,y,13,C_CARD);
  cardBox(8,screenHeight()-82,screenWidth()-16,66,C_CARD);tft.setTextColor(C_TEXT,C_CARD);drawFittedText("Drag the red pin to move this waypoint",16,screenHeight()-79,screenWidth()-32,1);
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
