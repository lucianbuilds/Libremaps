#pragma once
#include "Busy.h"
// Online place search for Maps > Search > Search Online. It asks the public OpenStreetMap
// Nominatim service for places, streets, addresses and points of interest by name.
// The typed text and a rough (0.5 degree) search area go to nominatim.openstreetmap.org,
// with a User-Agent that names only this project. Needs Wi-Fi; results are not stored.
// Place data (c) OpenStreetMap contributors, ODbL.

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "NetFetch.h"
#include "WeatherData.h"

namespace OnlineSearch {
constexpr int kMaxHits = 8;
constexpr const char *kUserAgent = "Libremaps/2026 github.com/lucianbuilds/Libremaps";

struct Hit {
  char name[40];
  char detail[56];
  double lat, lon;
};
inline Hit hits[kMaxHits];
inline int count = 0;
inline bool pending = false, done = false, failed = false;
inline char query[48];
inline float biasLat = 0, biasLon = 0;

// Parses Nominatim jsonv2 results. Each result starts at {"place_id":.
inline int parse(const char *s, Hit *out, int limit) {
  int n = 0;
  const char *p = strstr(s, "{\"place_id\":");
  while (p && n < limit) {
    const char *next = strstr(p + 12, "{\"place_id\":");
    const char *lat = WeatherData::findIn(p, next, "\"lat\":\"");
    const char *lon = WeatherData::findIn(p, next, "\"lon\":\"");
    const char *display = WeatherData::findIn(p, next, "\"display_name\":\"");
    if (!lat || !lon || !display) break;
    Hit &h = out[n];
    memset(&h, 0, sizeof(h));
    h.lat = atof(lat + 7);
    h.lon = atof(lon + 7);
    char full[160];
    WeatherData::copyAscii(full, sizeof(full), display + 16);
    const char *name = WeatherData::findIn(p, next, "\"name\":\"");
    if (name) WeatherData::copyAscii(h.name, sizeof(h.name), name + 8);
    const char *comma = strchr(full, ',');
    const char *rest = full;
    if (!h.name[0]) {
      // An address has no name: use its first part, with the street when that part is a house number.
      size_t digits = 0;
      while (full[digits] >= '0' && full[digits] <= '9') ++digits;
      const char *cut = comma;
      if (comma && digits && comma == full + digits && comma[1]) {
        const char *street = comma + 1;
        while (*street == ' ') ++street;
        cut = strchr(street, ',');
      }
      const size_t len = cut ? size_t(cut - full) : strlen(full);
      char title[64];
      snprintf(title, sizeof(title), "%.*s", int(min<size_t>(len, sizeof(title) - 1)), full);
      char *w = title;
      for (const char *t = title; *t; ++t)
        if (*t != ',') *w++ = *t;
      *w = 0;
      snprintf(h.name, sizeof(h.name), "%s", title);
      rest = cut ? cut + 1 : "";
    } else if (comma && !strncmp(full, h.name, strlen(h.name))) rest = comma + 1;
    while (*rest == ' ') ++rest;
    snprintf(h.detail, sizeof(h.detail), "%s", rest);
    if (h.name[0] && h.lat >= -90 && h.lat <= 90 && h.lon >= -180 && h.lon <= 180) ++n;
    p = next;
  }
  return n;
}

inline void request(const char *text, float lat, float lon) {
  snprintf(query, sizeof(query), "%s", text);
  biasLat = lat;
  biasLon = lon;
  count = 0;
  done = failed = false;
  pending = true;
}

// Runs the pending search (blocking for a few seconds). Returns true when it finished.
inline bool poll() {
  if (!pending) return false;
  Busy::Scope busy;
  pending = false;
  done = true;
  failed = true;
  count = 0;
  if (!WifiLink::connected()) return true;
  char encoded[160];
  size_t n = 0;
  for (const char *p = query; *p && n + 4 < sizeof(encoded); ++p) {
    const unsigned char c = (unsigned char)*p;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) encoded[n++] = char(c);
    else n += snprintf(encoded + n, sizeof(encoded) - n, "%%%02X", c);
  }
  encoded[n] = 0;
  // Bias toward the user's area (not a hard limit) using a rounded rectangle.
  const float cLat = roundf(biasLat * 2) / 2, cLon = roundf(biasLon * 2) / 2;
  char url[320];
  snprintf(url, sizeof(url),
           "https://nominatim.openstreetmap.org/search?q=%s&format=jsonv2&limit=%d&viewbox=%.1f,%.1f,%.1f,%.1f&bounded=0",
           encoded, kMaxHits, cLon - 1.0f, cLat + 1.0f, cLon + 1.0f, cLat - 1.0f);
  WiFiClientSecure client;
  NetFetch::useBundle(client);
  client.setTimeout(10);
  HTTPClient http;
  http.setTimeout(10000);
  http.setUserAgent(kUserAgent);
  if (!http.begin(client, url)) return true;
  if (http.GET() == 200) {
    const String body = http.getString();
    if (body.length() < 40000) {
      count = parse(body.c_str(), hits, kMaxHits);
      failed = false;
    }
  }
  http.end();
  return true;
}
}  // namespace OnlineSearch
