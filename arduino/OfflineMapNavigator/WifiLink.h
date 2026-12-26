#pragma once
// Station Wi-Fi for Settings → Wi-Fi. The radio is off at boot and starts only
// when the user turns it on (or when "Turn on at boot" is set). Saved networks
// and their passwords are kept in NVS flash, so a password is readable by
// anyone with physical access to the flash.

#include <WiFi.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <string.h>

namespace WifiLink {
constexpr uint8_t kMaxSaved = 4;
constexpr uint8_t kMaxScanned = 16;
constexpr uint32_t kConnectTimeoutMs = 15000;

struct Network {
  char ssid[33];
  char password[65];
};
struct Scanned {
  char ssid[33];
  int16_t rssi;
  bool secured;
  wifi_auth_mode_t auth;
  uint8_t channel;
};

// Why the last connection attempt failed. None means no failure waits to be shown.
enum class Failure : uint8_t { None, WrongPassword, NotFound, Security, Timeout, Other };

struct State {
  bool enabled = false;
  bool scanning = false;
  bool connecting = false;
  uint32_t connectStartedAt = 0;
  char pendingSsid[33] = {0};
  char pendingPassword[65] = {0};
  Network saved[kMaxSaved] = {};
  uint8_t savedCount = 0;
  Scanned scanned[kMaxScanned] = {};
  uint8_t scannedCount = 0;
  Failure failure = Failure::None;
  uint8_t failureReason = 0;  // ESP-IDF disconnect reason, for the "Other" message
  bool retried = false;       // the one automatic retry after an authentication timeout was used
  // Auto connect: when no network is joined, join the strongest saved one that is in range.
  bool autoConnect = true;
  uint32_t timeoutMs = kConnectTimeoutMs;  // how long one attempt may take
  bool autoAttempt = false;                // the current attempt was started by auto connect
  bool autoJoined = false;                 // an auto connect succeeded; the UI shows it once
  bool suppressAuto = false;               // the user disconnected on purpose: stay off until they join
  char autoBlockSsid[33] = {0};            // a network that just failed an auto attempt
  uint32_t autoBlockUntil = 0;
  uint32_t nextAutoScan = 0;
  uint32_t beganAt = 0;                    // start of the whole attempt, including the one retry
};
inline State state;

// Last station disconnect reason reported by the driver, 0 when none. Written
// from the Wi-Fi event task and read in poll().
inline volatile uint8_t lastDisconnectReason = 0;

inline bool connected() { return WiFi.status() == WL_CONNECTED; }

// Signal bars for the top bar: 0 when not connected, otherwise 1 to 3.
inline uint8_t bars() {
  if (!connected()) return 0;
  const int rssi = WiFi.RSSI();
  return rssi >= -60 ? 3 : rssi >= -75 ? 2 : 1;
}

inline const Network *savedFor(const char *ssid) {
  for (uint8_t i = 0; i < state.savedCount; ++i)
    if (!strcmp(state.saved[i].ssid, ssid)) return &state.saved[i];
  return nullptr;
}

inline void loadSaved(Preferences &prefs) {
  const uint8_t count = prefs.getUChar("wifiCount", 0);
  state.savedCount = count < kMaxSaved ? count : kMaxSaved;
  for (uint8_t i = 0; i < state.savedCount; ++i) {
    char key[12];
    snprintf(key, sizeof(key), "wifi%us", i);
    prefs.getString(key, state.saved[i].ssid, sizeof(state.saved[i].ssid));
    snprintf(key, sizeof(key), "wifi%up", i);
    prefs.getString(key, state.saved[i].password, sizeof(state.saved[i].password));
  }
}

inline void persistSaved(Preferences &prefs) {
  prefs.putUChar("wifiCount", state.savedCount);
  for (uint8_t i = 0; i < state.savedCount; ++i) {
    char key[12];
    snprintf(key, sizeof(key), "wifi%us", i);
    prefs.putString(key, state.saved[i].ssid);
    snprintf(key, sizeof(key), "wifi%up", i);
    prefs.putString(key, state.saved[i].password);
  }
}

// Most recent network first. A successful connection moves it to the front.
inline void rememberNetwork(const char *ssid, const char *password, Preferences &prefs) {
  uint8_t at = state.savedCount < kMaxSaved ? state.savedCount : kMaxSaved - 1;
  for (uint8_t i = 0; i < state.savedCount; ++i)
    if (!strcmp(state.saved[i].ssid, ssid)) { at = i; break; }
  for (uint8_t i = at; i > 0; --i) state.saved[i] = state.saved[i - 1];
  snprintf(state.saved[0].ssid, sizeof(state.saved[0].ssid), "%s", ssid);
  snprintf(state.saved[0].password, sizeof(state.saved[0].password), "%s", password);
  if (state.savedCount < kMaxSaved && at == state.savedCount) ++state.savedCount;
  persistSaved(prefs);
}

// Removes a saved network and its password from flash.
inline void forget(const char *ssid, Preferences &prefs) {
  for (uint8_t i = 0; i < state.savedCount; ++i) {
    if (strcmp(state.saved[i].ssid, ssid)) continue;
    for (uint8_t j = i; j + 1 < state.savedCount; ++j) state.saved[j] = state.saved[j + 1];
    --state.savedCount;
    persistSaved(prefs);
    return;
  }
}

inline void setEnabled(bool on) {
  if (on) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    static bool listening = false;
    if (!listening) {
      listening = true;
      WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        lastDisconnectReason = info.wifi_sta_disconnected.reason;
      }, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    }
    state.enabled = true;
    state.suppressAuto = false;
    state.nextAutoScan = 0;
    return;
  }
  state.enabled = false;
  state.scanning = false;
  state.connecting = false;
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  esp_wifi_stop();
}

inline void startScan() {
  if (!state.enabled) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
  state.scanning = true;
}

inline void connect(const char *ssid, const char *password, bool automatic = false) {
  if (!state.enabled) return;
  state.autoAttempt = automatic;
  if (!automatic) state.suppressAuto = false;
  snprintf(state.pendingSsid, sizeof(state.pendingSsid), "%s", ssid);
  snprintf(state.pendingPassword, sizeof(state.pendingPassword), "%s", password);
  state.failure = Failure::None;
  state.retried = false;
  // Switching networks: end the current association first and let its disconnect
  // event arrive, so that event is not mistaken for this attempt failing.
  if (WiFi.status() == WL_CONNECTED || state.connecting) {
    WiFi.disconnect(false, false);
    const uint32_t waited = millis();
    while (WiFi.status() == WL_CONNECTED && millis() - waited < 1500) delay(20);
    delay(150);
  }
  lastDisconnectReason = 0;
  // The driver rejects networks below its minimum security (default WPA2). Lower it
  // only for the legacy mode this network advertises, so older WEP/WPA networks can
  // be joined when the user asks. Other networks keep the WPA2 minimum.
  wifi_auth_mode_t auth = WIFI_AUTH_WPA2_PSK;
  for (uint8_t i = 0; i < state.scannedCount; ++i)
    if (!strcmp(state.scanned[i].ssid, ssid)) { auth = state.scanned[i].auth; break; }
  const bool legacy = auth == WIFI_AUTH_WEP || auth == WIFI_AUTH_WPA_PSK || auth == WIFI_AUTH_WPA_WPA2_PSK;
  WiFi.setMinSecurity(legacy ? auth : WIFI_AUTH_WPA2_PSK);
  WiFi.begin(ssid, password);
  state.connecting = true;
  state.connectStartedAt = state.beganAt = millis();
}

// Lets the user leave the current network without auto connect pulling them back.
inline void disconnectByUser() {
  state.suppressAuto = true;
  state.connecting = false;
  WiFi.disconnect(false, true);
}

// Starts joining the best saved network from the latest scan. Returns true when it began.
inline bool autoJoinFromScan() {
  for (uint8_t i = 0; i < state.scannedCount; ++i) {  // already sorted: saved first, strongest first
    const Scanned &s = state.scanned[i];
    const Network *n = savedFor(s.ssid);
    if (!n) continue;
    if (state.autoBlockSsid[0] && !strcmp(s.ssid, state.autoBlockSsid) && (int32_t)(state.autoBlockUntil - millis()) > 0) continue;
    connect(s.ssid, n->password, true);
    return true;
  }
  return false;
}

// Maps a driver disconnect reason to the cause the user can act on. A password
// was sent, so an authentication failure means the password was rejected.
inline Failure classify(uint8_t reason, bool sentPassword) {
  switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
      return Failure::NotFound;
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
      return Failure::Security;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
      return sentPassword ? Failure::WrongPassword : Failure::Other;
    case WIFI_REASON_BEACON_TIMEOUT:
      return Failure::Timeout;
    default:
      return Failure::Other;
  }
}

// Sort order for the scan list: the joined network, then saved networks, then
// everything else. Within each group the strongest signal comes first.
inline uint8_t tierOf(const char *ssid, const char *joined) {
  if (joined[0] && !strcmp(ssid, joined)) return 0;
  if (savedFor(ssid)) return 1;
  return 2;
}
inline void pinKnown() {
  char joined[33] = {0};
  if (connected()) snprintf(joined, sizeof(joined), "%s", WiFi.SSID().c_str());
  for (uint8_t i = 1; i < state.scannedCount; ++i) {
    const Scanned key = state.scanned[i];
    const uint8_t keyTier = tierOf(key.ssid, joined);
    uint8_t j = i;
    while (j > 0) {
      const Scanned prev = state.scanned[j - 1];
      const uint8_t prevTier = tierOf(prev.ssid, joined);
      if (prevTier < keyTier || (prevTier == keyTier && prev.rssi >= key.rssi)) break;
      state.scanned[j] = prev;
      --j;
    }
    state.scanned[j] = key;
  }
}

// Returns true when a scan or connection finished, so the caller can redraw.
// A failed attempt sets state.failure, which the UI turns into an alert.
inline void blockAuto() {
  snprintf(state.autoBlockSsid, sizeof(state.autoBlockSsid), "%s", state.pendingSsid);
  state.autoBlockUntil = millis() + 60000UL;
}

inline bool poll(Preferences &prefs) {
  bool changed = false;
  bool scanJustFinished = false;
  if (state.scanning) {
    const int found = WiFi.scanComplete();
    if (found >= 0 || found == WIFI_SCAN_FAILED) {
      state.scannedCount = 0;
      for (int i = 0; i < found && state.scannedCount < kMaxScanned; ++i) {
        Scanned &s = state.scanned[state.scannedCount];
        const String ssid = WiFi.SSID(i);
        if (!ssid.length()) continue;
        snprintf(s.ssid, sizeof(s.ssid), "%s", ssid.c_str());
        s.rssi = WiFi.RSSI(i);
        s.auth = WiFi.encryptionType(i);
        s.channel = uint8_t(WiFi.channel(i));
        s.secured = s.auth != WIFI_AUTH_OPEN;
        ++state.scannedCount;
      }
      WiFi.scanDelete();
      state.scanning = false;
      pinKnown();
      scanJustFinished = true;
      changed = true;
    }
  }
  if (state.connecting) {
    uint8_t reason = lastDisconnectReason;
    // Reasons 3, 8 and 36 mean this device left the previous network (a normal part of
    // switching), not that the new one refused it.
    if (reason == WIFI_REASON_AUTH_LEAVE || reason == WIFI_REASON_ASSOC_LEAVE || reason == WIFI_REASON_STA_LEAVING) {
      lastDisconnectReason = 0;
      reason = 0;
    }
    if (connected()) {
      state.connecting = false;
      rememberNetwork(state.pendingSsid, state.pendingPassword, prefs);
      pinKnown();
      if (state.autoAttempt) state.autoJoined = true;
      state.autoAttempt = false;
      changed = true;
    } else if (reason == WIFI_REASON_AUTH_EXPIRE && !state.retried) {
      // The first attempt after boot often times out at authentication although the password is right.
      state.retried = true;
      lastDisconnectReason = 0;
      state.connectStartedAt = millis();
      WiFi.disconnect(false, false);
      delay(150);
      lastDisconnectReason = 0;
      WiFi.begin(state.pendingSsid, state.pendingPassword);
    } else if (reason != 0) {
      // The driver gave up on this attempt. Stop its automatic retries and report why.
      state.connecting = false;
      WiFi.disconnect(false, false);
      state.failureReason = reason;
      if (state.autoAttempt) blockAuto();
      else state.failure = classify(reason, state.pendingPassword[0] != 0);
      state.autoAttempt = false;
      changed = true;
    } else if (uint32_t(millis() - state.connectStartedAt) >= state.timeoutMs || uint32_t(millis() - state.beganAt) >= state.timeoutMs * 2) {
      state.connecting = false;
      WiFi.disconnect(false, false);
      if (state.autoAttempt) blockAuto();
      else state.failure = Failure::Timeout;
      state.autoAttempt = false;
      changed = true;
    }
  }
  // Auto connect: look for saved networks every 20 s while nothing is joined, and join one.
  if (state.enabled && state.autoConnect && !state.suppressAuto && !connected() && !state.connecting) {
    if (!state.scanning && (int32_t)(millis() - state.nextAutoScan) >= 0) {
      state.nextAutoScan = millis() + 20000UL;
      startScan();
    }
    if (scanJustFinished && state.savedCount) {
      if (autoJoinFromScan()) changed = true;
    }
  }
  return changed;
}
}
