#pragma once
#include "Busy.h"
// Update check and network time. Runs only from a user action while Wi-Fi is
// joined. It makes one HTTPS GET to the public Libremaps manifest and sends no
// device identifiers. The server's Date header sets the clock, so the top bar
// can show the time without GPS. The board never installs anything from here.

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <sys/time.h>
#include <time.h>
#include <string.h>
#include <esp_sntp.h>
#include "WifiLink.h"
#include "NetFetch.h"

namespace NetCheck {
// Keep in step with the release written to version.json (tools/make_version_json.py).
constexpr const char *kFirmwareVersion = "2026.12.01";
constexpr const char *kManifestUrl = "https://raw.githubusercontent.com/lucianbuilds/Libremaps/main/version.json";
constexpr size_t kMaxManifestBytes = 2048;
constexpr uint32_t kTimeoutMs = 10000;

enum class Status : uint8_t {
  NotChecked, Checking, NoWifi, Unreachable, BadResponse, TooLarge, Invalid, UpToDate, UpdateAvailable
};

struct Result {
  Status status = Status::NotChecked;
  char latest[24] = {0};
  int code = 0;  // HTTP status, or a negative connection error from the last check
};
inline Result last;
// True once the system clock has been set, from GPS or from a server's Date header.
// It stays true after the GPS fix is lost, so the top bar keeps the time.
inline bool clockValid = false;

// Seconds since 1970-01-01 UTC for a Gregorian date (month 1-12). No timegm needed.
inline time_t utcSeconds(int year, int month, int day, int hour, int minute, int second) {
  const long y = long(year) - (month <= 2 ? 1 : 0);
  const long era = (y >= 0 ? y : y - 399) / 400;
  const long yoe = y - era * 400;
  const long doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long days = era * 146097 + doe - 719468;
  return time_t(days * 86400L + hour * 3600L + minute * 60L + second);
}

inline bool setClockUtc(time_t utc) {
  timeval tv{utc, 0};
  if (settimeofday(&tv, nullptr) != 0) return false;
  clockValid = true;
  return true;
}

// NTP progress, for the Device page.
inline const char *ntpStatusText() {
  switch (sntp_get_sync_status()) {
    case SNTP_SYNC_STATUS_COMPLETED: return "synced";
    case SNTP_SYNC_STATUS_IN_PROGRESS: return "in progress";
    default: return "not started";
  }
}

// Where the clock came from, and the HTTP code of the last network sync (negative
// for a connection error). Both are shown on the Device page.
inline const char *clockSource = "none";
inline int lastSyncCode = 0;
inline bool lastDnsOk = false;  // whether the manifest host resolved on the last sync or check
constexpr const char *kManifestHost = "raw.githubusercontent.com";
constexpr time_t kMinValidTime = 1700000000;  // 2023-11-14; anything earlier means the clock is unset

inline const char *statusText(Status status) {
  switch (status) {
    case Status::NotChecked: return "Not checked yet";
    case Status::Checking: return "Checking...";
    case Status::NoWifi: return "Join a Wi-Fi network first";
    case Status::Unreachable: return "Could not reach update server";
    case Status::BadResponse: return "Update server returned an error";
    case Status::TooLarge: return "Version file too large";
    case Status::Invalid: return "Version file is invalid";
    case Status::UpToDate: return "Up to date";
    case Status::UpdateAvailable: return "Update available";
  }
  return "";
}

// Reads a "YYYY.M.D" version into three numbers. Returns false when malformed.
inline bool parseVersion(const char *text, unsigned (&parts)[3]) {
  const char *p = text;
  for (uint8_t i = 0; i < 3; ++i) {
    if (*p < '0' || *p > '9') return false;
    unsigned value = 0;
    while (*p >= '0' && *p <= '9') {
      value = value * 10 + unsigned(*p - '0');
      if (value > 99999) return false;
      ++p;
    }
    parts[i] = value;
    if (i < 2) {
      if (*p != '.') return false;
      ++p;
    }
  }
  return *p == 0;
}

// Compares two parsed versions numerically: 2026.9.1 is older than 2026.12.1.
inline int compareVersions(const unsigned (&a)[3], const unsigned (&b)[3]) {
  for (uint8_t i = 0; i < 3; ++i) {
    if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
  }
  return 0;
}

// Reads a string value for `key` from a flat JSON object. Escapes are rejected,
// and the value must fit in `size` bytes including the terminator.
inline bool jsonString(const char *body, const char *key, char *out, size_t size) {
  char pattern[40];
  snprintf(pattern, sizeof(pattern), "\"%s\"", key);
  const char *k = strstr(body, pattern);
  if (!k) return false;
  const char *p = k + strlen(pattern);
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':') ++p;
  if (*p != '"') return false;
  ++p;
  size_t n = 0;
  while (*p && *p != '"') {
    if (*p == '\\' || n + 1 >= size) return false;
    out[n++] = *p++;
  }
  if (*p != '"') return false;
  out[n] = 0;
  return true;
}

// Parses an HTTP Date header such as "Tue, 01 Dec 2026 18:14:49 GMT".
inline bool parseHttpDate(const char *text, time_t &out) {
  static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const char *comma = strchr(text, ',');
  if (!comma) return false;
  int day = 0, year = 0, hour = 0, minute = 0, second = 0;
  char mon[4] = {0};
  if (sscanf(comma + 1, " %d %3s %d %d:%d:%d", &day, mon, &year, &hour, &minute, &second) != 6) return false;
  int month = -1;
  for (int i = 0; i < 12; ++i)
    if (!strcmp(mon, months[i])) month = i;
  if (month < 0 || year < 2020 || day < 1 || day > 31) return false;
  out = utcSeconds(year, month + 1, day, hour, minute, second);
  return out > 0;
}

// Sets the clock from a HEAD request's Date header. Used when Wi-Fi joins, so the
// time is known without a GPS fix. Blocks for up to a few seconds.
inline bool syncClock(bool forceHttps = false) {
  if (!WifiLink::connected()) return false;
  IPAddress resolved;
  lastDnsOk = WiFi.hostByName(kManifestHost, resolved) == 1;
  // The certificate check needs a correct clock, and the clock starts at 1970 after
  // boot. Set it from NTP first: that is plain UDP and needs no certificate.
  // NTP runs in the background. Until it sets the clock, the HTTPS sync cannot
  // succeed, so this returns and the loop retries.
  if (time(nullptr) < kMinValidTime) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET) configTime(0, 0, "pool.ntp.org", "time.google.com");
    lastSyncCode = -2;  // waiting for NTP
    return false;
  }
  if (!clockValid) {
    clockValid = true;
    clockSource = "NTP";
  }
  // The clock is already valid. The HTTPS request below only refines it, and its TLS buffers
  // briefly use most of the internal RAM, which makes SD reads (the map) fail. Skip it unless
  // asked (the serial "sync" command).
  if (!forceHttps) {
    lastSyncCode = 0;
    return true;
  }
  WiFiClientSecure client;
  NetFetch::useBundle(client);
  client.setTimeout(kTimeoutMs / 1000);
  HTTPClient http;
  http.setTimeout(kTimeoutMs);
  if (!http.begin(client, kManifestUrl)) {
    lastSyncCode = -1;
    return false;
  }
  const char *headers[] = {"Date"};
  http.collectHeaders(headers, 1);
  const int code = http.sendRequest("HEAD");
  lastSyncCode = code;
  bool synced = false;
  if (code > 0) {
    time_t serverTime = 0;
    const String date = http.header("Date");
    if (parseHttpDate(date.c_str(), serverTime)) {
      synced = setClockUtc(serverTime);
      if (synced) clockSource = "Network";
    }
  }
  http.end();
  return synced;
}

// Fetches the manifest and records the result in `last`. Blocks for up to a few
// seconds, so call it from the main loop after the screen has been drawn.
inline void check() {
  Busy::Scope busy;
  if (!WifiLink::connected()) {
    last.status = Status::NoWifi;
    return;
  }
  IPAddress resolved;
  lastDnsOk = WiFi.hostByName(kManifestHost, resolved) == 1;
  WiFiClientSecure client;  // verified against the built-in bundle
  NetFetch::useBundle(client);
  client.setTimeout(kTimeoutMs / 1000);
  HTTPClient http;
  http.setTimeout(kTimeoutMs);
  if (!http.begin(client, kManifestUrl)) {
    last.status = Status::Unreachable;
    return;
  }
  const char *headers[] = {"Date"};
  http.collectHeaders(headers, 1);
  const int code = http.GET();
  if (code < 0) {
    last.status = Status::Unreachable;
    last.code = code;
    http.end();
    return;
  }
  if (code != 200) {
    last.status = Status::BadResponse;
    http.end();
    return;
  }
  const String date = http.header("Date");
  time_t serverTime = 0;
  if (parseHttpDate(date.c_str(), serverTime)) setClockUtc(serverTime);

  NetFetch::Scratch scratch(kMaxManifestBytes + 1);
  if (!scratch.data) {
    last.status = Status::Unreachable;
    http.end();
    return;
  }
  char *body = (char *)scratch.data;
  size_t got = 0;
  WiFiClient *stream = http.getStreamPtr();
  const int declared = http.getSize();
  const uint32_t started = millis();
  while (got <= kMaxManifestBytes && (http.connected() || stream->available()) &&
         millis() - started < kTimeoutMs) {
    if (declared >= 0 && got >= size_t(declared)) break;
    const int avail = stream->available();
    if (avail > 0) got += stream->readBytes(body + got, min<size_t>(size_t(avail), kMaxManifestBytes + 1 - got));
    else delay(5);
  }
  http.end();
  if (got > kMaxManifestBytes) {
    last.status = Status::TooLarge;
    return;
  }
  body[got] = 0;

  char project[24] = {0};
  unsigned latestParts[3] = {0}, installedParts[3] = {0};
  if (!jsonString(body, "project", project, sizeof(project)) || strcmp(project, "Libremaps") ||
      !jsonString(body, "version", last.latest, sizeof(last.latest)) ||
      !parseVersion(last.latest, latestParts) || !parseVersion(kFirmwareVersion, installedParts)) {
    last.status = Status::Invalid;
    return;
  }
  last.status = compareVersions(installedParts, latestParts) < 0 ? Status::UpdateAvailable : Status::UpToDate;
}
}
