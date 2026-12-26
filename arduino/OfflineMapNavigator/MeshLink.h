#pragma once
// Meshtastic client API (ToRadio / FromRadio) for the separate XIAO radio node.
// Field numbers are taken from the generated protobuf headers of Meshtastic
// firmware 2.7.26.54e0d8d (xiao_gateway/.build/source/.../mesh/generated).
#include <Arduino.h>
#include <stdint.h>
#include <string.h>

namespace mesh {

constexpr uint32_t kBroadcast = 0xffffffffUL;
constexpr uint8_t kChannels = 8, kNodes = 200, kMessages = 80;
constexpr size_t kMaxText = 228;

enum class Link : uint8_t { Off, Syncing, Ready, NoRadio };
// Relayed: another node repeated a private message, but the destination has not acknowledged it.
enum class State : uint8_t { Received, Sending, Sent, Acked, Failed, Unconfirmed, Relayed };
enum class Role : uint8_t { Disabled = 0, Primary = 1, Secondary = 2 };

struct Channel {
  bool known = false;
  uint8_t role = 0;
  char name[24] = {};
  uint8_t psk[32] = {};
  uint8_t pskLen = 0;
  uint8_t positionPrecision = 0;  // 0 = position never sent on this channel
};

struct Node {
  uint32_t id = 0, lastHeard = 0 /* epoch */, heardMillis = 0, positionTime = 0;
  char name[40] = {}, shortName[8] = {};
  float snr = 0, voltage = 0;
  bool hasSnr = false, hasPosition = false, favorite = false, ignored = false, publicKey = false;
  int8_t hops = -1;
  uint8_t battery = 255;  // 255 = unknown, above 100 = external power
  uint8_t hwModel = 0;
  int32_t latE7 = 0, lonE7 = 0;
};

struct Message {
  uint32_t uid = 0, id = 0, from = 0, to = 0, epoch = 0, at = 0 /* millis; 0 = from history */;
  uint8_t channel = 0, reason = 0;
  bool outgoing = false, unread = false;
  State state = State::Received;
  char text[kMaxText + 1] = {};
};

struct Radio {
  bool loraKnown = false, deviceKnown = false, usePreset = true, txEnabled = true;
  bool btKnown = false, btEnabled = false;
  uint8_t region = 0, preset = 0, hopLimit = 3, role = 0;
  int8_t txPower = 0;
  uint16_t slot = 0;  // LoRa frequency slot, 0 = derived from the primary channel name
};

// ---- protobuf wire helpers (bounded, no allocation) ----
struct Field { uint32_t number = 0; uint8_t wire = 0; uint64_t value = 0; const uint8_t *data = nullptr; size_t size = 0; };

class Reader {
 public:
  Reader(const uint8_t *p, size_t n) : p_(p), n_(n) {}
  bool next(Field &f) {
    f = Field{};
    if (!ok_ || pos_ >= n_) return false;
    uint64_t tag;
    if (!varint(tag)) return false;
    f.number = uint32_t(tag >> 3);
    f.wire = uint8_t(tag & 7);
    if (!f.number) { ok_ = false; return false; }
    if (f.wire == 0) {
      if (!varint(f.value)) return false;
    } else if (f.wire == 5 || f.wire == 1) {
      const size_t k = f.wire == 5 ? 4 : 8;
      if (n_ - pos_ < k) { ok_ = false; return false; }
      for (size_t i = 0; i < k; ++i) f.value |= uint64_t(p_[pos_++]) << (8 * i);
    } else if (f.wire == 2) {
      uint64_t len;
      if (!varint(len) || len > n_ - pos_) { ok_ = false; return false; }
      f.data = p_ + pos_;
      f.size = size_t(len);
      pos_ += f.size;
    } else {
      ok_ = false;
      return false;
    }
    return true;
  }
  size_t offset() const { return pos_; }
  bool good() const { return ok_ && pos_ == n_; }

 private:
  bool varint(uint64_t &v) {
    v = 0;
    for (uint8_t i = 0; i < 10; ++i) {
      if (pos_ >= n_) { ok_ = false; return false; }
      const uint8_t b = p_[pos_++];
      v |= uint64_t(b & 0x7f) << (7 * i);
      if (!(b & 0x80)) return true;
    }
    ok_ = false;
    return false;
  }
  const uint8_t *p_;
  size_t n_, pos_ = 0;
  bool ok_ = true;
};

class Writer {
 public:
  Writer(uint8_t *d, size_t cap) : d_(d), cap_(cap) {}
  bool putUint(uint32_t f, uint64_t v) { return tag(f, 0) && varint(v); }
  bool putBool(uint32_t f, bool v) { return putUint(f, v ? 1 : 0); }
  bool putFixed32(uint32_t f, uint32_t v) {
    if (!tag(f, 5)) return false;
    for (int i = 0; i < 4; ++i) if (!put(uint8_t(v >> (8 * i)))) return false;
    return true;
  }
  bool putBytes(uint32_t f, const void *p, size_t n) {
    if (!tag(f, 2) || !varint(n)) return false;
    return raw(p, n);
  }
  bool raw(const void *p, size_t n) {
    if (!ok_ || n > cap_ - used_) { ok_ = false; return false; }
    if (n) memcpy(d_ + used_, p, n);
    used_ += n;
    return true;
  }
  bool ok() const { return ok_; }
  size_t size() const { return ok_ ? used_ : 0; }

 private:
  bool tag(uint32_t f, uint8_t wire) { return varint((uint64_t(f) << 3) | wire); }
  bool varint(uint64_t v) {
    do {
      uint8_t b = v & 0x7f;
      v >>= 7;
      if (v) b |= 0x80;
      if (!put(b)) return false;
    } while (v);
    return true;
  }
  bool put(uint8_t b) {
    if (!ok_ || used_ >= cap_) { ok_ = false; return false; }
    d_[used_++] = b;
    return true;
  }
  uint8_t *d_;
  size_t cap_, used_ = 0;
  bool ok_ = true;
};

// Keeps UTF-8 intact and replaces control bytes and invalid sequences with '?'.
inline size_t cleanText(const uint8_t *data, size_t length, char *out, size_t capacity) {
  if (!capacity) return 0;
  size_t i = 0, used = 0;
  while (i < length && used + 1 < capacity) {
    const uint8_t b = data[i];
    size_t n = 1;
    bool valid = true;
    if (b >= 0xc2 && b <= 0xdf) n = 2;
    else if (b >= 0xe0 && b <= 0xef) n = 3;
    else if (b >= 0xf0 && b <= 0xf4) n = 4;
    else if (b >= 0x80) valid = false;
    if (n > length - i) valid = false;
    if (valid && n > 1)
      for (size_t j = 1; j < n; ++j) if ((data[i + j] & 0xc0) != 0x80) valid = false;
    if (!valid) { out[used++] = '?'; ++i; continue; }
    if (used + n >= capacity) break;
    if (n == 1 && (b < 32 || b == 127)) out[used++] = ' ';
    else { memcpy(out + used, data + i, n); used += n; }
    i += n;
  }
  out[used] = 0;
  return used;
}

class Client {
 public:
  void attach(Stream &port);  // also allocates the node and message tables (PSRAM)
  bool open(uint32_t now, uint32_t seed);
  void close(uint32_t now);
  void poll(uint32_t now);

  // Messaging. Direct messages use channel 0; the radio applies public key encryption.
  bool sendText(uint32_t to, uint8_t channel, const char *text, uint32_t epoch);
  bool sendPosition(uint32_t to, uint8_t channel, int32_t latE7, int32_t lonE7, uint32_t epoch, uint8_t precisionBits);
  // Sets the radio's own position (a packet addressed to the radio itself, so it stays off the air).
  bool sendOwnPosition(int32_t latE7, int32_t lonE7, float altitude, int satellites, uint32_t epoch);
  bool requestUserInfo(uint32_t node);  // also tells that node who we are
  bool requestPosition(uint32_t node);
  bool traceRoute(uint32_t node);

  // Local radio administration.
  bool writeChannel(uint8_t index, Role role, const char *name, const uint8_t *psk, uint8_t pskLen, uint8_t positionPrecision);
  bool writeLora(const Radio &wanted);  // read-modify-write of the whole LoRa block
  bool writeDeviceRole(uint8_t role);
  bool writeBluetooth(bool on);  // the radio restarts
  bool writeOwner(const char *longName, const char *shortName);
  bool setFavorite(uint32_t node, bool on);
  bool setIgnored(uint32_t node, bool on);
  bool removeNode(uint32_t node);
  bool rebootRadio();
  bool resetNodeList();
  // ChannelSet share link for one channel, as used by the Meshtastic apps.
  bool channelUrl(uint8_t index, char *out, size_t size) const;

  Link link() const { return link_; }
  uint32_t localNum() const { return localNum_; }
  uint32_t revision() const { return rev_; }
  const char *error() const { return error_; }
  const char *firmware() const { return firmware_; }
  const char *traceText() const { return trace_; }
  const Radio &radio() const { return radio_; }
  const Channel &channel(uint8_t i) const { return channels_[i < kChannels ? i : 0]; }

  uint8_t nodeCount() const { return nodeCount_; }
  const Node &node(uint8_t i) const { return nodes_[i]; }
  const Node *findNode(uint32_t id) const;

  uint8_t messageCount() const { return msgCount_; }
  const Message &message(uint8_t i) const { return msgs_[i]; }
  void restore(const Message &m);  // history from SD
  void markRead(uint32_t uid);
  uint8_t unreadCount() const;
  void fillEpoch(uint32_t uid, uint32_t epoch);  // for messages the radio had no clock for
  uint32_t meshHeardAt() const { return meshAt_; }  // millis of the last packet from another node; 0 = none
  void clearMessages() { msgCount_ = 0; ++rev_; }

 private:
  void note(const char *text) { snprintf(error_, sizeof(error_), "%s", text); ++rev_; }
  bool transmit(const uint8_t *bytes, size_t n);
  bool requestAll(uint32_t now);
  bool sendData(uint32_t to, uint8_t channel, uint32_t port, const uint8_t *payload, size_t n, bool wantAck, bool wantResponse, uint32_t &idOut);
  bool sendAdmin(const uint8_t *admin, size_t n);
  bool sendAdminUint(uint32_t field, uint32_t value);
  bool sendConfig(uint32_t configField, const uint8_t *block, size_t n);
  void ingest(uint8_t b, uint32_t now);
  void handleFromRadio(const uint8_t *b, size_t n, uint32_t now);
  void handlePacket(const uint8_t *b, size_t n, uint32_t now);
  void handleChannel(const uint8_t *b, size_t n);
  void handleNodeInfo(const uint8_t *b, size_t n);
  void handlePosition(uint32_t from, const uint8_t *b, size_t n);
  void handleUser(uint32_t from, const uint8_t *b, size_t n);
  void handleMetrics(uint32_t from, const uint8_t *b, size_t n);
  void handleConfig(const uint8_t *b, size_t n);
  void handleTrace(uint32_t from, const uint8_t *b, size_t n);
  Node *nodeFor(uint32_t id);
  Message &addMessage(const Message &m);
  void settle(uint32_t id, uint32_t from, State state, uint8_t reason);

  Stream *port_ = nullptr;
  Link link_ = Link::Off;
  uint32_t localNum_ = 0, nonce_ = 0, packetId_ = 0, rev_ = 0, uidSeq_ = 0, traceId_ = 0;
  uint32_t requestAt_ = 0, lastHeartbeat_ = 0, byteAt_ = 0, meshAt_ = 0;
  uint8_t attempts_ = 0, state_ = 0;
  bool configDone_ = false;
  uint16_t len_ = 0, used_ = 0;
  uint8_t frame_[512] = {};
  Channel channels_[kChannels];
  Node *nodes_ = nullptr;
  uint8_t nodeCount_ = 0;
  Message *msgs_ = nullptr;
  uint8_t msgCount_ = 0;
  Radio radio_;
  uint8_t loraRaw_[128] = {}, deviceRaw_[128] = {}, userRaw_[128] = {}, btRaw_[32] = {};
  uint8_t loraLen_ = 0, deviceLen_ = 0, userLen_ = 0, btLen_ = 0;
  char error_[96] = {}, firmware_[24] = {}, trace_[200] = {};
};

}  // namespace mesh
