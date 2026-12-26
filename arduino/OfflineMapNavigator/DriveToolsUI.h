// Included once inside the firmware's private namespace. SD work stays on the UI thread.
void beginEditor(EditTarget target,Page returnTo,const char *initial);
bool handlePager(uint16_t x,uint16_t y,uint8_t &offset,uint16_t total);
bool driveAdvisoryAudio=false;
int driveEditingFence=-1;
uint32_t driveReminderAt=0;
struct DriveEncounter {GeoPoint point{};bool used=false,speed=false;float clear=400;};
DriveEncounter driveEncounters[64]{};
uint32_t driveUtc(){
  return gpsNavigation.utcEpoch();
}
void driveDate(uint32_t epoch,char *text,size_t size){
  if(!epoch){snprintf(text,size,"Date unavailable");return;}
  const time_t date=epoch;struct tm result{};
  if(gmtime_r(&date,&result))strftime(text,size,"%Y-%m-%d UTC",&result);else snprintf(text,size,"Date unavailable");
}
float driveCurrentLimit(){return gpsHasFix&&!gpsPositionRejected&&speedAssistant?driveLimits.limit(gpsNavigation.position(),freshGpsCourseDegrees()):NAN;}
void driveSpeedText(float kmph,char *text,size_t size){if(isfinite(kmph))snprintf(text,size,"%.0f %s",imperialUnits?kmph/1.609344f:kmph,imperialUnits?"mph":"km/h");else snprintf(text,size,"Unknown");}
void driveObserve(uint32_t now,const GeoPoint&p,float speed,float course){
  driveJournal.observe(now,p,speed,course);
  const int fence=driveFences.evaluate(p);
  if(fence>=0){snprintf(driveReminder,sizeof(driveReminder),"Reminder: %s",driveFences.fences[fence].label);showNotice(driveReminder);driveReminderPending=true;driveReminderAt=now;}
}
void driveEvaluateCameras(){
  if(!driveJournal.recording)return;const auto p=gpsNavigation.position();
  for(auto &e:driveEncounters)if(e.used&&Drive::distance(p,e.point)>e.clear)e.used=false;
  for(unsigned i=0;i<cameraAlerts.count;++i){
    if(cameraAlerts.meters[i]>driveProfiles.alertMeters()||!cameraAlerts.eligible[i])continue;
    const auto &c=cameraAlerts.visible[i];const GeoPoint point{(int32_t)lround(c.lat*1e6),(int32_t)lround(c.lon*1e6)};
    bool seen=false;DriveEncounter *empty=nullptr;
    for(auto &e:driveEncounters){if(!e.used&&!empty)empty=&e;if(e.used&&e.point.latE6==point.latE6&&e.point.lonE6==point.lonE6&&e.speed==c.speed)seen=true;}
    if(!seen&&empty){*empty={point,true,c.speed,fmaxf(400,driveProfiles.alertMeters()+150)};driveJournal.cameraEvent();}
  }
}
void drivePoll(uint32_t now){
  static uint32_t profileAt=0,drawAt=0,replayAt=0;
  if(now-profileAt>=1000){
    profileAt=now;GpsNavigation::Utc utc;int hour=-1;
    if(gpsNavigation.utc(utc)){int minutes=(utc.hour*60+utc.minute+utcOffsetMinutes+1440)%1440;hour=minutes/60;}
    if(driveProfiles.poll(now,gpsHasFix&&!gpsPositionRejected?freshGpsSpeedKmph():NAN,hour)){
      theme=driveProfiles.active==Drive::Profiles::Kind::Night?1:driveManualTheme;applyTheme();setBacklight();
      if(following&&driveProfiles.active!=Drive::Profiles::Kind::None)view.metersPerPixel=driveProfiles.zoom();
      screenDirty=true;
    }
  }
  if(sdReady&&speedAssistant&&gpsHasFix&&!gpsPositionRejected){
    driveLimits.poll(SD,now,gpsNavigation.position(),freshGpsCourseDegrees(),freshGpsSpeedKmph());
    if(driveSpeedWarning.poll(now,freshGpsSpeedKmph(),driveCurrentLimit()))driveSpeedPending=true;
    if(!driveSpeedWarning.over)driveSpeedPending=false;
  }else{driveLimits.pause();driveSpeedWarning.poll(now,NAN,NAN);driveSpeedPending=false;}
  if(!gpsHasFix||gpsPositionRejected||!sdReady)driveReminderPending=false;
  driveHealth.poll(SD);
  if(driveReplay.active&&now-replayAt>=50){
    replayAt=now;if(driveReplay.poll(now)){replayCameras.evaluate(driveReplay.sample.point.latE6/1e6,driveReplay.sample.point.lonE6/1e6);if(page==Page::DriveTool&&driveTool==3)screenDirty=true;}
  }
  if((driveReplay.active||driveReplay.ended)&&isfinite(driveReplay.sample.speed)&&sdReady){
    const auto p=driveReplay.sample.point;
    if(replayCameras.poll(SD,p.latE6/1e6,p.lonE6/1e6,now))replayCameras.evaluate(p.latE6/1e6,p.lonE6/1e6);
  }
  static const OfflineRouter::Vertex *timelinePath=nullptr;static uint32_t timelineGeneration=UINT32_MAX,timelineAt=0;
  static unsigned camera=0;static bool building=false;
  const bool routeReady=page==Page::Driving&&drivingScreen==4&&navSession.active()&&navSession.road()&&roadFix.valid&&gpsHasFix&&!roadRouter.busy();
  if(!routeReady){building=false;driveTimeline.count=0;driveTimeline.busy=false;timelinePath=nullptr;}
  else{
    const bool changed=timelinePath!=roadRouter.vertices()||timelineGeneration!=cameraAlerts.generation;
    if(changed||(!building&&now-timelineAt>=3000)){
      driveTimeline.begin(roadRouter,roadFix.progress);timelinePath=roadRouter.vertices();timelineGeneration=cameraAlerts.generation;timelineAt=now;camera=0;building=cameraAlerts.count>0;
      if(building){const auto &c=cameraAlerts.visible[0];driveTimeline.camera({(int32_t)lround(c.lat*1e6),(int32_t)lround(c.lon*1e6)},0,c.speed,c.name);}
    }
    if(building&&driveTimeline.step()){
      if(++camera>=cameraAlerts.count){building=false;screenDirty=true;}
      else{const auto &c=cameraAlerts.visible[camera];driveTimeline.camera({(int32_t)lround(c.lat*1e6),(int32_t)lround(c.lon*1e6)},camera,c.speed,c.name);}
    }
  }
  if(page==Page::DriveTool&&now-drawAt>=500){drawAt=now;screenDirty=true;}
}
void driveSpeak(uint32_t now){
  if(!gpsHasFix||gpsPositionRejected||!sdReady||!cameraSound){driveReminderPending=driveSpeedPending=false;if(driveAdvisoryAudio)voice.stop();return;}
  if(driveReminderPending&&now-driveReminderAt>30000)driveReminderPending=false;
  if(voice.busy())return;
  static uint32_t attempted=0;if(now-attempted<3000)return;
  const char *path=driveSpeedPending?"/audio/speed_limit.wav":driveReminderPending?"/audio/geofence.wav":nullptr;
  if(!path)return;attempted=now;
  if(voice.playAlert(SD,touchWire,path,true,cameraSound,voiceVolume)){driveAdvisoryAudio=true;if(driveSpeedPending)driveSpeedPending=false;else driveReminderPending=false;}
  else if(voice.error()[0])Serial.printf("[DRIVE AUDIO] %s\n",voice.error());
}
void drawDriveRadar(CameraAlerts &cameras,const GeoPoint&point,float course,bool live,int cx,int cy,int radius,bool demo=false){
  tft.drawCircle(cx,cy,radius,C_MUTED);tft.drawCircle(cx,cy,radius/2,C_MUTED);
  tft.drawLine(cx-radius,cy,cx+radius,cy,C_MUTED);tft.drawLine(cx,cy-radius,cx,cy+radius,C_MUTED);
  tft.fillCircle(cx,cy,4,C_BLUE);tft.setTextColor(C_MUTED,C_BG);
  tft.drawCentreString(isfinite(course)?"Heading up":"North up",cx,cy-radius-16,1);
  if(!live){tft.setTextColor(C_TEXT,C_BG);tft.drawCentreString("Waiting for GPS",cx,cy+12,2);return;}
  for(unsigned i=0;i<cameras.count;++i){
    const auto &c=cameras.visible[i];const GeoPoint p{(int32_t)lround(c.lat*1e6),(int32_t)lround(c.lon*1e6)};
    const float d=Drive::distance(point,p);if(d>CameraAlerts::MapMeters)continue;
    const float heading=(Drive::bearing(point,p)-(isfinite(course)?course:0))*0.01745329252f;
    const int x=cx+lroundf(sinf(heading)*radius*d/CameraAlerts::MapMeters),y=cy-lroundf(cosf(heading)*radius*d/CameraAlerts::MapMeters);
    tft.fillCircle(x,y,5,c.speed?C_ACCENT:C_ALERT);tft.setTextColor(C_TEXT,C_BG);tft.drawString(c.speed?"S":"F",x+5,y-4,1);
  }
  if(demo){tft.fillCircle(cx+radius/3,cy-radius/3,5,C_ALERT);tft.setTextColor(C_TEXT,C_BG);tft.drawString("Demo camera",cx+radius/3+6,cy-radius/3,1);}
}
void driveWidget(unsigned widget,int x,int y,int w,int h){
  const bool live=gpsHasFix&&!gpsPositionRejected;char value[64]{};
  switch((Drive::Widget)widget){
    case Drive::Widget::Speed:driveSpeedText(live?freshGpsSpeedKmph():NAN,value,sizeof(value));break;
    case Drive::Widget::Camera:if(live&&cameraAlerts.nearest>=0)formatDistance(cameraAlerts.meters[cameraAlerts.nearest],value,sizeof(value));else snprintf(value,sizeof(value),"Unknown");break;
    case Drive::Widget::Trip:formatDistance(drivingTrip.meters,value,sizeof(value));break;
    case Drive::Widget::Peak:driveSpeedText(drivingTrip.peakKmph,value,sizeof(value));break;
    case Drive::Widget::Average:driveSpeedText(drivingTrip.averageKmph(),value,sizeof(value));break;
    case Drive::Widget::Limit:driveSpeedText(driveCurrentLimit(),value,sizeof(value));break;
    case Drive::Widget::Course:if(live&&freshGpsSpeedKmph()>=3&&isfinite(freshGpsCourseDegrees()))snprintf(value,sizeof(value),"%.0f deg",freshGpsCourseDegrees());else snprintf(value,sizeof(value),"Unknown");break;
    default:snprintf(value,sizeof(value),"%s",driveProfiles.name());break;
  }
  drivingMetric(x,y,w,h,Drive::widgetName((Drive::Widget)widget),value);
}
void renderDriveExtension(unsigned screen,const DrivingDashboard::Layout&layout){
  const int w=layout.width,top=layout.top(),body=layout.contentHeight();
  if(screen==3){
    tft.setTextColor(C_MUTED,C_BG);{char d[16];formatDistance(1000,d,sizeof(d));tft.drawString(d,12,top,1);}
    const bool live=gpsHasFix&&!gpsPositionRejected;const float course=live&&freshGpsSpeedKmph()>=3?freshGpsCourseDegrees():NAN;
    const int radius=min((w-40)/2,(body-44)/2),cy=top+24+radius;
    drawDriveRadar(cameraAlerts,gpsNavigation.position(),course,live,w/2,cy,radius);
    char message[96];cameraStatus(message,sizeof(message));tft.setTextColor(C_TEXT,C_BG);drawFittedText(message,12,layout.footer()-22,w-24,1);
  }else if(screen==4){
    tft.setTextColor(C_MUTED,C_BG);drawFittedText("Cameras along your route",12,top,w-24,1);
    if(!navSession.active()||!navSession.road()||!roadFix.valid){tft.setTextColor(C_TEXT,C_BG);drawFittedText("Start offline road navigation",12,top+34,w-24,2);return;}
    const int rows=max(1,(body-24)/34);unsigned shown=0;
    for(unsigned i=0;i<driveTimeline.count&&shown<(unsigned)rows;++i){const auto &e=driveTimeline.entries[i];const float ahead=e.meters-roadFix.progress;if(ahead<0)continue;
      char d[24],text[96];formatDistance(ahead,d,sizeof(d));const float speed=freshGpsSpeedKmph();
      if(isfinite(speed)&&speed>=5)snprintf(text,sizeof(text),"%s  %s  ~%.0fs",e.speed?"S":"F",d,ahead/(speed/3.6f));else snprintf(text,sizeof(text),"%s  %s",e.speed?"S":"F",d);
      const int y=top+24+shown++*34;tft.setTextColor(C_TEXT,C_BG);drawFittedText(text,12,y,w-24,2);tft.setTextColor(C_MUTED,C_BG);drawFittedText(e.name,12,y+18,w-24,1);
    }
    if(!shown){tft.setTextColor(C_TEXT,C_BG);drawFittedText(driveTimeline.busy?"Checking route corridor...":"No camera found on this route",12,top+40,w-24,2);}
  }else{
    if(driveDashboard.layout==2)driveWidget(driveDashboard.widgets[0],8,top,w-16,body);
    else if(driveDashboard.layout==1){const int h=(body-8)/2,cw=(w-24)/2;driveWidget(driveDashboard.widgets[0],8,top,w-16,h);driveWidget(driveDashboard.widgets[1],8,top+h+8,cw,h);driveWidget(driveDashboard.widgets[2],16+cw,top+h+8,cw,h);}
    else{const int cw=(w-24)/2,h=(body-8)/2;for(unsigned i=0;i<4;++i)driveWidget(driveDashboard.widgets[i],8+(i%2)*(cw+8),top+(i/2)*(h+8),cw,h);}
  }
}
const char *driveToolNames[]={"Dashboard editor","Driving profiles","Driving journal","Replay / demo","Camera data health","Geofence reminders","Mapped speed limits","Approach / sound settings","Reload SD tool data"};
unsigned driveToolRows(){
  switch(driveTool){case 0:return 11;case 1:return 5;case 2:return 2+driveJournal.count;case 3:return 1+driveJournal.count;case 4:return 8;case 5:return 3+driveFences.count;case 6:return 5;case 7:return 4;case 9:return 8;case 10:return 4;default:return 0;}
}
void renderDriveTools(){
  pageHeader("Driving tools");
  for(unsigned row=0;row<listPageSize()&&driveToolOffset+row<9;++row)roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,driveToolNames[driveToolOffset+row]);
  listPager(driveToolOffset,9);
}
void driveToolLine(unsigned index,char *text,size_t size){
  static const char *screens[]={"Speed","Cameras","Trip","Radar","Ahead","My dash"};
  switch(driveTool){
    case 0:if(index<4)snprintf(text,size,"Widget %u: %s",index+1,Drive::widgetName((Drive::Widget)driveDashboard.widgets[index]));
      else if(index==4)snprintf(text,size,"Layout: %s",driveDashboard.layout==0?"Four tiles":driveDashboard.layout==1?"Hero + two":"Single hero");
      else snprintf(text,size,"Favorite %s: %s",screens[index-5],driveDashboard.favorites&(1u<<(index-5))?"On":"Off");break;
    case 1:{static const char *modes[]={"Manual","Auto","City","Highway","Night"};
      if(index==0)snprintf(text,size,"Mode: %s",modes[(unsigned)driveProfiles.mode]);
      else if(index==1)snprintf(text,size,"Active: %s",driveProfiles.name());
      else if(index==2){char d[16];formatDistance(driveProfiles.alertMeters(),d,sizeof(d));snprintf(text,size,"Camera radius: %s",d);}
      else if(index==3)snprintf(text,size,"Night schedule: 18:00 - 06:00 local");
      else snprintf(text,size,"Highway: %s for 8 seconds",imperialUnits?"47+ mph":"75+ km/h");break;}
    case 2:if(index==0)snprintf(text,size,"%s",driveJournal.recording?"Finish and save current drive":"Start recording a drive");
      else if(index==1)snprintf(text,size,"%s / %u recent drives",driveJournal.failed?"SD write/read error":driveJournal.recording?"Recording 1 Hz":"Journal ready",driveJournal.count);
      else{const auto &r=driveJournal.records[index-2];char d[24];formatDistance(r.meters,d,sizeof(d));snprintf(text,size,"%s / %s",r.label,d);}break;
    case 3:if(index==0)snprintf(text,size,"Start silent demo at map center");else snprintf(text,size,"Replay %s",driveJournal.records[index-1].label);break;
    case 4:if(index==0)snprintf(text,size,"%s",driveHealth.state==Drive::DataHealth::State::Checking?"Cancel verification":"Verify camera pack CRCs");
      else if(index==1){static const char *states[]={"Not checked","Index missing","Checking","CRC verified","Verification failed"};snprintf(text,size,"%s (%lu/%lu tiles)",states[(unsigned)driveHealth.state],(unsigned long)driveHealth.checked,(unsigned long)driveHealth.files);}
      else if(index==2)snprintf(text,size,"Records: %lu",(unsigned long)driveHealth.records);
      else if(index==3)driveDate(driveHealth.sourceUnix,text,size);
      else if(index==4){uint32_t utc=driveUtc();if(utc&&driveHealth.sourceUnix&&utc>=driveHealth.sourceUnix)snprintf(text,size,"Source age: %lu days",(unsigned long)((utc-driveHealth.sourceUnix)/86400));else snprintf(text,size,"Source age unavailable");}
      else if(index==5){if(driveHealth.files)snprintf(text,size,"SW %.3f, %.3f",driveHealth.southwest.latE6/1e6,driveHealth.southwest.lonE6/1e6);else snprintf(text,size,"Coverage bounds not loaded");}
      else if(index==6){if(driveHealth.files)snprintf(text,size,"NE %.3f, %.3f",driveHealth.northeast.latE6/1e6,driveHealth.northeast.lonE6/1e6);else snprintf(text,size,"Start verification to load coverage");}
      else snprintf(text,size,"%s",driveHealth.error[0]?driveHealth.error:"CRC checks file integrity, not coverage");break;
    case 5:if(index==0)snprintf(text,size,"Reminders: %s",driveFences.enabled?"On":"Off");
      else if(index==1){char d[16];formatDistance(driveFences.newRadius,d,sizeof(d));snprintf(text,size,"New reminder radius: %s",d);}
      else if(index==2)snprintf(text,size,"Add named reminder at fresh GPS fix");
      else{char d[16];formatDistance(driveFences.fences[index-3].radius,d,sizeof(d));snprintf(text,size,"%s / %s",driveFences.fences[index-3].label,d);}break;
    case 6:if(index==0)snprintf(text,size,"Speed assistant: %s",speedAssistant?"On":"Off");
      else if(index==1){char v[32];driveSpeedText(driveCurrentLimit(),v,sizeof(v));snprintf(text,size,"Mapped limit: %s",v);}
      else if(index==2)snprintf(text,size,"%s",driveLimits.missing?"No /drive/speed-limits.bin":driveLimits.failed?"Limit pack read error":driveLimits.ambiguous?"Ambiguous roads: limit unknown":driveLimits.road[0]?driveLimits.road:"No matched road");
      else if(index==3)snprintf(text,size,"Warn: %s over for 3 seconds",imperialUnits?"3 mph":"5 km/h");
      else snprintf(text,size,"Stored data may be old; follow signs");break;
    case 7:if(index==0)snprintf(text,size,"Approach filter: %s",directionAware?"On":"Off");
      else if(index==1)snprintf(text,size,"Driving sounds: %s",cameraSound?"On":"Off");
      else if(index==2){char d[16];formatDistance(1000,d,sizeof(d));snprintf(text,size,"Camera and radar range: %s",d);}
      else snprintf(text,size,"Unknown heading uses proximity alerts");break;
    case 9:{const auto &r=driveJournal.records[driveSelected];
      if(index==0)snprintf(text,size,"Replay this drive");else if(index==1)driveDate(r.startUnix,text,size);
      else if(index==2){char d[24];formatDistance(r.meters,d,sizeof(d));snprintf(text,size,"Distance: %s",d);}
      else if(index==3)snprintf(text,size,"Duration: %lu min",(unsigned long)(r.durationMs/60000));
      else if(index==4)snprintf(text,size,"Moving: %lu min",(unsigned long)(r.movingMs/60000));
      else if(index==5)snprintf(text,size,"Peak: %.0f %s",imperialUnits?r.peak/1.609344f:r.peak,imperialUnits?"mph":"km/h");
      else if(index==6)snprintf(text,size,"Stops: %lu / Camera entries: %lu",(unsigned long)r.stops,(unsigned long)r.cameras);
      else snprintf(text,size,"Recorded GPS samples: %lu",(unsigned long)r.samples);break;}
    case 10:{const auto &f=driveFences.fences[driveSelected];
      if(index==0)snprintf(text,size,"Rename: %s",f.label);else if(index==1){char d[16];formatDistance(f.radius,d,sizeof(d));snprintf(text,size,"Radius: %s",d);}
      else if(index==2)snprintf(text,size,"%.5f, %.5f",f.point.latE6/1e6,f.point.lonE6/1e6);
      else snprintf(text,size,"%s","Delete this reminder");break;}
    default:text[0]=0;
  }
}
void renderDriveTool(){
  pageHeader(driveTool<8?driveToolNames[driveTool]:driveTool==9?"Drive summary":"Reminder");
  if(driveTool==3&&(driveReplay.active||driveReplay.ended||driveReplay.failed)){
    char text[96];const auto &s=driveReplay.sample;char speed[32];driveSpeedText(s.speed,speed,sizeof(speed));
    tft.setTextColor(C_ALERT,C_BG);drawFittedText("SIMULATION / live GPS and audio unaffected",12,50,screenWidth()-24,1);
    snprintf(text,sizeof(text),"%s / %ux / %lu s",speed,driveReplay.rate,(unsigned long)(s.ms/1000));tft.setTextColor(C_TEXT,C_BG);drawFittedText(text,12,68,screenWidth()-24,2);
    const int radius=min((screenWidth()-70)/2,(screenHeight()-172)/2),cy=96+radius;
    drawDriveRadar(replayCameras,s.point,s.course,isfinite(s.speed),screenWidth()/2,cy,radius,driveReplay.demo);
    if(driveReplay.failed||driveReplay.ended){tft.setTextColor(C_ALERT,C_BG);drawFittedText(driveReplay.failed?"Replay file invalid / read failed":"Replay finished",12,screenHeight()-91,screenWidth()-24,2);}
    const int w=(screenWidth()-20)/3;roundedButton(8,screenHeight()-68,w-4,48,driveReplay.paused?"Resume":"Pause");roundedButton(10+w,screenHeight()-68,w-4,48,"Rate");roundedButton(12+2*w,screenHeight()-68,w-4,48,"Stop");return;
  }
  const unsigned total=driveToolRows();
  for(unsigned row=0;row<listPageSize()&&driveToolOffset+row<total;++row){char text[120];driveToolLine(driveToolOffset+row,text,sizeof(text));roundedButton(10,50+row*listRowHeight(),screenWidth()-20,listRowHeight()-4,text);}
  listPager(driveToolOffset,total);
}
void handleDriveToolsTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){page=driveToolsReturn;return;}
  if(handlePager(x,y,driveToolOffset,9)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned index=driveToolOffset+(y-50)/listRowHeight();if(index>=9)return;
  if(index==8){if(sdReady){driveFences.load(SD);driveJournal.load(SD);driveLimits.pause();driveHealth.cancel();showNotice("SD tool data reloaded");}return;}
  driveToolDirectReturn=false;driveTool=index;driveToolOffset=driveSelected=0;page=Page::DriveTool;
}
void handleDriveToolTouch(uint16_t x,uint16_t y){
  if(y<48&&x<100){
    if(driveTool==3){driveReplay.stop();replayCameras.pause();}
    if(driveToolDirectReturn){driveToolDirectReturn=false;page=driveToolsReturn;return;}
    if(driveTool==9){driveTool=2;driveToolOffset=0;}else if(driveTool==10){driveTool=5;driveToolOffset=0;}else{page=Page::DriveTools;driveToolOffset=0;}return;
  }
  if(driveTool==3&&(driveReplay.active||driveReplay.ended||driveReplay.failed)){
    if(y>=screenHeight()-68&&y<screenHeight()-20){const int col=x*3/screenWidth();if(col==0)driveReplay.pause(millis());else if(col==1)driveReplay.faster(millis());else{driveReplay.stop();driveReplay.failed=false;replayCameras.pause();}}return;
  }
  const unsigned total=driveToolRows();if(handlePager(x,y,driveToolOffset,total)||y<50||y>=50+listPageSize()*listRowHeight())return;
  const unsigned index=driveToolOffset+(y-50)/listRowHeight();if(index>=total)return;
  switch(driveTool){
    case 0:if(index<4)driveDashboard.widgets[index]=(driveDashboard.widgets[index]+1)%8;else if(index==4)driveDashboard.layout=(driveDashboard.layout+1)%3;else driveDashboard.favorite(index-5);saveSettings();break;
    case 1:if(index==0){if(driveProfiles.mode==Drive::Profiles::Mode::Manual)driveManualTheme=theme;driveProfiles.mode=(Drive::Profiles::Mode)(((unsigned)driveProfiles.mode+1)%5);if(driveProfiles.mode==Drive::Profiles::Mode::Manual){driveProfiles.active=Drive::Profiles::Kind::None;theme=driveManualTheme;applyTheme();setBacklight();}saveSettings();}break;
    case 2:if(index==0){if(!sdReady){showNotice("SD required for journal");break;}if(driveJournal.recording){if(!driveJournal.finish(SD,millis()))showNotice("Drive could not be saved");}else{for(auto &e:driveEncounters)e.used=false;if(!driveJournal.begin(SD,millis(),driveUtc()))showNotice("Cannot start drive journal");}}
      else if(index>=2){driveSelected=index-2;driveTool=9;driveToolOffset=0;}break;
    case 3:if(index==0){driveReplay.startDemo(view.center,millis());replayCameras.pause();}
      else{if(!driveReplay.begin(SD,driveJournal.records[index-1].id,millis()))showNotice("Cannot open recorded drive");replayCameras.pause();}break;
    case 4:if(index==0){if(driveHealth.state==Drive::DataHealth::State::Checking)driveHealth.cancel();else if(!driveHealth.begin(SD))showNotice("Create /drive/camera-health.bin first");}break;
    case 5:if(index==0){driveFences.enabled=!driveFences.enabled;saveSettings();}
      else if(index==1){driveFences.newRadius=driveFences.newRadius==100?250:driveFences.newRadius==250?500:driveFences.newRadius==500?1000:100;saveSettings();}
      else if(index==2){if(!sdReady||!gpsHasFix||gpsPositionRejected){showNotice("Fresh GPS and SD required");break;}driveFencePoint=gpsNavigation.position();driveEditingFence=-1;beginEditor(EditTarget::DriveFence,Page::DriveTool,"Reminder");}
      else{driveSelected=index-3;driveTool=10;driveToolOffset=0;}break;
    case 6:if(index==0){speedAssistant=!speedAssistant;saveSettings();}break;
    case 7:if(index==0){directionAware=!directionAware;saveSettings();}else if(index==1){cameraSound=!cameraSound;if(!cameraSound&&(cameraAudio||driveAdvisoryAudio))voice.stop();saveSettings();}break;
    case 9:if(index==0){driveTool=3;driveToolOffset=0;replayCameras.pause();driveReplay.begin(SD,driveJournal.records[driveSelected].id,millis());}break;
    case 10:if(index==0){driveEditingFence=driveSelected;beginEditor(EditTarget::DriveFence,Page::DriveTool,driveFences.fences[driveSelected].label);}
      else if(index==1){auto &f=driveFences.fences[driveSelected];const float before=f.radius;f.radius=f.radius==100?250:f.radius==250?500:f.radius==500?1000:100;if(!driveFences.save(SD)){f.radius=before;showNotice("Reminder save failed");}}
      else if(index==3)confirmDanger("Delete reminder","This place reminder is removed.","Delete",[](){if(driveFences.remove(SD,driveSelected)){driveTool=5;driveToolOffset=0;}else showNotice("Reminder delete failed");});
    break;
  }
}
