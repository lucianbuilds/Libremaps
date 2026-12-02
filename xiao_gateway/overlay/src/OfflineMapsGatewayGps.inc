// Included inside GPS::publishUpdate, after observers receive the same fix.
OfflineMapsGpsWire::Sample gatewaySample;
const uint32_t gatewayLocationAge=reader.location.age();
gatewaySample.capturedAt=millis()-(reader.location.isValid()?gatewayLocationAge:0);
gatewaySample.epoch=p.timestamp;
gatewaySample.latitudeE7=p.latitude_i;gatewaySample.longitudeE7=p.longitude_i;
gatewaySample.quality=uint8_t(p.fix_quality);gatewaySample.fixType=uint8_t(p.fix_type);
const bool gatewayFresh=hasValidLocation&&hasLock()&&isConnected()&&
    !config.position.fixed_position&&reader.location.isValid()&&gatewayLocationAge<2000&&
    reader.date.isValid()&&reader.date.age()<2000&&reader.time.isValid()&&reader.time.age()<2000&&
    config.position.gps_mode==meshtastic_Config_PositionConfig_GpsMode_ENABLED;
if(gatewayFresh)gatewaySample.flags|=OfflineMapsGpsWire::Fix;
if(p.timestamp>=946684800u&&reader.date.isValid()&&reader.date.age()<2000&&
   reader.time.isValid()&&reader.time.age()<2000)gatewaySample.flags|=OfflineMapsGpsWire::Utc;
if(reader.speed.isValid()&&reader.speed.age()<2000&&reader.speed.kmph()>=0&&reader.speed.kmph()<1000){
    gatewaySample.speedMilliKmph=uint32_t(reader.speed.kmph()*1000.0);gatewaySample.flags|=OfflineMapsGpsWire::Speed;
}
if(reader.course.isValid()&&reader.course.age()<2000&&reader.course.value()<36000){
    gatewaySample.courseE5=reader.course.value()*1000u;gatewaySample.flags|=OfflineMapsGpsWire::Course;
}
if(reader.altitude.isValid()&&reader.altitude.age()<2000&&reader.altitude.meters()>=-12000&&reader.altitude.meters()<=12000){
    gatewaySample.altitudeCm=int32_t(reader.altitude.meters()*100.0);gatewaySample.flags|=OfflineMapsGpsWire::Altitude;
}
if(reader.hdop.isValid()&&reader.hdop.age()<2000&&reader.hdop.value()>0&&reader.hdop.value()<=65535){
    gatewaySample.hdopE2=uint16_t(reader.hdop.value());gatewaySample.flags|=OfflineMapsGpsWire::Hdop;
}
if(p.PDOP>0&&p.PDOP<=65535){gatewaySample.pdopE2=uint16_t(p.PDOP);gatewaySample.flags|=OfflineMapsGpsWire::Pdop;}
if(reader.satellites.isValid()&&reader.satellites.age()<2000&&reader.satellites.value()<=255){
    gatewaySample.satellites=uint16_t(reader.satellites.value());gatewaySample.flags|=OfflineMapsGpsWire::Satellites;
}
OfflineMapsGateway::publish(gatewaySample);
