#pragma once
// Line-based debug console on the USB serial port (115200 baud, newline ended).
// It exists so network faults can be diagnosed from a computer: it runs the same
// steps the app does (DNS, TCP, TLS, HTTPS, NTP) and prints what each one returned.
// It only responds to typed commands, sends nothing on its own, and is read by
// whoever is plugged into the USB port. Type "help" for the list.

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_sntp.h>
#include <esp_heap_caps.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include "WifiLink.h"
#include "NetCheck.h"
#include "NetFetch.h"
#include "WeatherSync.h"

namespace SerialDebug {
inline bool (*extra)(char *command) = nullptr;  // the sketch adds app-specific commands
inline char line[160];
inline size_t length = 0;
inline const char *firstArg(const char *text) {  // text after the first space
  const char *space = strchr(text, ' ');
  while (space && *space == ' ') ++space;
  return space ? space : "";
}

inline const char *wifiStatusName(wl_status_t s) {
  switch (s) {
    case WL_NO_SHIELD: return "no radio";
    case WL_IDLE_STATUS: return "idle";
    case WL_NO_SSID_AVAIL: return "ssid not found";
    case WL_SCAN_COMPLETED: return "scan done";
    case WL_CONNECTED: return "connected";
    case WL_CONNECT_FAILED: return "connect failed";
    case WL_CONNECTION_LOST: return "connection lost";
    case WL_DISCONNECTED: return "disconnected";
  }
  return "?";
}

inline void printTime() {
  const time_t now = time(nullptr);
  struct tm utc;
  gmtime_r(&now, &utc);
  Serial.printf("[DBG] time %04d-%02d-%02d %02d:%02d:%02d UTC (epoch %ld, valid=%d, source=%s, ntp=%s)\n",
                utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec,
                (long)now, NetCheck::clockValid ? 1 : 0, NetCheck::clockSource, NetCheck::ntpStatusText());
}

inline void printStatus() {
  Serial.printf("[DBG] wifi enabled=%d status=%s(%d) ssid=\"%s\" rssi=%d channel=%d\n", WifiLink::state.enabled ? 1 : 0,
                wifiStatusName(WiFi.status()), (int)WiFi.status(), WiFi.SSID().c_str(), WiFi.RSSI(), WiFi.channel());
  Serial.printf("[DBG] ip=%s gw=%s mask=%s dns1=%s dns2=%s\n", WiFi.localIP().toString().c_str(),
                WiFi.gatewayIP().toString().c_str(), WiFi.subnetMask().toString().c_str(),
                WiFi.dnsIP(0).toString().c_str(), WiFi.dnsIP(1).toString().c_str());
  Serial.printf("[DBG] last disconnect reason=%u, last sync code=%d, last check code=%d\n",
                (unsigned)WifiLink::lastDisconnectReason, NetCheck::lastSyncCode, NetCheck::last.code);
  printTime();
  Serial.printf("[DBG] heap free=%u largest=%u psram free=%u uptime=%lus\n", (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned)ESP.getFreePsram(),
                (unsigned long)(millis() / 1000));
}

inline void doScan() {
  Serial.println("[DBG] scanning...");
  const int n = WiFi.scanNetworks();
  for (int i = 0; i < n; ++i)
    Serial.printf("[DBG]  %2d  %-32s rssi=%d ch=%d auth=%d\n", i, WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i),
                  (int)WiFi.encryptionType(i));
  WiFi.scanDelete();
  Serial.printf("[DBG] %d networks\n", n);
}

inline void doDns(const char *host) {
  IPAddress ip;
  const uint32_t t0 = millis();
  const int ok = WiFi.hostByName(host, ip);
  Serial.printf("[DBG] dns %s -> %s (%s, %lu ms)\n", host, ip.toString().c_str(), ok == 1 ? "ok" : "FAILED",
                (unsigned long)(millis() - t0));
}

inline void doTcp(const char *host, uint16_t port) {
  WiFiClient client;
  const uint32_t t0 = millis();
  const int ok = client.connect(host, port, 8000);
  Serial.printf("[DBG] tcp %s:%u -> %s (%lu ms)\n", host, (unsigned)port, ok ? "connected" : "FAILED",
                (unsigned long)(millis() - t0));
  client.stop();
}

// TLS handshake only. insecure=true skips certificate checks, which separates
// "cannot connect" from "certificate rejected (often a wrong clock)".
inline void doTls(const char *host, bool insecure) {
  WiFiClientSecure client;
  if (insecure) client.setInsecure();
  else NetFetch::useBundle(client);
  client.setTimeout(8);
  const uint32_t t0 = millis();
  const int ok = client.connect(host, 443);
  char err[100] = {0};
  const int code = client.lastError(err, sizeof(err));
  Serial.printf("[DBG] tls %s (%s) -> %s (%lu ms) lastError=%d \"%s\"\n", host,
                insecure ? "no certificate check" : "verified", ok ? "ok" : "FAILED", (unsigned long)(millis() - t0),
                code, err);
  client.stop();
}

inline void doHttps(const char *url, bool insecure) {
  WiFiClientSecure client;
  if (insecure) client.setInsecure();
  else NetFetch::useBundle(client);
  client.setTimeout(10);
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, url)) {
    Serial.println("[DBG] https begin failed");
    return;
  }
  const uint32_t t0 = millis();
  const int code = http.GET();
  char err[100] = {0};
  client.lastError(err, sizeof(err));
  Serial.printf("[DBG] https GET -> %d %s (%lu ms) tls=\"%s\" bytes=%d\n", code, HTTPClient::errorToString(code).c_str(),
                (unsigned long)(millis() - t0), err, http.getSize());
  http.end();
}

inline void doNtp() {
  Serial.println("[DBG] ntp: starting, waiting up to 15 s");
  sntp_restart();
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  const uint32_t t0 = millis();
  while (time(nullptr) < NetCheck::kMinValidTime && millis() - t0 < 15000) {
    delay(250);
  }
  printTime();
  if (time(nullptr) >= NetCheck::kMinValidTime) {
    NetCheck::clockValid = true;
    NetCheck::clockSource = "NTP";
  } else {
    Serial.println("[DBG] ntp: no reply (UDP port 123 may be blocked)");
  }
}

inline void doSyncClock() {
  const bool ok = NetCheck::syncClock(true);
  Serial.printf("[DBG] syncClock -> %d (code %d)\n", ok ? 1 : 0, NetCheck::lastSyncCode);
  printTime();
}

inline void help() {
  Serial.println("[DBG] commands:");
  Serial.println("[DBG]  status               wifi, ip, dns, time, heap");
  Serial.println("[DBG]  scan                 list nearby networks");
  Serial.println("[DBG]  saved                list saved network names");
  Serial.println("[DBG]  join <n>             connect to saved network n");
  Serial.println("[DBG]  dns <host>           resolve a name");
  Serial.println("[DBG]  tcp <host> <port>    plain TCP connect");
  Serial.println("[DBG]  tls <host>           TLS handshake, certificate checked");
  Serial.println("[DBG]  tlsi <host>          TLS handshake, certificate NOT checked");
  Serial.println("[DBG]  https <url>          GET with certificate check");
  Serial.println("[DBG]  httpsi <url>         GET without certificate check");
  Serial.println("[DBG]  http <url>           plain HTTP GET");
  Serial.println("[DBG]  ntp                  run NTP and wait");
  Serial.println("[DBG]  time                 show the clock");
  Serial.println("[DBG]  sync                 run the app's clock sync");
  Serial.println("[DBG]  all                  dns+tcp+tls+https checks in one go");
  Serial.println("[DBG]  reboot");
}

inline void doAll() {
  printStatus();
  doDns("raw.githubusercontent.com");
  doTcp("1.1.1.1", 443);
  doTcp("raw.githubusercontent.com", 443);
  doTls("raw.githubusercontent.com", true);
  doTls("raw.githubusercontent.com", false);
  doHttps("https://raw.githubusercontent.com/lucianbuilds/Libremaps/main/version.json", true);
  doHttps("https://raw.githubusercontent.com/lucianbuilds/Libremaps/main/version.json", false);
  doNtp();
  doHttps("https://raw.githubusercontent.com/lucianbuilds/Libremaps/main/version.json", false);
  Serial.println("[DBG] all done");
}

inline void run(char *command, Preferences &prefs) {
  (void)prefs;
  while (*command == ' ') ++command;
  if (!*command) return;
  const char *arg = firstArg(command);
  if (!strncmp(command, "help", 4)) help();
  else if (!strncmp(command, "status", 6)) printStatus();
  else if (!strncmp(command, "scan", 4)) doScan();
  else if (!strncmp(command, "saved", 5)) {
    for (uint8_t i = 0; i < WifiLink::state.savedCount; ++i) Serial.printf("[DBG]  %u  %s\n", i, WifiLink::state.saved[i].ssid);
    Serial.printf("[DBG] %u saved\n", WifiLink::state.savedCount);
  } else if (!strncmp(command, "join", 4)) {
    const uint8_t n = (uint8_t)atoi(arg);
    if (n >= WifiLink::state.savedCount) Serial.println("[DBG] no such saved network");
    else {
      if (!WifiLink::state.enabled) WifiLink::setEnabled(true);
      WifiLink::connect(WifiLink::state.saved[n].ssid, WifiLink::state.saved[n].password);
      Serial.printf("[DBG] joining \"%s\"; use status\n", WifiLink::state.saved[n].ssid);
    }
  } else if (!strncmp(command, "dns", 3)) doDns(arg);
  else if (!strncmp(command, "tcp", 3)) {
    char host[80];
    snprintf(host, sizeof(host), "%s", arg);
    char *space = strchr(host, ' ');
    unsigned port = 443;
    if (space) {
      *space = 0;
      port = (unsigned)atoi(space + 1);
    }
    doTcp(host, (uint16_t)port);
  } else if (!strncmp(command, "tlsi", 4)) doTls(arg, true);
  else if (!strncmp(command, "tls", 3)) doTls(arg, false);
  else if (!strncmp(command, "httpsi", 6)) doHttps(arg, true);
  else if (!strncmp(command, "https", 5)) doHttps(arg, false);
  else if (!strncmp(command, "http", 4)) {
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(10000);
    if (http.begin(client, arg)) {
      const uint32_t t0 = millis();
      const int code = http.GET();
      Serial.printf("[DBG] http GET -> %d %s (%lu ms) bytes=%d\n", code, HTTPClient::errorToString(code).c_str(),
                    (unsigned long)(millis() - t0), http.getSize());
      http.end();
    }
  } else if (!strncmp(command, "weather", 7)) {
    const NetFetch::Outcome o = WeatherSync::downloadForecast(40.0, -100.0, true);
    Serial.printf("[DBG] weather -> %s code=%d bytes=%u source=%s\n", NetFetch::resultText(o.result), o.code,
                  (unsigned)o.bytes, WeatherSync::lastSource);
  } else if (!strncmp(command, "zone", 4)) {
    int minutes = 0;
    const bool ok = WeatherSync::fetchUtcOffset(40.7, -74.0, minutes);
    Serial.printf("[DBG] zone (New York) -> %d, offset %d min\n", ok ? 1 : 0, minutes);
  } else if (!strncmp(command, "ntp", 3)) doNtp();
  else if (!strncmp(command, "time", 4)) printTime();
  else if (!strncmp(command, "sync", 4)) doSyncClock();
  else if (!strncmp(command, "all", 3)) doAll();
  else if (!strncmp(command, "reboot", 6)) {
    Serial.println("[DBG] rebooting");
    delay(100);
    ESP.restart();
  } else if (!(extra && extra(command))) Serial.println("[DBG] unknown command; type help");
}

// Logs every Wi-Fi driver event, so a failing join shows its reason on the console.
inline void begin() {
  static bool started = false;
  if (started) return;
  started = true;
  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
      Serial.printf("[WIFI] disconnected reason=%u\n", (unsigned)info.wifi_sta_disconnected.reason);
    else if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) Serial.println("[WIFI] associated");
    else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
      Serial.printf("[WIFI] got ip %s\n", IPAddress(info.got_ip.ip_info.ip.addr).toString().c_str());
    else if (event == ARDUINO_EVENT_WIFI_STA_LOST_IP) Serial.println("[WIFI] lost ip");
  });
  Serial.println("[DBG] console ready; type help");
}

// Call from loop(). Reads available bytes and runs a command at each newline.
inline void poll(Preferences &prefs) {
  while (Serial.available()) {
    const int c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (length) {
        line[length] = 0;
        length = 0;
        run(line, prefs);
      }
    } else if (length + 1 < sizeof(line)) {
      line[length++] = char(c);
    }
  }
}
}  // namespace SerialDebug
