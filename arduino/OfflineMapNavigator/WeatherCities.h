#pragma once
#include "Busy.h"
// Saved cities for the Weather app, their forecast downloads, and the online city
// search. The list is /weather/cities.txt ("id|lat|lon|name" per line); each city's
// forecast is /weather/c<id>.json. City 0 is always "My location" and follows the GPS
// fix, or the map centre without one. Requests carry only rounded coordinates, and
// the typed name for a search; nothing that identifies the device.

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "NetFetch.h"
#include "WeatherData.h"

namespace WeatherCities {
constexpr uint8_t kMaxCities = 6;
constexpr size_t kMaxForecastBytes = 384UL * 1024;
constexpr const char *kListPath = "/weather/cities.txt";
// MET Norway requires a User-Agent that names the application. It names the project only.
constexpr const char *kUserAgent = "Libremaps/2026 github.com/lucianbuilds/Libremaps";

struct City {
  uint8_t id;
  char name[28];
  float lat, lon;
};
inline City cities[kMaxCities];
inline uint8_t count = 0;

inline void path(uint8_t id, char *out, size_t size) { snprintf(out, size, "/weather/c%u.json", unsigned(id)); }

inline void save(bool sdReady) {
  if (!sdReady) return;
  NetFetch::ensureDirectory("/weather");
  SD.remove(kListPath);
  File file = SD.open(kListPath, FILE_WRITE);
  if (!file) return;
  for (uint8_t i = 0; i < count; ++i) file.printf("%u|%.4f|%.4f|%s\n", unsigned(cities[i].id), cities[i].lat, cities[i].lon, cities[i].name);
  file.close();
}

// Loads the list. City 0 ("My location") is created when missing.
inline void load(bool sdReady) {
  count = 0;
  if (sdReady && SD.exists(kListPath)) {
    File file = SD.open(kListPath, FILE_READ);
    while (file && file.available() && count < kMaxCities) {
      char line[96];
      const size_t n = file.readBytesUntil('\n', line, sizeof(line) - 1);
      line[n] = 0;
      unsigned id = 0;
      float lat = 0, lon = 0;
      int used = 0;
      if (sscanf(line, "%u|%f|%f|%n", &id, &lat, &lon, &used) < 3 || used <= 0 || id > 9) continue;
      City &c = cities[count++];
      c.id = uint8_t(id);
      c.lat = lat;
      c.lon = lon;
      snprintf(c.name, sizeof(c.name), "%s", line + used);
      for (char *p = c.name; *p; ++p)
        if (*p == '\r') *p = 0;
    }
    if (file) file.close();
  }
  if (!count || cities[0].id != 0) {
    for (uint8_t i = count; i > 0; --i)
      if (i < kMaxCities) cities[i] = cities[i - 1];
    if (count < kMaxCities) ++count;
    cities[0] = City{0, "My location", 0, 0};
  }
}

inline bool full() { return count >= kMaxCities; }

inline bool add(const char *name, float lat, float lon, bool sdReady) {
  for (uint8_t i = 0; i < count; ++i)  // the same place twice adds nothing
    if (fabsf(cities[i].lat - lat) < 0.02f && fabsf(cities[i].lon - lon) < 0.02f) return false;
  if (full()) return false;
  uint8_t id = 1;
  for (; id < 10; ++id) {
    bool used = false;
    for (uint8_t i = 0; i < count; ++i) used |= cities[i].id == id;
    if (!used) break;
  }
  City &c = cities[count++];
  c.id = id;
  c.lat = lat;
  c.lon = lon;
  snprintf(c.name, sizeof(c.name), "%s", name);
  save(sdReady);
  return true;
}

inline void remove(uint8_t index, bool sdReady) {
  if (index == 0 || index >= count) return;
  char file[32];
  path(cities[index].id, file, sizeof(file));
  if (sdReady) SD.remove(file);
  for (uint8_t i = index; i + 1 < count; ++i) cities[i] = cities[i + 1];
  --count;
  save(sdReady);
}

inline void setHere(float lat, float lon, bool sdReady) {
  if (!count) return;
  if (fabsf(cities[0].lat - lat) < 0.005f && fabsf(cities[0].lon - lon) < 0.005f) return;
  cities[0].lat = lat;
  cities[0].lon = lon;
  save(sdReady);
}

inline void forecastUrl(float lat, float lon, char *url, size_t size) {
  snprintf(url, size,
           "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
           "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,precipitation,weather_code,"
           "cloud_cover,pressure_msl,wind_speed_10m,wind_direction_10m,wind_gusts_10m"
           "&hourly=temperature_2m,apparent_temperature,precipitation_probability,precipitation,weather_code,"
           "cloud_cover,visibility,wind_speed_10m,wind_direction_10m,wind_gusts_10m,relative_humidity_2m,"
           "dew_point_2m,uv_index,pressure_msl,is_day"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset,uv_index_max,"
           "precipitation_sum,precipitation_probability_max,wind_speed_10m_max,wind_gusts_10m_max"
           "&forecast_days=14&timezone=auto",
           lat, lon);
}

inline const char *lastSource = "none";

// Downloads one city: Open-Meteo twice, then MET Norway. The file is replaced only
// when a complete response arrived.
inline NetFetch::Outcome download(const City &city, bool sdReady) {
  char file[32], url[900];
  path(city.id, file, sizeof(file));
  forecastUrl(city.lat, city.lon, url, sizeof(url));
  NetFetch::Outcome out;
  for (uint8_t attempt = 0; attempt < 2; ++attempt) {
    out = NetFetch::download(url, file, kMaxForecastBytes, sdReady);
    if (out.result == NetFetch::Result::Ok) {
      lastSource = "Open-Meteo";
      return out;
    }
    if (out.result == NetFetch::Result::NoWifi || out.result == NetFetch::Result::NoSd) return out;
  }
  snprintf(url, sizeof(url), "https://api.met.no/weatherapi/locationforecast/2.0/compact?lat=%.2f&lon=%.2f", city.lat, city.lon);
  const NetFetch::Outcome met = NetFetch::download(url, file, kMaxForecastBytes, sdReady, kUserAgent);
  if (met.result == NetFetch::Result::Ok) {
    lastSource = "MET Norway";
    return met;
  }
  return out;  // report the first source's failure
}

// Online city search. Returns the number of results, or -1 when the request failed.
inline int search(const char *name, WeatherData::Place *out, int max) {
  Busy::Scope busy;
  if (!WifiLink::connected()) return -1;
  char encoded[96];
  size_t n = 0;
  for (const char *p = name; *p && n + 4 < sizeof(encoded); ++p) {
    const unsigned char c = (unsigned char)*p;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) encoded[n++] = char(c);
    else n += snprintf(encoded + n, sizeof(encoded) - n, "%%%02X", c);
  }
  encoded[n] = 0;
  char url[200];
  snprintf(url, sizeof(url), "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=%d&language=en&format=json", encoded, max);
  WiFiClientSecure client;
  NetFetch::useBundle(client);
  client.setTimeout(8);
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return -1;
  int found = -1;
  if (http.GET() == 200) {
    const String body = http.getString();
    found = body.length() < 12000 ? WeatherData::parsePlaces(body.c_str(), out, max) : -1;
  }
  http.end();
  return found;
}
}  // namespace WeatherCities
