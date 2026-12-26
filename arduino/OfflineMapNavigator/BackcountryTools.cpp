#include "BackcountryTools.h"
#include "BackgroundService.h"

#include <Wire.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace Backcountry {
namespace {
constexpr double PI_VALUE = 3.14159265358979323846;
constexpr double DEG_TO_RADIANS = PI_VALUE / 180.0;
constexpr double EARTH_RADIUS = 6371008.8;
enum class CompassDevice : uint8_t { None, Hmc, Qmc };
CompassDevice compassDevice = CompassDevice::None;
// Use controller 1 so an optional sensor does not reassign another device's Wire.
TwoWire compassWire(1);
float compassDeclination = 0, compassOffsetX = 0, compassOffsetY = 0;
float compassScaleX = 1, compassScaleY = 1;
bool compassCalibrated = false;
float lastCompassHeading = 0;
uint32_t lastCompassSample = 0;
bool hasCompassSample = false;
bool lastRawNotReady = false;
bool compassCalibrationActive = false;
uint32_t calibrationSamples = 0;
int16_t calibrationMinX = INT16_MAX,calibrationMaxX = INT16_MIN;
int16_t calibrationMinY = INT16_MAX,calibrationMaxY = INT16_MIN;
constexpr uint8_t CALIBRATION_RETAINED = 128;
int16_t calibrationX[CALIBRATION_RETAINED]{},calibrationY[CALIBRATION_RETAINED]{};
const char *calibrationMessage = "Calibration not started";

double longitudeDelta(double degrees) {
  degrees = fmod(degrees + 180.0, 360.0);
  if (degrees < 0) degrees += 360.0;
  return degrees - 180.0;
}

bool readRegisters(uint8_t address, uint8_t reg, uint8_t *data, size_t count) {
  compassWire.beginTransmission(address);
  compassWire.write(reg);
  if (compassWire.endTransmission(false) != 0) return false;
  if (compassWire.requestFrom(address, static_cast<uint8_t>(count)) != count)
    return false;
  for (size_t i = 0; i < count; ++i) data[i] = uint8_t(compassWire.read());
  return true;
}

bool writeRegister(uint8_t address, uint8_t reg, uint8_t value) {
  compassWire.beginTransmission(address);
  compassWire.write(reg);
  compassWire.write(value);
  return compassWire.endTransmission() == 0;
}

bool validLocation(double lat, double lon) {
  return isfinite(lat) && isfinite(lon) && lat >= -90 && lat <= 90 &&
         lon >= -180 && lon <= 180;
}

void unavailable(char *buffer, size_t length) {
  if (buffer && length) snprintf(buffer, length, "Unavailable");
}

bool readHgt(fs::File &file, uint32_t side, uint32_t x, uint32_t y,
             int16_t &value) {
  uint8_t bytes[2];
  if (!file.seek((y * side + x) * 2UL) || file.read(bytes, 2) != 2)
    return false;
  value = static_cast<int16_t>((uint16_t(bytes[0]) << 8) | bytes[1]);
  return value != INT16_MIN;
}

// NOAA/Meeus solar position, including the Julian-century correction. Computing
// declination separately at each event improves dates near solstices and the
// boundary of polar day/night over a single fractional-year approximation.
void solarPosition(double julianDay, double &declination, double &equation) {
  const double t = (julianDay - 2451545.0) / 36525.0;
  double meanLongitude = fmod(280.46646 + t*(36000.76983 + t*0.0003032),360.0);
  if (meanLongitude < 0) meanLongitude += 360.0;
  const double anomaly = (357.52911 + t*(35999.05029 - 0.0001537*t))*DEG_TO_RADIANS;
  const double eccentricity = 0.016708634 - t*(0.000042037 + 0.0000001267*t);
  const double center = sin(anomaly)*(1.914602 - t*(0.004817 + 0.000014*t)) +
      sin(2*anomaly)*(0.019993 - 0.000101*t) + 0.000289*sin(3*anomaly);
  const double omega = (125.04 - 1934.136*t)*DEG_TO_RADIANS;
  const double apparentLongitude = (meanLongitude + center - 0.00569 -
                                    0.00478*sin(omega))*DEG_TO_RADIANS;
  const double obliquity = (23 + (26 + (21.448 -
      t*(46.815 + t*(0.00059 - 0.001813*t)))/60)/60 +
      0.00256*cos(omega))*DEG_TO_RADIANS;
  declination = asin(sin(obliquity)*sin(apparentLongitude));
  const double y = pow(tan(obliquity/2),2);
  const double l = meanLongitude*DEG_TO_RADIANS;
  equation = 4/DEG_TO_RADIANS*(y*sin(2*l) - 2*eccentricity*sin(anomaly) +
      4*eccentricity*y*sin(anomaly)*cos(2*l) - 0.5*y*y*sin(4*l) -
      1.25*eccentricity*eccentricity*sin(2*anomaly));
}

bool solarEvent(double julianDay, double latitude, double longitude,
                bool sunrise, double &utcMinutes) {
  const double phi = latitude*DEG_TO_RADIANS;
  utcMinutes = 720 - longitude*4;
  for (uint8_t i = 0; i < 3; ++i) {
    double declination,equation;
    solarPosition(julianDay + utcMinutes/1440,declination,equation);
    const double cosineHour = cos(90.833*DEG_TO_RADIANS)/(cos(phi)*cos(declination))
                              - tan(phi)*tan(declination);
    if (!isfinite(cosineHour) || cosineHour < -1 || cosineHour > 1) return false;
    const double hourAngleMinutes = acos(cosineHour)/DEG_TO_RADIANS*4;
    utcMinutes = 720 - longitude*4 - equation + (sunrise ? -1 : 1)*hourAngleMinutes;
  }
  return true;
}

bool calibrationReady() {
  if (calibrationSamples < 32) return false;
  const float rangeX = float(int32_t(calibrationMaxX)-calibrationMinX);
  const float rangeY = float(int32_t(calibrationMaxY)-calibrationMinY);
  const float minimum = compassDevice == CompassDevice::Hmc ? 150.0f : 300.0f;
  if (rangeX < minimum || rangeY < minimum || rangeX/rangeY > 4 ||
      rangeY/rangeX > 4) return false;
  const float centerX = (int32_t(calibrationMaxX)+calibrationMinX)*0.5f;
  const float centerY = (int32_t(calibrationMaxY)+calibrationMinY)*0.5f;
  uint8_t sectors = 0;
  const uint32_t count = calibrationSamples < CALIBRATION_RETAINED ?
                         calibrationSamples : CALIBRATION_RETAINED;
  for (uint32_t i = 0; i < count; ++i) {
    const float x = (calibrationX[i]-centerX)/rangeX;
    const float y = (calibrationY[i]-centerY)/rangeY;
    if (hypotf(x,y) < 0.15f) continue;
    const float heading = normalizeHeading(float(atan2(y,x)/DEG_TO_RADIANS));
    sectors |= uint8_t(1U << (uint8_t(heading/45) % 8));
  }
  return sectors == 0xFF;
}

}  // namespace

float normalizeHeading(float degrees) {
  if (!isfinite(degrees)) return NAN;
  degrees = fmodf(degrees, 360.0f);
  return degrees < 0 ? degrees + 360.0f : degrees;
}

float relativeBearing(float targetBearing, float heading) {
  float difference = normalizeHeading(targetBearing - heading);
  return difference > 180.0f ? difference - 360.0f : difference;
}

float distanceMeters(const GeoPoint &a, const GeoPoint &b) {
  const double aLat = a.latE6 * 1e-6 * DEG_TO_RADIANS;
  const double bLat = b.latE6 * 1e-6 * DEG_TO_RADIANS;
  const double latDiff = bLat - aLat;
  const double lonDiff = longitudeDelta((b.lonE6 - double(a.lonE6)) * 1e-6) *
                         DEG_TO_RADIANS;
  double value = pow(sin(latDiff * 0.5), 2) +
                 cos(aLat) * cos(bLat) * pow(sin(lonDiff * 0.5), 2);
  if (value < 0) value = 0;
  if (value > 1) value = 1;
  return float(EARTH_RADIUS * 2.0 * atan2(sqrt(value), sqrt(1.0 - value)));
}

float bearingDegrees(const GeoPoint &from, const GeoPoint &to) {
  const double a = from.latE6 * 1e-6 * DEG_TO_RADIANS;
  const double b = to.latE6 * 1e-6 * DEG_TO_RADIANS;
  const double delta = longitudeDelta((to.lonE6 - double(from.lonE6)) * 1e-6) *
                       DEG_TO_RADIANS;
  return normalizeHeading(float(atan2(sin(delta) * cos(b),
      cos(a) * sin(b) - sin(a) * cos(b) * cos(delta)) / DEG_TO_RADIANS));
}

float projectToSegment(const GeoPoint &point, const GeoPoint &start,
                       const GeoPoint &end, float &fraction, GeoPoint &nearest,
                       float &crossTrackMeters) {
  const double meanLatitude = (start.latE6 + double(end.latE6)) * 0.5e-6;
  const double lonScale = DEG_TO_RADIANS * EARTH_RADIUS *
                         cos(meanLatitude * DEG_TO_RADIANS);
  const double latScale = DEG_TO_RADIANS * EARTH_RADIUS;
  const double endLon = longitudeDelta((end.lonE6 - double(start.lonE6)) * 1e-6);
  const double dx = endLon * lonScale;
  const double dy = (end.latE6 - double(start.latE6)) * 1e-6 * latScale;
  const double px = longitudeDelta((point.lonE6 - double(start.lonE6)) * 1e-6) *
                    lonScale;
  const double py = (point.latE6 - double(start.latE6)) * 1e-6 * latScale;
  const double lengthSquared = dx * dx + dy * dy;
  double progress = lengthSquared > 1e-8 ? (px * dx + py * dy) / lengthSquared : 0;
  if (progress < 0) progress = 0;
  if (progress > 1) progress = 1;
  fraction = float(progress);
  nearest.latE6 = int32_t(llround(start.latE6 + progress *
                                (end.latE6 - double(start.latE6))));
  nearest.lonE6 = int32_t(llround(longitudeDelta(start.lonE6 * 1e-6 +
                                               progress * endLon) * 1e6));
  crossTrackMeters = distanceMeters(point, nearest);
  return distanceMeters(start, end);
}

bool formatCoordinates(const GeoPoint &point, char *utm, size_t utmLength,
                       char *mgrs, size_t mgrsLength) {
  unavailable(utm, utmLength);
  unavailable(mgrs, mgrsLength);
  const double latitude = point.latE6 * 1e-6;
  const double longitude = point.lonE6 * 1e-6;
  if (!validLocation(latitude, longitude) || latitude < -80 || latitude > 84)
    return false;
  int zone = longitude == 180 ? 60 : int(floor((longitude + 180) / 6)) + 1;
  if (latitude >= 56 && latitude < 64 && longitude >= 3 && longitude < 12)
    zone = 32;
  if (latitude >= 72 && latitude <= 84 && longitude >= 0 && longitude < 42) {
    if (longitude < 9) zone = 31;
    else if (longitude < 21) zone = 33;
    else if (longitude < 33) zone = 35;
    else zone = 37;
  }
  constexpr double a = 6378137.0, eccSquared = 0.0066943799901413165, k0 = 0.9996;
  const double phi = latitude * DEG_TO_RADIANS;
  const double central = ((zone - 1) * 6 - 180 + 3) * DEG_TO_RADIANS;
  const double lambda = longitude * DEG_TO_RADIANS;
  const double eccPrimeSquared = eccSquared / (1 - eccSquared);
  const double n = a / sqrt(1 - eccSquared * sin(phi) * sin(phi));
  const double t = tan(phi) * tan(phi);
  const double c = eccPrimeSquared * cos(phi) * cos(phi);
  const double aa = cos(phi) * (lambda - central);
  const double e4 = eccSquared * eccSquared, e6 = e4 * eccSquared;
  const double m = a * ((1 - eccSquared/4 - 3*e4/64 - 5*e6/256)*phi
      - (3*eccSquared/8 + 3*e4/32 + 45*e6/1024)*sin(2*phi)
      + (15*e4/256 + 45*e6/1024)*sin(4*phi) - 35*e6/3072*sin(6*phi));
  const double a2 = aa*aa, a3 = a2*aa, a4 = a2*a2, a5 = a4*aa, a6 = a3*a3;
  const double east = k0*n*(aa + (1-t+c)*a3/6 +
      (5-18*t+t*t+72*c-58*eccPrimeSquared)*a5/120) + 500000;
  double north = k0*(m + n*tan(phi)*(a2/2 + (5-t+9*c+4*c*c)*a4/24 +
      (61-58*t+t*t+600*c-330*eccPrimeSquared)*a6/720));
  if (latitude < 0) north += 10000000;
  if (utm && utmLength) snprintf(utm, utmLength, "%02d%c %.0fE %.0fN", zone,
                               latitude >= 0 ? 'N' : 'S', east, north);
  const char *columns[] = {"ABCDEFGH", "JKLMNPQR", "STUVWXYZ"};
  const char *rows = "ABCDEFGHJKLMNPQRSTUV";
  const char *bands = "CDEFGHJKLMNPQRSTUVWX";
  int band = int(floor((latitude + 80) / 8));
  if (band > 19) band = 19;
  const int column = int(floor(east / 100000)) - 1;
  if (column < 0 || column > 7) {
    unavailable(utm,utmLength);
    unavailable(mgrs,mgrsLength);
    return false;
  }
  const int row = (int(floor(north / 100000)) + (zone % 2 ? 0 : 5)) % 20;
  const int e = int(floor(east)) % 100000;
  const int nn = int(floor(north)) % 100000;
  if (mgrs && mgrsLength) snprintf(mgrs, mgrsLength, "%02d%c %c%c %05d %05d",
      zone, bands[band], columns[(zone-1)%3][column], rows[row], e, nn);
  return true;
}

bool solarTimes(int year, int month, int day, double latitude, double longitude,
                float &sunriseUtcMinutes, float &sunsetUtcMinutes) {
  sunriseUtcMinutes = sunsetUtcMinutes = NAN;
  if (!validLocation(latitude, longitude) || year < 1900 || year > 2100 ||
      month < 1 || month > 12 || day < 1) return false;
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  const int monthDays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if (day > monthDays[month-1] + (month == 2 && leap ? 1 : 0)) return false;
  int y = year, m = month;
  if (m <= 2) { --y; m += 12; }
  const int century = y/100;
  const int correction = 2 - century + century/4;
  const double julianDay = floor(365.25*(y+4716)) + floor(30.6001*(m+1)) +
                           day + correction - 1524.5;
  double rise,set;
  if (!solarEvent(julianDay,latitude,longitude,true,rise) ||
      !solarEvent(julianDay,latitude,longitude,false,set)) return false;
  rise = fmod(rise,1440);
  set = fmod(set,1440);
  if (rise < 0) rise += 1440;
  if (set < 0) set += 1440;
  sunriseUtcMinutes = float(rise);
  sunsetUtcMinutes = float(set);
  return true;
}

bool beginCompass(int sda, int scl, float declination, float offsetX,
                  float offsetY, float scaleX, float scaleY, bool calibrated) {
  compassDevice = CompassDevice::None;
  hasCompassSample = false;
  compassCalibrationActive = false;
  compassCalibrated = calibrated && isfinite(declination) && isfinite(offsetX) &&
      isfinite(offsetY) && isfinite(scaleX) && isfinite(scaleY) &&
      fabsf(scaleX) > 1e-6f && fabsf(scaleY) > 1e-6f;
  compassDeclination = declination;
  compassOffsetX = offsetX;
  compassOffsetY = offsetY;
  compassScaleX = scaleX;
  compassScaleY = scaleY;
  if (sda < 0 || scl < 0 || sda == scl || !compassWire.begin(sda,scl,100000))
    return false;
  compassWire.setTimeOut(30);
  uint8_t identity[3];
  if (readRegisters(0x1E,0x0A,identity,3) && identity[0] == 'H' &&
      identity[1] == '4' && identity[2] == '3' &&
      writeRegister(0x1E,0x00,0x70) && writeRegister(0x1E,0x01,0x20) &&
      writeRegister(0x1E,0x02,0x00)) compassDevice = CompassDevice::Hmc;
  else if (readRegisters(0x0D,0x0D,identity,1) && identity[0] == 0xFF &&
           writeRegister(0x0D,0x0B,0x01) &&
           writeRegister(0x0D,0x09,0x15)) compassDevice = CompassDevice::Qmc;
  // QMC 0x15: continuous mode, 50Hz, 8 gauss, 512-sample oversampling.
  return compassDevice != CompassDevice::None;
}

const char *compassName() {
  if (compassDevice == CompassDevice::Hmc) return "HMC5883L";
  if (compassDevice == CompassDevice::Qmc) return "QMC5883L";
  return "Not connected";
}

bool compassRaw(int16_t &rawX, int16_t &rawY, int16_t &rawZ) {
  lastRawNotReady = false;
  if (compassDevice == CompassDevice::None) return false;
  const uint8_t address = compassDevice == CompassDevice::Hmc ? 0x1E : 0x0D;
  const uint8_t statusReg = compassDevice == CompassDevice::Hmc ? 0x09 : 0x06;
  uint8_t status, bytes[6];
  if (!readRegisters(address,statusReg,&status,1)) return false;
  if (compassDevice == CompassDevice::Qmc && (status & 2)) return false;
  if (!(status & 1)) { lastRawNotReady = true; return false; }
  if (!readRegisters(address,compassDevice == CompassDevice::Hmc ? 0x03 : 0x00,
                     bytes,6)) return false;
  if (compassDevice == CompassDevice::Hmc) {
    // HMC register order is X,Z,Y, big-endian. -4096 signals overflow.
    rawX = int16_t(uint16_t(bytes[0])<<8 | bytes[1]);
    rawY = int16_t(uint16_t(bytes[4])<<8 | bytes[5]);
    rawZ = int16_t(uint16_t(bytes[2])<<8 | bytes[3]);
    if (rawX == -4096 || rawY == -4096 || rawZ == -4096) return false;
  } else {
    rawX = int16_t(uint16_t(bytes[1])<<8 | bytes[0]);
    rawY = int16_t(uint16_t(bytes[3])<<8 | bytes[2]);
    rawZ = int16_t(uint16_t(bytes[5])<<8 | bytes[4]);
    if (rawX == INT16_MIN || rawX == INT16_MAX || rawY == INT16_MIN ||
        rawY == INT16_MAX || rawZ == INT16_MIN || rawZ == INT16_MAX) return false;
  }
  return true;
}

bool compassHeading(float &degrees) {
  if (!compassCalibrated || compassCalibrationActive ||
      compassDevice == CompassDevice::None) return false;
  int16_t rawX,rawY,rawZ;
  if (!compassRaw(rawX,rawY,rawZ)) {
    if (!lastRawNotReady || !hasCompassSample ||
        millis()-lastCompassSample > 1000UL) return false;
    // Cached values are allowed only when the sensor still responds and simply
    // has no new conversion. Unplugging or overflow must invalidate heading.
    degrees = lastCompassHeading;
    return true;
  }
  const float x = (rawX-compassOffsetX)*compassScaleX;
  const float y = (rawY-compassOffsetY)*compassScaleY;
  if (!isfinite(x) || !isfinite(y) || hypotf(x,y) < 1e-3f) return false;
  lastCompassHeading = normalizeHeading(float(atan2(y,x)/DEG_TO_RADIANS) +
                                         compassDeclination);
  hasCompassSample = true;
  lastCompassSample = millis();
  degrees = lastCompassHeading;
  return true;
}

bool beginCompassCalibration() {
  if (compassDevice == CompassDevice::None) {
    calibrationMessage = "No magnetometer connected";
    return false;
  }
  compassCalibrationActive = true;
  calibrationSamples = 0;
  calibrationMinX = calibrationMinY = INT16_MAX;
  calibrationMaxX = calibrationMaxY = INT16_MIN;
  calibrationMessage = "Hold level; rotate a full circle";
  hasCompassSample = false;
  return true;
}

bool sampleCompassCalibration() {
  if (!compassCalibrationActive) return false;
  int16_t x,y,z;
  if (!compassRaw(x,y,z)) return false;
  if (x < calibrationMinX) calibrationMinX = x;
  if (x > calibrationMaxX) calibrationMaxX = x;
  if (y < calibrationMinY) calibrationMinY = y;
  if (y > calibrationMaxY) calibrationMaxY = y;
  const uint32_t index = calibrationSamples % CALIBRATION_RETAINED;
  calibrationX[index] = x;
  calibrationY[index] = y;
  ++calibrationSamples;
  calibrationMessage = calibrationReady() ? "Ready to save calibration" :
                                           "Hold level; keep rotating fully";
  return true;
}

bool finishCompassCalibration() {
  if (!compassCalibrationActive) return false;
  if (!calibrationReady()) {
    calibrationMessage = "Need a full circle and more samples";
    return false;
  }
  const float rangeX = float(int32_t(calibrationMaxX)-calibrationMinX);
  const float rangeY = float(int32_t(calibrationMaxY)-calibrationMinY);
  const float averageRange = (rangeX+rangeY)*0.5f;
  compassOffsetX = (int32_t(calibrationMaxX)+calibrationMinX)*0.5f;
  compassOffsetY = (int32_t(calibrationMaxY)+calibrationMinY)*0.5f;
  // Preserve any axis reversal explicitly supplied for the module's mounting.
  compassScaleX = copysignf(averageRange/rangeX,compassScaleX);
  compassScaleY = copysignf(averageRange/rangeY,compassScaleY);
  compassCalibrated = true;
  compassCalibrationActive = false;
  hasCompassSample = false;
  calibrationMessage = "Calibration saved";
  return true;
}

void cancelCompassCalibration() {
  // Sampling never changes the working offsets/scales, so cancelling preserves
  // the prior calibrated state without a second settings copy.
  compassCalibrationActive = false;
  hasCompassSample = false;
  calibrationMessage = "Calibration cancelled";
}

CompassCalibration compassCalibration() {
  CompassCalibration result;
  result.offsetX = compassOffsetX;
  result.offsetY = compassOffsetY;
  result.scaleX = compassScaleX;
  result.scaleY = compassScaleY;
  result.calibrated = compassCalibrated;
  result.active = compassCalibrationActive;
  result.samples = calibrationSamples;
  if (calibrationSamples) {
    result.minX = calibrationMinX;
    result.maxX = calibrationMaxX;
    result.minY = calibrationMinY;
    result.maxY = calibrationMaxY;
  }
  result.ready = compassCalibrationActive && calibrationReady();
  return result;
}

const char *compassCalibrationMessage() { return calibrationMessage; }

bool sampleElevation(fs::FS &card, double latitude, double longitude,
                     float &meters, const char *folder) {
  BackgroundService::run();
  meters = NAN;
  if (!validLocation(latitude,longitude) || latitude == 90 || !folder)
    return false;
  if (longitude == 180) longitude = -180;
  const int tileLat = int(floor(latitude)), tileLon = int(floor(longitude));
  char path[96];
  snprintf(path,sizeof(path),"%s/%c%02d%c%03d.hgt",folder,
      tileLat < 0 ? 'S' : 'N',abs(tileLat),tileLon < 0 ? 'W' : 'E',abs(tileLon));
  static fs::File cached;
  static fs::FS *cachedCard = nullptr;
  static char cachedPath[96]{};
  // Looking for a file that is not on the card takes 60 to 90 ms, and this is asked
  // every second while moving. Remember the last missing tile for ten minutes.
  static char missingPath[96]{};
  static uint32_t missingAt = 0;
  if (!strcmp(path,missingPath) && uint32_t(millis()-missingAt) < 600000) return false;
  if (!cached || cachedCard != &card || strcmp(path,cachedPath)) {
    if (cached) cached.close();
    cached = card.open(path,FILE_READ);
    if (!cached) {
      // Some downloads use an uppercase extension.
      size_t length = strlen(path);
      memcpy(path+length-3,"HGT",3);
      cached = card.open(path,FILE_READ);
    }
    if (!cached) {
      memcpy(path+strlen(path)-3,"hgt",3);
      snprintf(missingPath,sizeof(missingPath),"%s",path);
      missingAt = millis();
      return false;
    }
    missingPath[0] = 0;
    cachedCard = &card;
    // Store lowercase so the next sample can reuse uppercase files too.
    size_t length = strlen(path);
    memcpy(path+length-3,"hgt",3);
    snprintf(cachedPath,sizeof(cachedPath),"%s",path);
  }
  const size_t size = cached.size();
  const uint32_t side = size == 1201UL*1201*2 ? 1201 :
                        size == 3601UL*3601*2 ? 3601 : 0;
  if (!side) return false;
  const double x = (longitude-tileLon)*(side-1);
  const double y = (tileLat+1-latitude)*(side-1);
  const uint32_t x0 = uint32_t(floor(x)), y0 = uint32_t(floor(y));
  const uint32_t x1 = x0 < side-1 ? x0+1 : x0;
  const uint32_t y1 = y0 < side-1 ? y0+1 : y0;
  const double fx = x-x0, fy = y-y0;
  const uint32_t xs[] = {x0,x1,x0,x1},ys[] = {y0,y0,y1,y1};
  const double weights[] = {(1-fx)*(1-fy),fx*(1-fy),(1-fx)*fy,fx*fy};
  double altitude = 0;
  for (uint8_t i = 0; i < 4; ++i) {
    // A void in a zero-weight neighbor does not invalidate an exact valid pixel.
    if (weights[i] <= 0) continue;
    int16_t value;
    if (!readHgt(cached,side,xs[i],ys[i],value)) return false;
    altitude += value*weights[i];
  }
  meters = float(altitude);
  return true;
}

}  // namespace Backcountry
