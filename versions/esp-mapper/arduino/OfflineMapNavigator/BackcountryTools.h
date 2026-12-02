#pragma once

#include <Arduino.h>
#include <FS.h>
#include "MapTypes.h"

namespace Backcountry {

// WGS84 UTM and 1-meter MGRS, with Norway/Svalbard zone exceptions.
// UTM includes an explicit N/S hemisphere, MGRS includes its latitude band.
// Returns false outside 80 S..84 N (UPS is not implemented), or on bad input.
bool formatCoordinates(const GeoPoint &point, char *utm, size_t utmLength,
                       char *mgrs, size_t mgrsLength);

// Approximate sunrise/sunset at a sea-level, unobstructed horizon. The date is
// the desired local calendar date; outputs are UTC minutes modulo 1440.
// The caller applies its configured time-zone offset. False for polar day/night.
bool solarTimes(int year, int month, int day, double latitude, double longitude,
                float &sunriseUtcMinutes, float &sunsetUtcMinutes);

// Optional HMC5883L (0x1E) / QMC5883L (0x0D) on a dedicated I2C bus.
// Negative pins disable probing. The return value means a sensor was detected.
// Heading remains unavailable until calibrated=true and finite, nonzero scale
// factors are supplied. Hold the mounted sensor level; this is not tilt-compensated.
// Calibration: correctedX=(rawX-offsetX)*scaleX, likewise Y. Declination is degrees
// east of magnetic north; it can also include your sensor mounting angle.
bool beginCompass(int sda, int scl, float declination, float offsetX,
                  float offsetY, float scaleX, float scaleY, bool calibrated);
bool compassHeading(float &degrees);
const char *compassName();
// Fresh sensor axes before calibration; false if not ready, disconnected, or
// saturated. Raw XYZ is exposed for setup and calibration diagnostics.
bool compassRaw(int16_t &x, int16_t &y, int16_t &z);
struct CompassCalibration {
  float offsetX = 0, offsetY = 0, scaleX = 1, scaleY = 1;
  uint32_t samples = 0;
  int16_t minX = 0, maxX = 0, minY = 0, maxY = 0;
  bool calibrated = false, active = false, ready = false;
};
// Hold level and rotate a complete circle in the device's desired orientation.
// Poll sampleCompassCalibration while active. Save is accepted only after >=32
// fresh samples, sufficient field span, and all eight directional sectors.
// Heading is unavailable during calibration; cancel restores the prior values.
// After success, persist offset/scale fields and the display orientation in NVS.
bool beginCompassCalibration();
bool sampleCompassCalibration();
bool finishCompassCalibration();
void cancelCompassCalibration();
CompassCalibration compassCalibration();
const char *compassCalibrationMessage();

// Read only the needed pixels of an uncompressed 1201/3601 square SRTM HGT file.
// Files use the southwest-corner name, e.g. /elevation/N37W123.hgt. Returns false
// for missing/malformed tiles or -32768 voids; bilinear results are meters MSL.
bool sampleElevation(fs::FS &card, double latitude, double longitude,
                     float &meters, const char *folder = "/elevation");

float distanceMeters(const GeoPoint &a, const GeoPoint &b);
float bearingDegrees(const GeoPoint &from, const GeoPoint &to);
float normalizeHeading(float degrees);  // 0..360
float relativeBearing(float targetBearing, float heading);  // -180..180

// Local tangent-plane projection, suited to short GPX route segments. Fraction
// is clamped 0..1, nearest is on the segment, and crossTrackMeters is unsigned.
// Returns the segment length in meters; duplicate endpoints are supported.
float projectToSegment(const GeoPoint &point, const GeoPoint &start,
                       const GeoPoint &end, float &fraction, GeoPoint &nearest,
                       float &crossTrackMeters);

}  // namespace Backcountry
