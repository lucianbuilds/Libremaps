#pragma once
#include "Busy.h"
// Assistant app: a plain chat with a language model over Wi-Fi.
//
// Default service: Pollinations (https://text.pollinations.ai), which needs no account
// or key. Its free tier is limited to roughly one reply every 45 seconds per network and
// short conversations; the app says so when it is hit. Messages go to that service in
// plain text, so nothing private should be typed or spoken. Nothing else is sent: no
// location, no device identifier.
//
// Any OpenAI-compatible server can be used instead (Setup): a computer on the home
// network running Ollama, LM Studio or a Whisper server, or a hosted service with a key.
// The key is stored in the device's flash and is readable by anyone with the board.

#include <HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include "NetFetch.h"

namespace Chat {
constexpr int kMaxMessages = 40;
constexpr size_t kMaxText = 1400;
constexpr size_t kPromptBudget = 9000;  // characters of history sent with each request
constexpr const char *kFreeUrl = "https://text.pollinations.ai/openai";
constexpr const char *kFreeModel = "openai";
constexpr const char *kSystem =
    "You are the assistant on Libremaps, a small offline map navigator with a tiny screen. Answer briefly, in plain "
    "text without markdown or lists, in under 70 words unless asked for more.";

struct Message {
  bool user;
  char *text;
};
inline Message messages[kMaxMessages];
inline int count = 0;

struct Settings {
  char url[96];    // empty = the free service
  char model[40];
  char key[96];
  char stt[40];    // speech-to-text model on the same server
};
inline Settings settings;
inline char error[120];
inline bool pending = false;  // a request waits to run after the next redraw
inline bool busy = false;
inline uint32_t retryAt = 0;  // millis() when the free service should accept again

inline bool custom() { return settings.url[0] != 0; }

// True for a server on the home network: a private address, or a name such as "nas" or "nas.local".
inline bool localServer(const char *url) {
  const char *from = strstr(url, "://");
  from = from ? from + 3 : url;
  char host[96];
  snprintf(host, sizeof(host), "%.*s", int(strcspn(from, "/?#")), from);
  if (char *at = strrchr(host, '@')) memmove(host, at + 1, strlen(at + 1) + 1);
  host[strcspn(host, ":")] = 0;
  IPAddress ip;
  if (ip.fromString(host))
    return ip[0] == 10 || ip[0] == 127 || (ip[0] == 192 && ip[1] == 168) || (ip[0] == 172 && ip[1] >= 16 && ip[1] < 32) ||
           (ip[0] == 100 && ip[1] >= 64 && ip[1] < 128) || (ip[0] == 169 && ip[1] == 254);
  const char *dot = strrchr(host, '.');
  return host[0] && (!dot || !strcasecmp(dot, ".local") || !strcasecmp(dot, ".lan") || !strcasecmp(dot, ".home") || !strcasecmp(dot, ".internal"));
}
// http:// sends the key unencrypted. That is accepted at home (Ollama and similar have no https), not over the internet.
inline bool keyExposed() {
  if (!settings.key[0] || !strncmp(settings.url, "https", 5) || localServer(settings.url)) return false;
  snprintf(error, sizeof(error), "Not sent: use https:// so your API key stays private");
  return true;
}

inline void add(bool user, const char *text) {
  if (count == kMaxMessages) {
    free(messages[0].text);
    for (int i = 1; i < count; ++i) messages[i - 1] = messages[i];
    --count;
  }
  const size_t n = min(strlen(text), kMaxText);
  char *copy = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
  if (!copy) return;
  memcpy(copy, text, n);
  copy[n] = 0;
  messages[count++] = Message{user, copy};
}
inline void clear() {
  for (int i = 0; i < count; ++i) free(messages[i].text);
  count = 0;
  error[0] = 0;
}

inline size_t appendEscaped(char *out, size_t pos, size_t cap, const char *text) {
  for (const char *p = text; *p && pos + 8 < cap; ++p) {
    const unsigned char c = (unsigned char)*p;
    if (c == '"' || c == '\\') { out[pos++] = '\\'; out[pos++] = char(c); }
    else if (c == '\n') { out[pos++] = '\\'; out[pos++] = 'n'; }
    else if (c >= 0x20 && c < 0x7F) out[pos++] = char(c);
  }
  return pos;
}

// Reads the JSON string starting after its opening quote into out (ASCII only).
inline void unescape(const char *src, char *out, size_t cap) {
  size_t n = 0;
  while (*src && *src != '"' && n + 2 < cap) {
    if (*src != '\\') {
      const unsigned char c = (unsigned char)*src++;
      if (c >= 0x20 && c < 0x7F) out[n++] = char(c);
      continue;
    }
    ++src;
    switch (*src) {
      case 'n': case 'r': out[n++] = '\n'; ++src; break;
      case 't': out[n++] = ' '; ++src; break;
      case 'u': {
        unsigned code = 0;
        for (int i = 1; i <= 4 && src[i]; ++i) code = code * 16 + (isdigit(src[i]) ? src[i] - '0' : (tolower(src[i]) - 'a' + 10) & 15);
        src += 5;
        if (code >= 0x20 && code < 0x7F) out[n++] = char(code);
        else if (code == 0x2018 || code == 0x2019) out[n++] = '\'';
        else if (code == 0x201C || code == 0x201D) out[n++] = '"';
        else if (code == 0x2013 || code == 0x2014) out[n++] = '-';
        else if (code == 0x2026) { out[n++] = '.'; if (n + 2 < cap) { out[n++] = '.'; out[n++] = '.'; } }
        else if (code == 0xA0) out[n++] = ' ';
        break;
      }
      default: if (*src) out[n++] = *src++; break;
    }
  }
  out[n] = 0;
  // Tidy markdown the small display cannot show.
  size_t w = 0;
  for (size_t r = 0; r < n; ++r) {
    if (out[r] == '*' || out[r] == '`' || out[r] == '#') continue;
    out[w++] = out[r];
  }
  out[w] = 0;
  while (w && (out[w - 1] == ' ' || out[w - 1] == '\n')) out[--w] = 0;
}

// Sends the conversation and appends the reply. Blocks for the length of the request.
inline bool send() {
  Busy::Scope busy;
  error[0] = 0;
  if (!WifiLink::connected()) { snprintf(error, sizeof(error), "Join a Wi-Fi network first"); return false; }
  if (!custom() && retryAt && int32_t(retryAt - millis()) > 0) {
    snprintf(error, sizeof(error), "Free service is resting; try again in %lus", (unsigned long)((retryAt - millis() + 999) / 1000));
    return false;
  }
  if (custom() && keyExposed()) return false;
  const size_t cap = kPromptBudget + 1200;
  char *body = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  if (!body) { snprintf(error, sizeof(error), "Not enough memory"); return false; }
  // Newest messages first until the budget is used, then written in order.
  int first = count;
  size_t used = 0;
  while (first > 0 && used + strlen(messages[first - 1].text) < kPromptBudget) used += strlen(messages[--first].text);
  if (first == count && count) first = count - 1;
  size_t pos = 0;
  pos += snprintf(body, cap, "{\"model\":\"%s\",\"messages\":[{\"role\":\"system\",\"content\":\"", custom() ? (settings.model[0] ? settings.model : "default") : kFreeModel);
  pos = appendEscaped(body, pos, cap, kSystem);
  for (int i = first; i < count; ++i) {
    pos += snprintf(body + pos, cap - pos, "\"},{\"role\":\"%s\",\"content\":\"", messages[i].user ? "user" : "assistant");
    pos = appendEscaped(body, pos, cap, messages[i].text);
  }
  pos += snprintf(body + pos, cap - pos, "\"}]}");

  char url[140];
  if (custom()) snprintf(url, sizeof(url), "%s/chat/completions", settings.url);
  else snprintf(url, sizeof(url), "%s", kFreeUrl);
  WiFiClientSecure secure;
  WiFiClient plain;
  const bool https = !strncmp(url, "https", 5);
  if (https) { NetFetch::useBundle(secure); secure.setTimeout(45); }
  HTTPClient http;
  http.setTimeout(45000);
  const bool began = https ? http.begin(secure, url) : http.begin(plain, url);
  if (!began) { free(body); snprintf(error, sizeof(error), "Bad server address"); return false; }
  http.addHeader("Content-Type", "application/json");
  if (custom() && settings.key[0]) {
    char auth[110];
    snprintf(auth, sizeof(auth), "Bearer %s", settings.key);
    http.addHeader("Authorization", auth);
  }
  const int code = http.POST((uint8_t *)body, pos);
  free(body);
  bool ok = false;
  if (code <= 0) {
    char detail[72] = {0};
    if (https) secure.lastError(detail, sizeof(detail));
    snprintf(error, sizeof(error), "Could not reach the server (%d) %s", code, detail);
  } else {
    String reply = http.getString();
    if (reply.length() > 60000) reply = reply.substring(0, 60000);
    const char *r = reply.c_str();
    if (code == 200) {
      const char *message = strstr(r, "\"message\":");
      const char *content = message ? strstr(message, "\"content\":\"") : nullptr;
      if (content) {
        char *text = (char *)heap_caps_malloc(kMaxText + 8, MALLOC_CAP_SPIRAM);
        if (text) {
          unescape(content + 11, text, kMaxText + 8);
          if (text[0]) { add(false, text); ok = true; }
          else snprintf(error, sizeof(error), "The assistant sent an empty reply");
          free(text);
        }
      } else snprintf(error, sizeof(error), "The assistant sent no reply");
    } else if (code == 402 || code == 429) {
      const char *retry = strstr(r, "Retry after ");
      const unsigned wait = retry ? (unsigned)atoi(retry + 12) : 45;
      retryAt = millis() + wait * 1000UL;
      snprintf(error, sizeof(error), "Free limit: one reply per ~45 s. Try again in %us", wait);
    } else if (code == 413) {
      snprintf(error, sizeof(error), "Conversation too long; tap New");
    } else {
      snprintf(error, sizeof(error), "Server error %d", code);
    }
  }
  http.end();
  return ok;
}

inline void wavHeader(uint8_t *h, uint32_t samples) {
  const uint32_t bytes = samples * 2, riff = bytes + 36, rate = 16000, byteRate = 32000;
  memcpy(h, "RIFF", 4); memcpy(h + 4, &riff, 4); memcpy(h + 8, "WAVEfmt ", 8);
  const uint32_t fmtLen = 16; memcpy(h + 16, &fmtLen, 4);
  const uint16_t pcm = 1, mono = 1, align = 2, bits = 16;
  memcpy(h + 20, &pcm, 2); memcpy(h + 22, &mono, 2); memcpy(h + 24, &rate, 4); memcpy(h + 28, &byteRate, 4);
  memcpy(h + 32, &align, 2); memcpy(h + 34, &bits, 2); memcpy(h + 36, "data", 4); memcpy(h + 40, &bytes, 4);
}

// Speech to text on the custom server (POST /audio/transcriptions, as OpenAI's Whisper API).
// The free service has no speech endpoint. Returns the words, or false with `error` set.
inline bool transcribe(const int16_t *pcm, uint32_t samples, char *out, size_t cap) {
  Busy::Scope busy;
  error[0] = 0;
  out[0] = 0;
  if (!custom()) { snprintf(error, sizeof(error), "Voice needs your own server (Setup)"); return false; }
  if (!WifiLink::connected()) { snprintf(error, sizeof(error), "Join a Wi-Fi network first"); return false; }
  if (keyExposed()) return false;
  static const char *kBoundary = "----LibremapsVoice";
  char head[280];
  const int headLen = snprintf(head, sizeof(head),
      "--%s\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n%s\r\n--%s\r\nContent-Disposition: form-data; name=\"file\"; "
      "filename=\"speech.wav\"\r\nContent-Type: audio/wav\r\n\r\n", kBoundary, settings.stt[0] ? settings.stt : "whisper-1", kBoundary);
  char tail[48];
  const int tailLen = snprintf(tail, sizeof(tail), "\r\n--%s--\r\n", kBoundary);
  const size_t total = headLen + 44 + size_t(samples) * 2 + tailLen;
  uint8_t *body = (uint8_t *)heap_caps_malloc(total, MALLOC_CAP_SPIRAM);
  if (!body) { snprintf(error, sizeof(error), "Not enough memory"); return false; }
  memcpy(body, head, headLen);
  wavHeader(body + headLen, samples);
  memcpy(body + headLen + 44, pcm, size_t(samples) * 2);
  memcpy(body + headLen + 44 + size_t(samples) * 2, tail, tailLen);
  char url[140];
  snprintf(url, sizeof(url), "%s/audio/transcriptions", settings.url);
  WiFiClientSecure secure;
  WiFiClient plain;
  const bool https = !strncmp(url, "https", 5);
  if (https) { NetFetch::useBundle(secure); secure.setTimeout(60); }
  HTTPClient http;
  http.setTimeout(60000);
  const bool began = https ? http.begin(secure, url) : http.begin(plain, url);
  bool ok = false;
  if (!began) snprintf(error, sizeof(error), "Bad server address");
  else {
    char type[80];
    snprintf(type, sizeof(type), "multipart/form-data; boundary=%s", kBoundary);
    http.addHeader("Content-Type", type);
    if (settings.key[0]) { char auth[110]; snprintf(auth, sizeof(auth), "Bearer %s", settings.key); http.addHeader("Authorization", auth); }
    const int code = http.POST(body, total);
    if (code == 200) {
      const String reply = http.getString();
      const char *t = strstr(reply.c_str(), "\"text\":\"");
      if (t) { unescape(t + 8, out, cap); ok = out[0] != 0; }
      if (!ok) snprintf(error, sizeof(error), "I could not make out any words");
    } else snprintf(error, sizeof(error), code > 0 ? "Speech server error %d" : "Could not reach the speech server (%d)", code);
    http.end();
  }
  free(body);
  return ok;
}
}  // namespace Chat
