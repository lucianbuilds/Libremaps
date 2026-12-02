#pragma once
// Streams an HTTPS GET to a file on SD as the bytes arrive. The data is written
// to "<path>.part" first and renamed only when the whole body arrived intact. A
// dropped connection leaves the .part file, so most of a large download is kept.
// Certificates are checked against the built-in bundle, as in NetCheck.h.

// Uses the SD object the sketch already declares (SD or SD_MMC, by board profile).
// Do not include SD.h here: on the ES3C35P profile SD is an alias for SD_MMC.
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <string.h>
#include "WifiLink.h"

// The core's built-in Mozilla certificate bundle. A secure client with no
// certificate set refuses to connect, so every verified client must call useBundle().
extern const uint8_t x509_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t x509_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

namespace NetFetch {
inline void useBundle(WiFiClientSecure &client) {
  client.setCACertBundle(x509_crt_bundle_start, size_t(x509_crt_bundle_end - x509_crt_bundle_start));
}

constexpr uint32_t kIdleTimeoutMs = 10000;  // gives up when no bytes arrive for this long

enum class Result : uint8_t { Ok, NoWifi, NoSd, Unreachable, BadResponse, TooLarge, Interrupted, OutOfMemory };

// Heap scratch space. The loop task has a small stack (about 8 KB), and a TLS
// connection plus a multi-KB buffer on it overflowed and restarted the board.
struct Scratch {
  uint8_t *data;
  explicit Scratch(size_t size) : data((uint8_t *)malloc(size)) {}
  ~Scratch() { free(data); }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;
};

struct Outcome {
  Result result = Result::Ok;
  int code = 0;      // HTTP status, or a negative connection error
  size_t bytes = 0;  // bytes written to the file
};

inline const char *resultText(Result result) {
  switch (result) {
    case Result::Ok: return "saved";
    case Result::NoWifi: return "join a Wi-Fi network first";
    case Result::NoSd: return "SD card not ready";
    case Result::Unreachable: return "could not reach the server";
    case Result::BadResponse: return "server returned an error";
    case Result::TooLarge: return "download larger than the limit";
    case Result::Interrupted: return "connection dropped; partial file kept";
    case Result::OutOfMemory: return "not enough memory";
  }
  return "";
}

// Ensures a directory exists on SD. Only one level is needed for the app's folders.
inline void ensureDirectory(const char *dir) {
  if (!SD.exists(dir)) SD.mkdir(dir);
}

// Receives the response body and writes it to the file. HTTPClient::writeToStream
// decodes chunked transfer encoding, which a raw read of the socket would not
// (chunk sizes ended up inside the file and made complete downloads look cut off).
class FileSink : public Stream {
 public:
  FileSink(File &file, size_t limit) : file_(file), limit_(limit) {}
  size_t write(const uint8_t *data, size_t length) override {
    if (total + length > limit_) {
      over = true;
      return 0;
    }
    const size_t written = file_.write(data, length);
    total += written;
    for (size_t i = length; i-- > 0;) {
      if (data[i] != ' ' && data[i] != '\n' && data[i] != '\r' && data[i] != '\t') {
        lastSignificant = data[i];
        break;
      }
    }
    return written;
  }
  size_t write(uint8_t byte) override { return write(&byte, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  size_t total = 0;
  uint8_t lastSignificant = 0;
  bool over = false;

 private:
  File &file_;
  size_t limit_;
};

// Downloads `url` into `path`. The response is checked as JSON: a complete body
// ends with '}' or ']', so a cut-off response is recognised as interrupted.
inline Outcome download(const char *url, const char *path, size_t maxBytes, bool sdReady,
                        const char *userAgent = nullptr) {
  Outcome out;
  if (!WifiLink::connected()) {
    out.result = Result::NoWifi;
    return out;
  }
  if (!sdReady) {
    out.result = Result::NoSd;
    return out;
  }
  char dir[48] = {0};
  const char *slash = strrchr(path, '/');
  if (slash && slash != path) {
    const size_t n = size_t(slash - path);
    if (n < sizeof(dir)) {
      memcpy(dir, path, n);
      ensureDirectory(dir);
    }
  }
  char partPath[80];
  snprintf(partPath, sizeof(partPath), "%s.part", path);

  WiFiClientSecure client;
  useBundle(client);
  client.setTimeout(kIdleTimeoutMs / 1000);
  HTTPClient http;
  http.setTimeout(kIdleTimeoutMs);
  if (userAgent) http.setUserAgent(userAgent);
  if (!http.begin(client, url)) {
    out.result = Result::Unreachable;
    return out;
  }
  out.code = http.GET();
  if (out.code < 0) {
    out.result = Result::Unreachable;
    http.end();
    return out;
  }
  if (out.code != 200) {
    out.result = Result::BadResponse;
    http.end();
    return out;
  }
  File file = SD.open(partPath, FILE_WRITE);
  if (!file) {
    out.result = Result::NoSd;
    http.end();
    return out;
  }
  FileSink sink(file, maxBytes);
  const int streamed = http.writeToStream(&sink);
  file.close();
  http.end();
  out.bytes = sink.total;
  if (sink.over) out.result = Result::TooLarge;
  else if (streamed < 0 || (sink.lastSignificant != '}' && sink.lastSignificant != ']')) out.result = Result::Interrupted;
  if (out.result == Result::Ok) {
    SD.remove(path);
    SD.rename(partPath, path);
  }
  return out;
}
}
