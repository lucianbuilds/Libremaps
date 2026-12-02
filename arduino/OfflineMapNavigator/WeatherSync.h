#pragma once
// 14-day hourly forecast, with no account or key. Open-Meteo is tried first (twice),
// then the Norwegian Meteorological Institute (api.met.no) if that fails. Requests
// carry the location rounded to about 1 km and nothing that identifies the device.
// Each response is stored as received, so the app can read it later:
//   /weather/forecast.json      Open-Meteo, hourly
//   /weather/forecast_met.json  MET Norway, hourly then 6-hourly
// This file also looks up the local UTC offset for the automatic time zone.

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "NetFetch.h"

namespace WeatherSync {
constexpr uint8_t kForecastDays = 14;
constexpr size_t kMaxForecastBytes = 384UL * 1024;
constexpr const char *kForecastPath = "/weather/forecast.json";
constexpr const char *kMetPath = "/weather/forecast_met.json";
// MET Norway requires a User-Agent that names the application. It names the project only.
constexpr const char *kUserAgent = "Libremaps/2026 github.com/lucianbuilds/Libremaps";

inline const char *lastSource = "none";  // which service the last successful download used

inline NetFetch::Outcome downloadForecast(double latitude, double longitude, bool sdReady) {
  char url[320];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
           "&hourly=temperature_2m,relative_humidity_2m,precipitation_probability,precipitation,"
           "wind_speed_10m,wind_gusts_10m,weather_code&forecast_days=%u&timezone=auto",
           latitude, longitude, unsigned(kForecastDays));
  NetFetch::Outcome out;
  for (uint8_t attempt = 0; attempt < 2; ++attempt) {
    out = NetFetch::download(url, kForecastPath, kMaxForecastBytes, sdReady);
    if (out.result == NetFetch::Result::Ok) {
      lastSource = "Open-Meteo";
      if (sdReady) SD.remove(kMetPath);
      return out;
    }
    if (out.result == NetFetch::Result::NoWifi || out.result == NetFetch::Result::NoSd) return out;
  }
  snprintf(url, sizeof(url), "https://api.met.no/weatherapi/locationforecast/2.0/compact?lat=%.2f&lon=%.2f", latitude,
           longitude);
  const NetFetch::Outcome met = NetFetch::download(url, kMetPath, kMaxForecastBytes, sdReady, kUserAgent);
  if (met.result == NetFetch::Result::Ok) {
    lastSource = "MET Norway";
    SD.remove(kForecastPath);
    return met;
  }
  return out;  // report the first source's failure
}

// Looks up the current UTC offset (daylight saving included) for a place, in minutes.
// A small request: the answer is a few hundred bytes. Returns false on any failure.
inline bool fetchUtcOffset(double latitude, double longitude, int &minutes) {
  if (!WifiLink::connected()) return false;
  char url[200];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&daily=sunrise&forecast_days=1&timezone=auto",
           latitude, longitude);
  WiFiClientSecure client;
  NetFetch::useBundle(client);
  client.setTimeout(6);
  HTTPClient http;
  http.setTimeout(6000);
  if (!http.begin(client, url)) return false;
  bool ok = false;
  if (http.GET() == 200) {
    const String body = http.getString();
    const int at = body.indexOf("\"utc_offset_seconds\":");
    if (at >= 0) {
      const long seconds = body.substring(at + 21).toInt();
      if (seconds > -14L * 3600 && seconds < 15L * 3600) {
        minutes = int(seconds / 60);
        ok = true;
      }
    }
  }
  http.end();
  return ok;
}
}
