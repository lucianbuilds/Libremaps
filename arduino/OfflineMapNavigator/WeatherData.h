#pragma once
// Forecast parsing and weather-code mapping for the Weather app. It has no Arduino
// dependencies, so it can be built and tested on a computer (tools/test_weather_data.cpp).
//
// Two sources are understood, both stored on SD exactly as downloaded:
//   Open-Meteo   current + hourly + daily, with every detail the app shows.
//   MET Norway   hourly-then-6-hourly instants. It has no gusts, visibility, UV or
//                precipitation chance, so those show as "--"; the feels-like and dew
//                point are calculated, and the days are grouped from the hours.
// Missing values are NAN. Times are "local seconds": the local wall-clock time read as
// if it were UTC, so a date or hour can be taken with plain division.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace WeatherData {
constexpr uint16_t kMaxHours = 336;
constexpr uint8_t kMaxDays = 16;

enum class Source : uint8_t { None, OpenMeteo, MetNorway };

struct Hour {
  int64_t t;
  float temp, feels, humidity, precipProb, precip, wind, gust, windDir, cloud, vis, dew, uv, pressure;
  uint8_t code, isDay;
};
struct Day {
  int64_t t;  // local midnight
  float hi, lo, precipSum, precipProb, uvMax, windMax, gustMax;
  int16_t sunrise, sunset;  // minutes after local midnight, -1 if unknown
  uint8_t code;
};
struct Current {
  int64_t t;
  float temp, feels, humidity, precip, cloud, pressure, wind, windDir, gust;
  uint8_t code, isDay;
};
struct Data {
  Source source;
  bool valid;
  int32_t utcOffset;  // seconds
  float lat, lon;
  Current cur;
  uint16_t hourCount;
  uint8_t dayCount;
  Hour hours[kMaxHours];
  Day days[kMaxDays];
};

inline bool has(float v) { return !isnan(v); }

inline int64_t civilToSeconds(int y, int m, int d, int hh, int mm, int ss) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (era * 146097 + doe - 719468) * 86400 + hh * 3600 + mm * 60 + ss;
}

// "YYYY-MM-DD", "YYYY-MM-DDTHH:MM" or "...THH:MM:SSZ". minutesOfDay receives HH*60+MM.
inline bool parseTime(const char *p, int64_t &out, int16_t *minutesOfDay = nullptr) {
  int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
  if (sscanf(p, "%4d-%2d-%2d", &y, &m, &d) != 3 || y < 2000 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  const char *t = strchr(p, 'T');
  const char *quote = strchr(p, '"');
  if (t && (!quote || t < quote)) sscanf(t + 1, "%2d:%2d:%2d", &hh, &mm, &ss);
  out = civilToSeconds(y, m, d, hh, mm, ss);
  if (minutesOfDay) *minutesOfDay = int16_t(hh * 60 + mm);
  return true;
}

inline const char *findIn(const char *from, const char *end, const char *needle) {
  const char *p = strstr(from, needle);
  return p && (!end || p < end) ? p : nullptr;
}
inline float numberAfter(const char *p) {
  while (*p == ' ') ++p;
  if (!strncmp(p, "null", 4)) return NAN;
  char *e = nullptr;
  const float v = strtof(p, &e);
  return e == p ? NAN : v;
}
inline float scalar(const char *from, const char *end, const char *key) {
  char pat[48];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char *p = findIn(from, end, pat);
  return p ? numberAfter(p + strlen(pat)) : NAN;
}
inline const char *arrayStart(const char *from, const char *key) {
  char pat[48];
  snprintf(pat, sizeof(pat), "\"%s\":[", key);
  const char *p = strstr(from, pat);
  return p ? p + strlen(pat) : nullptr;
}
template <class F> inline int forEachNumber(const char *p, int limit, F f) {
  int n = 0;
  while (p && n < limit) {
    while (*p == ' ' || *p == ',' || *p == '\n') ++p;
    if (*p == ']' || *p == 0) break;
    f(n, numberAfter(p));
    while (*p && *p != ',' && *p != ']') ++p;
    ++n;
  }
  return n;
}
template <class F> inline int forEachString(const char *p, int limit, F f) {
  int n = 0;
  while (p && n < limit) {
    while (*p == ' ' || *p == ',' || *p == '\n') ++p;
    if (*p != '"') break;
    f(n, p + 1);
    p = strchr(p + 1, '"');
    if (!p) break;
    ++p;
    ++n;
  }
  return n;
}

inline void clearHour(Hour &h) {
  memset(&h, 0, sizeof(h));
  for (float *f = &h.temp; f <= &h.pressure; ++f) *f = NAN;
  h.isDay = 1;
}
inline void clearDay(Day &d) {
  memset(&d, 0, sizeof(d));
  d.hi = d.lo = d.precipSum = d.precipProb = d.uvMax = d.windMax = d.gustMax = NAN;
  d.sunrise = d.sunset = -1;
}
inline void clearData(Data &d) {
  memset(&d, 0, sizeof(d));
  d.lat = d.lon = NAN;
  d.cur.temp = d.cur.feels = d.cur.humidity = d.cur.precip = d.cur.cloud = d.cur.pressure = d.cur.wind = d.cur.windDir =
      d.cur.gust = NAN;
  d.cur.isDay = 1;
  for (auto &h : d.hours) clearHour(h);
  for (auto &day : d.days) clearDay(day);
}

inline uint8_t toCode(float v) { return has(v) && v >= 0 && v < 100 ? uint8_t(v + 0.5f) : 0; }

inline bool parseOpenMeteo(const char *s, Data &d) {
  clearData(d);
  if (!strstr(s, "\"hourly\":{")) return false;
  float off = scalar(s, nullptr, "utc_offset_seconds");
  d.utcOffset = has(off) ? int32_t(off) : 0;
  d.lat = scalar(s, nullptr, "latitude");
  d.lon = scalar(s, nullptr, "longitude");

  if (const char *cur = strstr(s, "\"current\":{")) {
    const char *end = strchr(cur, '}');
    if (const char *t = findIn(cur, end, "\"time\":\"")) parseTime(t + 8, d.cur.t);
    d.cur.temp = scalar(cur, end, "temperature_2m");
    d.cur.feels = scalar(cur, end, "apparent_temperature");
    d.cur.humidity = scalar(cur, end, "relative_humidity_2m");
    d.cur.precip = scalar(cur, end, "precipitation");
    d.cur.cloud = scalar(cur, end, "cloud_cover");
    d.cur.pressure = scalar(cur, end, "pressure_msl");
    d.cur.wind = scalar(cur, end, "wind_speed_10m");
    d.cur.windDir = scalar(cur, end, "wind_direction_10m");
    d.cur.gust = scalar(cur, end, "wind_gusts_10m");
    d.cur.code = toCode(scalar(cur, end, "weather_code"));
    const float day = scalar(cur, end, "is_day");
    d.cur.isDay = has(day) ? day > 0.5f : 1;
  }

  const char *hr = strstr(s, "\"hourly\":{");
  d.hourCount = uint16_t(forEachString(arrayStart(hr, "time"), kMaxHours, [&](int i, const char *t) { parseTime(t, d.hours[i].t); }));
  struct Col { const char *key; float Hour::*field; };
  static const Col cols[] = {{"temperature_2m", &Hour::temp}, {"apparent_temperature", &Hour::feels},
                             {"relative_humidity_2m", &Hour::humidity}, {"precipitation_probability", &Hour::precipProb},
                             {"precipitation", &Hour::precip}, {"wind_speed_10m", &Hour::wind},
                             {"wind_gusts_10m", &Hour::gust}, {"wind_direction_10m", &Hour::windDir},
                             {"cloud_cover", &Hour::cloud}, {"visibility", &Hour::vis}, {"dew_point_2m", &Hour::dew},
                             {"uv_index", &Hour::uv}, {"pressure_msl", &Hour::pressure}};
  for (const Col &c : cols)
    forEachNumber(arrayStart(hr, c.key), d.hourCount, [&](int i, float v) { d.hours[i].*(c.field) = v; });
  forEachNumber(arrayStart(hr, "weather_code"), d.hourCount, [&](int i, float v) { d.hours[i].code = toCode(v); });
  forEachNumber(arrayStart(hr, "is_day"), d.hourCount, [&](int i, float v) { d.hours[i].isDay = has(v) ? v > 0.5f : 1; });

  if (const char *dy = strstr(s, "\"daily\":{")) {
    d.dayCount = uint8_t(forEachString(arrayStart(dy, "time"), kMaxDays, [&](int i, const char *t) { parseTime(t, d.days[i].t); }));
    struct DCol { const char *key; float Day::*field; };
    static const DCol dcols[] = {{"temperature_2m_max", &Day::hi}, {"temperature_2m_min", &Day::lo},
                                 {"precipitation_sum", &Day::precipSum}, {"precipitation_probability_max", &Day::precipProb},
                                 {"uv_index_max", &Day::uvMax}, {"wind_speed_10m_max", &Day::windMax},
                                 {"wind_gusts_10m_max", &Day::gustMax}};
    for (const DCol &c : dcols)
      forEachNumber(arrayStart(dy, c.key), d.dayCount, [&](int i, float v) { d.days[i].*(c.field) = v; });
    forEachNumber(arrayStart(dy, "weather_code"), d.dayCount, [&](int i, float v) { d.days[i].code = toCode(v); });
    forEachString(arrayStart(dy, "sunrise"), d.dayCount, [&](int i, const char *t) {
      int64_t ignored;
      parseTime(t, ignored, &d.days[i].sunrise);
    });
    forEachString(arrayStart(dy, "sunset"), d.dayCount, [&](int i, const char *t) {
      int64_t ignored;
      parseTime(t, ignored, &d.days[i].sunset);
    });
  }
  d.source = Source::OpenMeteo;
  d.valid = d.hourCount > 0;
  return d.valid;
}

// MET Norway symbol_code ("lightrainshowers_day") to the nearest WMO weather code.
inline uint8_t codeFromSymbol(const char *sym, bool &isDay) {
  isDay = strstr(sym, "_night") == nullptr;
  const bool light = strstr(sym, "light") == sym, heavy = strstr(sym, "heavy") == sym;
  if (strstr(sym, "thunder")) return 95;
  if (strstr(sym, "sleet")) return 67;
  if (strstr(sym, "snowshowers")) return 85;
  if (strstr(sym, "snow")) return light ? 71 : heavy ? 75 : 73;
  if (strstr(sym, "rainshowers")) return light ? 80 : heavy ? 82 : 81;
  if (strstr(sym, "rain")) return light ? 61 : heavy ? 65 : 63;
  if (strstr(sym, "fog")) return 45;
  if (strstr(sym, "partlycloudy")) return 2;
  if (strstr(sym, "cloudy")) return 3;
  if (strstr(sym, "fair")) return 1;
  return 0;
}

inline float dewPoint(float t, float rh) {
  if (!has(t) || !has(rh) || rh <= 0) return NAN;
  const float a = 17.27f, b = 237.7f;
  const float g = (a * t) / (b + t) + logf(rh / 100.0f);
  return (b * g) / (a - g);
}
// Apparent temperature (Australian Bureau of Meteorology formula), wind in m/s.
inline float apparent(float t, float rh, float windMs) {
  if (!has(t) || !has(rh) || !has(windMs)) return NAN;
  const float e = rh / 100.0f * 6.105f * expf(17.27f * t / (237.7f + t));
  return t + 0.33f * e - 0.70f * windMs - 4.0f;
}

inline bool parseMet(const char *s, Data &d) {
  clearData(d);
  const char *series = strstr(s, "\"timeseries\":[");
  if (!series) return false;
  if (const char *co = strstr(s, "\"coordinates\":[")) {
    float lon = NAN, lat = NAN;
    sscanf(co + 15, "%f,%f", &lon, &lat);
    d.lon = lon;
    d.lat = lat;
  }
  // MET gives UTC; the local zone is estimated from longitude.
  d.utcOffset = has(d.lon) ? int32_t(lroundf(d.lon / 15.0f)) * 3600 : 0;
  const char *p = series;
  uint16_t n = 0;
  while (n < kMaxHours) {
    const char *entry = strstr(p, "{\"time\":\"");
    if (!entry) break;
    const char *next = strstr(entry + 9, "{\"time\":\"");
    const char *end = next;
    int64_t utc = 0;
    if (!parseTime(entry + 9, utc)) break;
    Hour &h = d.hours[n];
    h.t = utc + d.utcOffset;
    h.temp = scalar(entry, end, "air_temperature");
    h.humidity = scalar(entry, end, "relative_humidity");
    const float ws = scalar(entry, end, "wind_speed");
    h.wind = has(ws) ? ws * 3.6f : NAN;
    h.windDir = scalar(entry, end, "wind_from_direction");
    h.cloud = scalar(entry, end, "cloud_area_fraction");
    h.pressure = scalar(entry, end, "air_pressure_at_sea_level");
    h.dew = scalar(entry, end, "dew_point_temperature");
    if (!has(h.dew)) h.dew = dewPoint(h.temp, h.humidity);
    h.feels = apparent(h.temp, h.humidity, ws);
    const char *one = findIn(entry, end, "\"next_1_hours\":");
    const char *six = findIn(entry, end, "\"next_6_hours\":");
    const char *use = one ? one : six;
    if (use) {
      const char *sym = findIn(use, end, "\"symbol_code\":\"");
      bool day = true;
      if (sym) h.code = codeFromSymbol(sym + 15, day);
      h.isDay = day;
      const float amount = scalar(use, end, "precipitation_amount");
      h.precip = has(amount) ? (one ? amount : amount / 6.0f) : NAN;
    }
    ++n;
    if (!next) break;
    p = next;
  }
  d.hourCount = n;
  // Group into local days.
  uint8_t days = 0;
  for (uint16_t i = 0; i < n && days <= kMaxDays; ++i) {
    const int64_t midnight = d.hours[i].t - d.hours[i].t % 86400;
    if (!days || d.days[days - 1].t != midnight) {
      if (days == kMaxDays) break;
      clearDay(d.days[days]);
      d.days[days].t = midnight;
      d.days[days].precipSum = 0;
      ++days;
    }
    Day &day = d.days[days - 1];
    const Hour &h = d.hours[i];
    if (has(h.temp)) {
      if (!has(day.hi) || h.temp > day.hi) day.hi = h.temp;
      if (!has(day.lo) || h.temp < day.lo) day.lo = h.temp;
    }
    const float step = i + 1 < n ? float(d.hours[i + 1].t - h.t) / 3600.0f : 1.0f;
    if (has(h.precip)) day.precipSum += h.precip * (step > 6 ? 6 : step);
    if (has(h.wind) && (!has(day.windMax) || h.wind > day.windMax)) day.windMax = h.wind;
    const int hour = int((h.t % 86400) / 3600);
    if (!day.code || (hour >= 9 && hour <= 15)) day.code = h.code;
  }
  d.dayCount = days;
  d.cur.t = n ? d.hours[0].t : 0;
  if (n) {
    const Hour &h = d.hours[0];
    d.cur.temp = h.temp;
    d.cur.feels = h.feels;
    d.cur.humidity = h.humidity;
    d.cur.precip = h.precip;
    d.cur.cloud = h.cloud;
    d.cur.pressure = h.pressure;
    d.cur.wind = h.wind;
    d.cur.windDir = h.windDir;
    d.cur.gust = h.gust;
    d.cur.code = h.code;
    d.cur.isDay = h.isDay;
  }
  d.source = Source::MetNorway;
  d.valid = n > 0;
  return d.valid;
}

inline bool parse(const char *s, Data &d) {
  if (strstr(s, "\"timeseries\":[")) return parseMet(s, d);
  return parseOpenMeteo(s, d);
}

// Index of the hour that contains `localNow` (the last hour at or before it).
inline int hourIndexAt(const Data &d, int64_t localNow) {
  int best = 0;
  for (int i = 0; i < d.hourCount; ++i) {
    if (d.hours[i].t <= localNow) best = i;
    else break;
  }
  return best;
}

enum class Icon : uint8_t { Sun, Moon, PartlySun, PartlyMoon, Cloud, Fog, Drizzle, Rain, HeavyRain, Showers, Snow, Sleet, Thunder };
inline Icon iconFor(uint8_t code, bool day) {
  switch (code) {
    case 0: return day ? Icon::Sun : Icon::Moon;
    case 1: case 2: return day ? Icon::PartlySun : Icon::PartlyMoon;
    case 3: return Icon::Cloud;
    case 45: case 48: return Icon::Fog;
    case 51: case 53: case 55: return Icon::Drizzle;
    case 56: case 57: case 66: case 67: return Icon::Sleet;
    case 61: case 63: return Icon::Rain;
    case 65: return Icon::HeavyRain;
    case 80: case 81: case 82: return Icon::Showers;
    case 71: case 73: case 75: case 77: case 85: case 86: return Icon::Snow;
    case 95: case 96: case 99: return Icon::Thunder;
    default: return Icon::Cloud;
  }
}
inline const char *conditionText(uint8_t code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Cloudy";
    case 45: return "Fog";
    case 48: return "Freezing fog";
    case 51: return "Light drizzle";
    case 53: return "Drizzle";
    case 55: return "Heavy drizzle";
    case 56: case 57: return "Freezing drizzle";
    case 61: return "Light rain";
    case 63: return "Rain";
    case 65: return "Heavy rain";
    case 66: case 67: return "Freezing rain";
    case 71: return "Light snow";
    case 73: return "Snow";
    case 75: return "Heavy snow";
    case 77: return "Snow grains";
    case 80: return "Light showers";
    case 81: return "Showers";
    case 82: return "Heavy showers";
    case 85: return "Snow showers";
    case 86: return "Heavy snow showers";
    case 95: return "Thunderstorm";
    case 96: case 99: return "Thunderstorm, hail";
    default: return "Unknown";
  }
}
inline const char *compassText(float deg) {
  static const char *names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  if (!has(deg)) return "--";
  int i = int((deg + 22.5f) / 45.0f);
  return names[((i % 8) + 8) % 8];
}
inline const char *uvText(float uv) {
  if (!has(uv)) return "--";
  return uv < 3 ? "Low" : uv < 6 ? "Moderate" : uv < 8 ? "High" : uv < 11 ? "Very high" : "Extreme";
}
// 0 = Sunday, from local seconds.
inline int weekday(int64_t localSeconds) { return int(((localSeconds / 86400) + 4) % 7); }
inline void civilFromSeconds(int64_t localSeconds, int &y, int &m, int &d) {
  int64_t z = localSeconds / 86400 + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t yy = yoe + era * 400;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = int(doy - (153 * mp + 2) / 5 + 1);
  m = int(mp < 10 ? mp + 3 : mp - 9);
  y = int(yy + (m <= 2));
}

// One result of an online city search (Open-Meteo geocoding).
struct Place {
  char name[28];
  char region[24];
  char country[20];
  float lat, lon;
};
inline void copyAscii(char *dst, size_t size, const char *src) {
  size_t n = 0;
  while (*src && *src != '"' && n + 1 < size) {
    const unsigned char c = (unsigned char)*src++;
    if (c == '\\') {  // skip escapes such as é or \"
      if (*src) ++src;
      continue;
    }
    if (c >= 0x20 && c < 0x7F) dst[n++] = char(c);
  }
  dst[n] = 0;
}
inline int parsePlaces(const char *s, Place *out, int limit) {
  int n = 0;
  const char *p = strstr(s, "\"results\":[");
  while (p && n < limit) {
    const char *obj = strstr(p, "{\"id\":");
    if (!obj) break;
    const char *next = strstr(obj + 6, "{\"id\":");
    Place &pl = out[n];
    memset(&pl, 0, sizeof(pl));
    const char *name = findIn(obj, next, "\"name\":\"");
    if (!name) break;
    copyAscii(pl.name, sizeof(pl.name), name + 8);
    if (const char *r = findIn(obj, next, "\"admin1\":\"")) copyAscii(pl.region, sizeof(pl.region), r + 10);
    if (const char *c = findIn(obj, next, "\"country\":\"")) copyAscii(pl.country, sizeof(pl.country), c + 11);
    pl.lat = scalar(obj, next, "latitude");
    pl.lon = scalar(obj, next, "longitude");
    if (!pl.name[0] || !has(pl.lat) || !has(pl.lon)) break;
    ++n;
    p = next;
  }
  return n;
}
}  // namespace WeatherData
