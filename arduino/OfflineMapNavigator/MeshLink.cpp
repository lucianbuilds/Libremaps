#include "MeshLink.h"
#include <esp_heap_caps.h>
#include <stdio.h>

namespace mesh {
namespace {
// The radio answers every heartbeat, so a longer silence means it is unplugged or off.
constexpr uint32_t kRequestTimeout = 2000, kHeartbeatEvery = 25000, kSilence = 65000, kSendTimeout = 120000;
constexpr uint32_t kText = 1, kPosition = 3, kNodeInfo = 4, kRouting = 5, kAdmin = 6, kTelemetry = 67, kTrace = 70;

bool validNode(uint32_t id) { return id > 3 && id != kBroadcast; }
float asFloat(uint64_t v) {
  const uint32_t bits = uint32_t(v);
  float f;
  memcpy(&f, &bits, 4);
  return f;
}
// Copies a protobuf message, leaving out the listed fields, so changed values can be appended.
size_t copyWithout(const uint8_t *in, size_t n, const uint32_t *skip, size_t skipCount, uint8_t *out, size_t cap) {
  Reader r(in, n);
  Field f;
  size_t from = 0, used = 0;
  while (r.next(f)) {
    const size_t to = r.offset();
    bool drop = false;
    for (size_t i = 0; i < skipCount; ++i) if (skip[i] == f.number) drop = true;
    if (!drop) {
      if (used + (to - from) > cap) return 0;
      memcpy(out + used, in + from, to - from);
      used += to - from;
    }
    from = to;
  }
  return used;
}
size_t base64(const uint8_t *in, size_t n, char *out, size_t cap) {  // URL alphabet, no padding
  static const char *k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  size_t used = 0;
  uint32_t acc = 0;
  int bits = 0;
  for (size_t i = 0; i < n; ++i) {
    acc = (acc << 8) | in[i];
    bits += 8;
    while (bits >= 6) {
      bits -= 6;
      if (used + 1 >= cap) return 0;
      out[used++] = k[(acc >> bits) & 63];
    }
  }
  if (bits) {
    if (used + 1 >= cap) return 0;
    out[used++] = k[(acc << (6 - bits)) & 63];
  }
  out[used] = 0;
  return used;
}
void *largeAlloc(size_t n) {
  void *p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : calloc(1, n);
}
}  // namespace

void Client::attach(Stream &port) {
  port_ = &port;
  if (!nodes_) nodes_ = static_cast<Node *>(largeAlloc(sizeof(Node) * kNodes));
  if (!msgs_) msgs_ = static_cast<Message *>(largeAlloc(sizeof(Message) * kMessages));
}

bool Client::transmit(const uint8_t *bytes, size_t n) {
  if (!port_ || !n || n > sizeof(frame_)) return false;
  static uint8_t out[sizeof(frame_) + 4];  // one write, so the radio cannot talk in the middle
  out[0] = 0x94;
  out[1] = 0xc3;
  out[2] = uint8_t(n >> 8);
  out[3] = uint8_t(n);
  memcpy(out + 4, bytes, n);
  return port_->write(out, n + 4) == n + 4;
}

bool Client::requestAll(uint32_t now) {
  uint8_t req[8];
  Writer w(req, sizeof(req));
  w.putUint(3, nonce_);  // ToRadio.want_config_id
  requestAt_ = lastHeartbeat_ = now;
  ++attempts_;
  return transmit(req, w.size());
}

bool Client::open(uint32_t now, uint32_t seed) {
  if (!nodes_ || !msgs_) { note("Not enough memory for the radio tables"); return false; }
  if (link_ != Link::Off) close(now);
  nonce_ = (seed | 1) & 0x7fffffff;
  packetId_ = seed ^ 0x5a5a1234UL;
  if (!packetId_) packetId_ = 1;
  localNum_ = 0;
  configDone_ = false;
  for (auto &c : channels_) c = Channel{};
  nodeCount_ = 0;
  radio_ = Radio{};
  loraLen_ = deviceLen_ = userLen_ = btLen_ = 0;
  meshAt_ = 0;
  state_ = 0;
  used_ = len_ = 0;
  attempts_ = 0;
  byteAt_ = 0;
  error_[0] = 0;
  link_ = Link::Syncing;
  ++rev_;
  if (!requestAll(now)) { link_ = Link::NoRadio; note("Radio write failed; check the wire"); return false; }
  return true;
}

void Client::close(uint32_t now) {
  (void)now;
  if (link_ != Link::Off) {
    uint8_t bye[4];
    Writer w(bye, sizeof(bye));
    w.putBool(4, true);  // ToRadio.disconnect
    transmit(bye, w.size());
  }
  for (uint8_t i = 0; i < msgCount_; ++i)
    if (msgs_[i].outgoing && (msgs_[i].state == State::Sending || msgs_[i].state == State::Sent)) msgs_[i].state = State::Unconfirmed;
  link_ = Link::Off;
  localNum_ = 0;
  configDone_ = false;
  ++rev_;
}

void Client::poll(uint32_t now) {
  if (link_ == Link::Off) return;
  if (port_) {
    for (uint16_t n = 0; n < 2048 && port_->available(); ++n) {
      const int v = port_->read();
      if (v < 0) break;
      ingest(uint8_t(v), now);
    }
  }
  const bool quiet = uint32_t(now - byteAt_) >= 700;  // never talk over the radio on the shared wire
  if (link_ == Link::Syncing && uint32_t(now - requestAt_) >= kRequestTimeout && quiet) {
    if (attempts_ < 12) requestAll(now);
    else { link_ = Link::NoRadio; note("No reply from the radio; check the wire and power"); }
  }
  if (link_ == Link::Ready && uint32_t(now - lastHeartbeat_) >= kHeartbeatEvery && quiet) {
    lastHeartbeat_ = now;
    uint8_t hb[4];
    Writer w(hb, sizeof(hb));
    w.putBytes(7, nullptr, 0);  // ToRadio.heartbeat
    transmit(hb, w.size());
  }
  if (link_ == Link::Ready && uint32_t(now - byteAt_) >= kSilence) {
    link_ = Link::NoRadio;
    note("The radio stopped answering");
  }
  for (uint8_t i = 0; i < msgCount_; ++i) {
    Message &m = msgs_[i];
    if (m.outgoing && (m.state == State::Sending || m.state == State::Sent || m.state == State::Relayed) && m.at && uint32_t(now - m.at) >= kSendTimeout) {
      m.state = State::Unconfirmed;
      ++rev_;
    }
  }
}

void Client::ingest(uint8_t b, uint32_t now) {
  if (state_ && uint32_t(now - byteAt_) > 2000) state_ = 0;
  byteAt_ = now;
  switch (state_) {
    case 0: if (b == 0x94) state_ = 1; break;
    case 1: state_ = b == 0xc3 ? 2 : (b == 0x94 ? 1 : 0); break;
    case 2: len_ = uint16_t(b) << 8; state_ = 3; break;
    case 3:
      len_ |= b;
      used_ = 0;
      state_ = (!len_ || len_ > sizeof(frame_)) ? 0 : 4;
      break;
    case 4:
      frame_[used_++] = b;
      if (used_ == len_) {
        state_ = 0;
        handleFromRadio(frame_, len_, now);
      }
      break;
  }
}

void Client::handleFromRadio(const uint8_t *b, size_t n, uint32_t now) {
  Reader r(b, n);
  Field f;
  while (r.next(f)) {
    switch (f.number) {
      case 2: if (f.wire == 2) handlePacket(f.data, f.size, now); break;
      case 3: if (f.wire == 2) {  // MyNodeInfo
          Reader m(f.data, f.size);
          Field g;
          while (m.next(g)) if (g.number == 1 && g.wire == 0 && validNode(uint32_t(g.value))) localNum_ = uint32_t(g.value);
        }
        break;
      case 4: if (f.wire == 2) handleNodeInfo(f.data, f.size); break;
      case 5: if (f.wire == 2) handleConfig(f.data, f.size); break;
      case 7: if (f.wire == 0 && f.value == nonce_) configDone_ = true; break;
      case 8: if (f.wire == 0 && f.value && link_ == Link::Ready) {  // radio restarted: sync again
          link_ = Link::Syncing;
          configDone_ = false;
          attempts_ = 0;
          requestAt_ = now;
          note("Radio restarted; reading it again");
        }
        break;
      case 10: if (f.wire == 2) handleChannel(f.data, f.size); break;
      case 13: if (f.wire == 2) {  // DeviceMetadata.firmware_version
          Reader m(f.data, f.size);
          Field g;
          while (m.next(g)) if (g.number == 1 && g.wire == 2) cleanText(g.data, g.size, firmware_, sizeof(firmware_));
        }
        break;
      default: break;
    }
  }
  if (configDone_ && validNode(localNum_) && link_ != Link::Ready) {
    link_ = Link::Ready;
    lastHeartbeat_ = now;
    error_[0] = 0;
  }
  ++rev_;
}

void Client::handleChannel(const uint8_t *b, size_t n) {
  Reader r(b, n);
  Field f;
  uint32_t index = 0, role = 0;
  Channel next;
  while (r.next(f)) {
    if (f.number == 1 && f.wire == 0) index = uint32_t(f.value);
    else if (f.number == 3 && f.wire == 0) role = uint32_t(f.value);
    else if (f.number == 2 && f.wire == 2) {
      Reader s(f.data, f.size);
      Field g;
      while (s.next(g)) {
        if (g.number == 2 && g.wire == 2 && g.size <= sizeof(next.psk)) { memcpy(next.psk, g.data, g.size); next.pskLen = uint8_t(g.size); }
        else if (g.number == 3 && g.wire == 2) cleanText(g.data, g.size, next.name, sizeof(next.name));
        else if (g.number == 7 && g.wire == 2) {
          Reader m(g.data, g.size);
          Field h;
          while (m.next(h)) if (h.number == 1 && h.wire == 0) next.positionPrecision = uint8_t(h.value > 32 ? 32 : h.value);
        }
      }
    }
  }
  if (index >= kChannels) return;
  next.known = true;
  next.role = uint8_t(role > 2 ? 0 : role);
  channels_[index] = next;
  ++rev_;
}

Node *Client::nodeFor(uint32_t id) {
  for (uint8_t i = 0; i < nodeCount_; ++i) if (nodes_[i].id == id) return &nodes_[i];
  uint8_t slot;
  if (nodeCount_ < kNodes) slot = nodeCount_++;
  else {  // drop the least recently heard node that is neither ours nor a favorite
    slot = 0;
    uint32_t oldest = 0xffffffffUL;
    for (uint8_t i = 0; i < kNodes; ++i)
      if (!nodes_[i].favorite && nodes_[i].id != localNum_ && nodes_[i].lastHeard <= oldest) { oldest = nodes_[i].lastHeard; slot = i; }
  }
  nodes_[slot] = Node{};
  nodes_[slot].id = id;
  return &nodes_[slot];
}

const Node *Client::findNode(uint32_t id) const {
  for (uint8_t i = 0; i < nodeCount_; ++i) if (nodes_[i].id == id) return &nodes_[i];
  return nullptr;
}

void Client::handleUser(uint32_t from, const uint8_t *b, size_t n) {
  if (!validNode(from)) return;
  Node *node = nodeFor(from);
  if (from == localNum_ && n <= sizeof(userRaw_)) { memcpy(userRaw_, b, n); userLen_ = uint8_t(n); }
  Reader r(b, n);
  Field f;
  while (r.next(f)) {
    if (f.number == 2 && f.wire == 2) cleanText(f.data, f.size, node->name, sizeof(node->name));
    else if (f.number == 3 && f.wire == 2) cleanText(f.data, f.size, node->shortName, sizeof(node->shortName));
    else if (f.number == 5 && f.wire == 0) node->hwModel = uint8_t(f.value);
    else if (f.number == 8 && f.wire == 2) node->publicKey = f.size > 0;
  }
  ++rev_;
}

void Client::handlePosition(uint32_t from, const uint8_t *b, size_t n) {
  if (!validNode(from)) return;
  int32_t lat = 0, lon = 0;
  bool haveLat = false, haveLon = false;
  uint32_t time = 0;
  Reader r(b, n);
  Field f;
  while (r.next(f)) {
    if (f.number == 1 && f.wire == 5) { lat = int32_t(uint32_t(f.value)); haveLat = true; }
    else if (f.number == 2 && f.wire == 5) { lon = int32_t(uint32_t(f.value)); haveLon = true; }
    else if (f.number == 4 && f.wire == 5) time = uint32_t(f.value);
  }
  if (!haveLat || !haveLon || lat < -900000000 || lat > 900000000 || lon < -1800000000 || lon > 1800000000) return;
  Node *node = nodeFor(from);
  node->latE7 = lat;
  node->lonE7 = lon;
  node->hasPosition = lat || lon;
  node->positionTime = time;
  ++rev_;
}

void Client::handleMetrics(uint32_t from, const uint8_t *b, size_t n) {
  if (!validNode(from)) return;
  Node *node = nodeFor(from);
  Reader r(b, n);
  Field f;
  while (r.next(f)) {
    if (f.number == 1 && f.wire == 0) node->battery = uint8_t(f.value > 254 ? 254 : f.value);
    else if (f.number == 2 && f.wire == 5) node->voltage = asFloat(f.value);
  }
}

void Client::handleNodeInfo(const uint8_t *b, size_t n) {
  Reader r(b, n);
  Field f, user, position, metrics;
  uint32_t id = 0, lastHeard = 0;
  float snr = 0;
  bool hasSnr = false, favorite = false, ignored = false;
  int8_t hops = -1;
  while (r.next(f)) {
    if (f.number == 1 && f.wire == 0) id = uint32_t(f.value);
    else if (f.number == 2 && f.wire == 2) user = f;
    else if (f.number == 3 && f.wire == 2) position = f;
    else if (f.number == 4 && f.wire == 5) { snr = asFloat(f.value); hasSnr = snr != 0; }
    else if (f.number == 5 && f.wire == 5) lastHeard = uint32_t(f.value);
    else if (f.number == 6 && f.wire == 2) metrics = f;
    else if (f.number == 9 && f.wire == 0) hops = int8_t(f.value > 7 ? 7 : f.value);
    else if (f.number == 10 && f.wire == 0) favorite = f.value != 0;
    else if (f.number == 11 && f.wire == 0) ignored = f.value != 0;
  }
  if (!validNode(id)) return;
  Node *node = nodeFor(id);
  if (lastHeard) node->lastHeard = lastHeard;
  node->snr = snr;
  node->hasSnr = hasSnr;
  node->hops = hops;
  node->favorite = favorite;
  node->ignored = ignored;
  if (user.data) handleUser(id, user.data, user.size);
  if (position.data) handlePosition(id, position.data, position.size);
  if (metrics.data) handleMetrics(id, metrics.data, metrics.size);
  ++rev_;
}

void Client::handleConfig(const uint8_t *b, size_t n) {
  Reader r(b, n);
  Field f;
  while (r.next(f)) {
    if (f.wire != 2) continue;
    if (f.number == 1 && f.size <= sizeof(deviceRaw_)) {  // Config.device
      memcpy(deviceRaw_, f.data, f.size);
      deviceLen_ = uint8_t(f.size);
      radio_.deviceKnown = true;
      radio_.role = 0;
      Reader d(f.data, f.size);
      Field g;
      while (d.next(g)) if (g.number == 1 && g.wire == 0) radio_.role = uint8_t(g.value);
    } else if (f.number == 6 && f.size <= sizeof(loraRaw_)) {  // Config.lora
      memcpy(loraRaw_, f.data, f.size);
      loraLen_ = uint8_t(f.size);
      Radio next = radio_;
      next.loraKnown = true;
      next.usePreset = next.txEnabled = false;
      next.region = next.preset = 0;
      next.hopLimit = 0;
      next.txPower = 0;
      next.slot = 0;
      Reader l(f.data, f.size);
      Field g;
      while (l.next(g)) {
        if (g.wire != 0) continue;
        if (g.number == 1) next.usePreset = g.value != 0;
        else if (g.number == 2) next.preset = uint8_t(g.value);
        else if (g.number == 7) next.region = uint8_t(g.value);
        else if (g.number == 8) next.hopLimit = uint8_t(g.value);
        else if (g.number == 9) next.txEnabled = g.value != 0;
        else if (g.number == 10) next.txPower = int8_t(int32_t(int64_t(g.value)));
        else if (g.number == 11) next.slot = uint16_t(g.value);
      }
      radio_ = next;
    } else if (f.number == 7 && f.size <= sizeof(btRaw_)) {  // Config.bluetooth
      memcpy(btRaw_, f.data, f.size);
      btLen_ = uint8_t(f.size);
      radio_.btKnown = true;
      radio_.btEnabled = false;
      Reader t(f.data, f.size);
      Field g;
      while (t.next(g)) if (g.number == 1 && g.wire == 0) radio_.btEnabled = g.value != 0;
    }
  }
  ++rev_;
}

void Client::handleTrace(uint32_t from, const uint8_t *b, size_t n) {
  size_t used = snprintf(trace_, sizeof(trace_), "Route to !%08lx: here", (unsigned long)from);
  auto add = [&](uint32_t id) {
    const Node *node = findNode(id);
    if (used < sizeof(trace_))
      used += snprintf(trace_ + used, sizeof(trace_) - used, " > %s", node && node->shortName[0] ? node->shortName : "?");
  };
  Reader r(b, n);
  Field f;
  while (r.next(f)) {
    if (f.number != 1) continue;  // RouteDiscovery.route
    if (f.wire == 5) add(uint32_t(f.value));
    else if (f.wire == 2)
      for (size_t i = 0; i + 4 <= f.size; i += 4) {
        uint32_t id;
        memcpy(&id, f.data + i, 4);
        add(id);
      }
  }
  add(from);
  ++rev_;
}

void Client::settle(uint32_t id, uint32_t from, State state, uint8_t reason) {
  for (uint8_t i = 0; i < msgCount_; ++i) {
    Message &m = msgs_[i];
    if (m.outgoing && m.id == id && (m.state == State::Sending || m.state == State::Sent || m.state == State::Relayed)) {
      // Only the addressee's own acknowledgement counts as delivery of a private message.
      if (state == State::Acked && m.to != kBroadcast && from != m.to) state = State::Relayed;
      m.state = state;
      m.reason = reason;
      ++rev_;
      return;
    }
  }
}

Message &Client::addMessage(const Message &m) {
  if (msgCount_ == kMessages) {
    memmove(&msgs_[0], &msgs_[1], sizeof(Message) * (kMessages - 1));
    --msgCount_;
  }
  msgs_[msgCount_] = m;
  if (!++uidSeq_) ++uidSeq_;
  msgs_[msgCount_].uid = uidSeq_;
  ++rev_;
  return msgs_[msgCount_++];
}

void Client::restore(const Message &m) {
  if (!msgs_) return;
  Message copy = m;
  copy.at = 0;
  copy.unread = false;
  if (copy.outgoing && (copy.state == State::Sending || copy.state == State::Sent)) copy.state = State::Unconfirmed;
  addMessage(copy);
}

void Client::markRead(uint32_t uid) {
  for (uint8_t i = 0; i < msgCount_; ++i) if (msgs_[i].uid == uid && msgs_[i].unread) { msgs_[i].unread = false; ++rev_; }
}

void Client::fillEpoch(uint32_t uid, uint32_t epoch) {
  for (uint8_t i = 0; i < msgCount_; ++i) if (msgs_[i].uid == uid && !msgs_[i].epoch) msgs_[i].epoch = epoch;
}

uint8_t Client::unreadCount() const {
  uint8_t n = 0;
  for (uint8_t i = 0; i < msgCount_; ++i) if (msgs_[i].unread) ++n;
  return n;
}

void Client::handlePacket(const uint8_t *b, size_t n, uint32_t now) {
  Reader r(b, n);
  Field f;
  uint32_t from = 0, to = 0, id = 0, channel = 0, rxTime = 0, hopLimit = 0, hopStart = 0;
  float snr = 0;
  const uint8_t *decoded = nullptr;
  size_t decodedN = 0;
  while (r.next(f)) {
    if (f.number == 1 && f.wire == 5) from = uint32_t(f.value);
    else if (f.number == 2 && f.wire == 5) to = uint32_t(f.value);
    else if (f.number == 3 && f.wire == 0) channel = uint32_t(f.value);
    else if (f.number == 4 && f.wire == 2) { decoded = f.data; decodedN = f.size; }
    else if (f.number == 6 && f.wire == 5) id = uint32_t(f.value);
    else if (f.number == 7 && f.wire == 5) rxTime = uint32_t(f.value);
    else if (f.number == 8 && f.wire == 5) snr = asFloat(f.value);
    else if (f.number == 9 && f.wire == 0) hopLimit = uint32_t(f.value);
    else if (f.number == 15 && f.wire == 0) hopStart = uint32_t(f.value);
  }
  if (validNode(from) && from != localNum_) {  // any packet tells us the node is alive
    Node *node = nodeFor(from);
    node->heardMillis = now;
    meshAt_ = now ? now : 1;
    if (rxTime) node->lastHeard = rxTime;
    if (snr != 0) { node->snr = snr; node->hasSnr = true; }
    if (hopStart && hopStart >= hopLimit) node->hops = int8_t(hopStart - hopLimit);
  }
  if (!decoded) return;
  uint32_t port = 0, requestId = 0;
  const uint8_t *payload = nullptr;
  size_t payloadN = 0;
  Reader d(decoded, decodedN);
  while (d.next(f)) {
    if (f.number == 1 && f.wire == 0) port = uint32_t(f.value);
    else if (f.number == 2 && f.wire == 2) { payload = f.data; payloadN = f.size; }
    else if (f.number == 6 && f.wire == 5) requestId = uint32_t(f.value);
  }
  switch (port) {
    case kText: {
      if (from == localNum_ || !validNode(from) || !payloadN) return;  // our own sends are already stored
      for (uint8_t i = 0; i < msgCount_; ++i)
        if (id && msgs_[i].id == id && msgs_[i].from == from && !msgs_[i].outgoing) return;  // duplicate
      Message m;
      m.id = id;
      m.from = from;
      m.to = to;
      m.channel = uint8_t(channel);
      m.epoch = rxTime;
      m.at = now ? now : 1;
      m.unread = true;
      cleanText(payload, payloadN, m.text, sizeof(m.text));
      addMessage(m);
      break;
    }
    case kPosition: if (payload) handlePosition(from, payload, payloadN); break;
    case kNodeInfo: if (payload) handleUser(from, payload, payloadN); break;
    case kTelemetry: if (payload) {
        Reader t(payload, payloadN);
        while (t.next(f)) if (f.number == 2 && f.wire == 2) handleMetrics(from, f.data, f.size);
      }
      break;
    case kTrace: if (payload && requestId && requestId == traceId_) handleTrace(from, payload, payloadN); break;
    case kRouting: {
      if (!requestId) break;
      uint32_t reason = 0;
      if (payload) {
        Reader rr(payload, payloadN);
        while (rr.next(f)) if (f.number == 3 && f.wire == 0) reason = uint32_t(f.value);
      }
      if (reason && requestId == traceId_) snprintf(trace_, sizeof(trace_), "Trace route failed (code %lu)", (unsigned long)reason);
      settle(requestId, from, reason ? State::Failed : State::Acked, uint8_t(reason > 255 ? 255 : reason));
      break;
    }
    default: break;
  }
  ++rev_;
}

bool Client::sendData(uint32_t to, uint8_t channel, uint32_t port, const uint8_t *payload, size_t n, bool wantAck, bool wantResponse, uint32_t &idOut) {
  if (link_ != Link::Ready) { note("Connect to the radio first"); return false; }
  static uint8_t data[300], packet[340], toRadio[360];
  Writer d(data, sizeof(data));
  d.putUint(1, port);
  d.putBytes(2, payload, n);
  if (wantResponse) d.putBool(3, true);
  if (!++packetId_) ++packetId_;
  idOut = packetId_;
  Writer p(packet, sizeof(packet));
  p.putFixed32(2, to);
  if (channel) p.putUint(3, channel);
  p.putBytes(4, data, d.size());
  p.putFixed32(6, packetId_);
  if (radio_.loraKnown && radio_.hopLimit) p.putUint(9, radio_.hopLimit);
  else p.putUint(9, 3);
  p.putBool(10, wantAck);
  Writer t(toRadio, sizeof(toRadio));
  t.putBytes(1, packet, p.size());
  if (!d.ok() || !p.ok() || !t.ok() || !transmit(toRadio, t.size())) { note("The message was not sent to the radio"); return false; }
  return true;
}

bool Client::sendText(uint32_t to, uint8_t channel, const char *text, uint32_t epoch) {
  const size_t n = text ? strlen(text) : 0;
  if (!n || n > kMaxText) { note("Message must be 1 to 228 bytes"); return false; }
  if (channel >= kChannels) return false;
  uint32_t id = 0;
  if (!sendData(to, channel, kText, (const uint8_t *)text, n, true, false, id)) return false;
  Message m;
  m.id = id;
  m.from = localNum_;
  m.to = to;
  m.channel = channel;
  m.epoch = epoch;
  m.at = millis() ? millis() : 1;
  m.outgoing = true;
  m.state = State::Sent;
  cleanText((const uint8_t *)text, n, m.text, sizeof(m.text));
  addMessage(m);
  return true;
}

bool Client::sendPosition(uint32_t to, uint8_t channel, int32_t latE7, int32_t lonE7, uint32_t epoch, uint8_t precisionBits) {
  if (precisionBits && precisionBits < 32) {  // keep only the top bits, centred in the cell
    const uint32_t mask = 0xffffffffUL << (32 - precisionBits);
    latE7 = int32_t((uint32_t(latE7) & mask) + (1UL << (31 - precisionBits)));
    lonE7 = int32_t((uint32_t(lonE7) & mask) + (1UL << (31 - precisionBits)));
  }
  uint8_t pos[40];
  Writer w(pos, sizeof(pos));
  w.putFixed32(1, uint32_t(latE7));
  w.putFixed32(2, uint32_t(lonE7));
  if (epoch) w.putFixed32(4, epoch);
  w.putUint(5, 3);  // LOC_EXTERNAL
  if (precisionBits) w.putUint(23, precisionBits);
  uint32_t id = 0;
  return w.ok() && sendData(to, channel, kPosition, pos, w.size(), false, false, id);
}

bool Client::sendOwnPosition(int32_t latE7, int32_t lonE7, float altitude, int satellites, uint32_t epoch) {
  if (!validNode(localNum_)) return false;
  uint8_t pos[48];
  Writer w(pos, sizeof(pos));
  w.putFixed32(1, uint32_t(latE7));
  w.putFixed32(2, uint32_t(lonE7));
  if (isfinite(altitude) && altitude > -1000 && altitude < 20000) w.putUint(3, uint64_t(int64_t(lroundf(altitude))));
  if (epoch) w.putFixed32(4, epoch);
  w.putUint(5, 3);  // LOC_EXTERNAL
  if (satellites > 0) w.putUint(19, uint32_t(satellites));
  uint32_t id = 0;
  return w.ok() && sendData(localNum_, 0, kPosition, pos, w.size(), false, false, id);
}

bool Client::requestUserInfo(uint32_t node) {
  if (!userLen_) { note("Own user info not read yet"); return false; }
  uint32_t id = 0;
  return sendData(node, 0, kNodeInfo, userRaw_, userLen_, false, node != kBroadcast, id);  // no reply storm on broadcast
}

bool Client::requestPosition(uint32_t node) {
  uint32_t id = 0;
  return sendData(node, 0, kPosition, nullptr, 0, false, true, id);
}

bool Client::traceRoute(uint32_t node) {
  uint32_t id = 0;
  if (!sendData(node, 0, kTrace, nullptr, 0, true, true, id)) return false;
  traceId_ = id;
  snprintf(trace_, sizeof(trace_), "Trace route sent; waiting for reply");
  ++rev_;
  return true;
}

bool Client::sendAdmin(const uint8_t *admin, size_t n) {
  if (link_ != Link::Ready || !validNode(localNum_)) { note("Connect to the radio first"); return false; }
  uint32_t id = 0;
  return sendData(localNum_, 0, kAdmin, admin, n, true, true, id);
}

bool Client::sendAdminUint(uint32_t field, uint32_t value) {
  uint8_t admin[16];
  Writer a(admin, sizeof(admin));
  a.putUint(field, value);
  return a.ok() && sendAdmin(admin, a.size());
}

bool Client::sendConfig(uint32_t configField, const uint8_t *block, size_t n) {
  uint8_t config[180], set[200], mark[8];
  Writer c(config, sizeof(config));
  c.putBytes(configField, block, n);
  Writer s(set, sizeof(set));
  s.putBytes(34, config, c.size());  // set_config
  if (!c.ok() || !s.ok()) return false;
  Writer b(mark, sizeof(mark));
  b.putBool(64, true);  // begin_edit_settings
  if (!sendAdmin(mark, b.size()) || !sendAdmin(set, s.size())) return false;
  Writer e(mark, sizeof(mark));
  e.putBool(65, true);  // commit_edit_settings
  return sendAdmin(mark, e.size());
}

bool Client::writeLora(const Radio &w) {
  if (!loraLen_) { note("Radio settings not read yet"); return false; }
  // The radio replaces the whole LoRa block, so keep every other field as read.
  static const uint32_t changed[] = {1, 2, 7, 8, 9, 10, 11};
  uint8_t block[160];
  const size_t kept = copyWithout(loraRaw_, loraLen_, changed, 7, block, 128);
  Writer l(block + kept, sizeof(block) - kept);
  if (w.usePreset) l.putBool(1, true);
  if (w.preset) l.putUint(2, w.preset);
  l.putUint(7, w.region);
  l.putUint(8, w.hopLimit);
  if (w.txEnabled) l.putBool(9, true);
  if (w.txPower) l.putUint(10, uint64_t(int64_t(w.txPower)));
  if (w.slot) l.putUint(11, w.slot);
  if (!l.ok()) return false;
  if (!sendConfig(6, block, kept + l.size())) return false;
  radio_ = w;
  radio_.loraKnown = true;
  memcpy(loraRaw_, block, kept + l.size() <= sizeof(loraRaw_) ? kept + l.size() : 0);
  loraLen_ = uint8_t(kept + l.size() <= sizeof(loraRaw_) ? kept + l.size() : 0);
  ++rev_;
  return true;
}

bool Client::writeDeviceRole(uint8_t role) {
  if (!radio_.deviceKnown) { note("Radio settings not read yet"); return false; }
  static const uint32_t changed[] = {1};
  uint8_t block[150];
  const size_t kept = copyWithout(deviceRaw_, deviceLen_, changed, 1, block, 128);
  Writer d(block + kept, sizeof(block) - kept);
  if (role) d.putUint(1, role);
  if (!sendConfig(1, block, kept + d.size())) return false;
  radio_.role = role;
  ++rev_;
  return true;
}

bool Client::writeBluetooth(bool on) {
  if (!radio_.btKnown) { note("Radio settings not read yet"); return false; }
  static const uint32_t changed[] = {1};
  uint8_t block[40];
  const size_t kept = copyWithout(btRaw_, btLen_, changed, 1, block, sizeof(btRaw_));
  Writer b(block + kept, sizeof(block) - kept);
  if (on) b.putBool(1, true);
  if (!sendConfig(7, block, kept + b.size())) return false;
  radio_.btEnabled = on;
  ++rev_;
  return true;
}

bool Client::writeChannel(uint8_t index, Role role, const char *name, const uint8_t *psk, uint8_t pskLen, uint8_t positionPrecision) {
  if (index >= kChannels) return false;
  uint8_t module[8], settings[96], chan[120], admin[140];
  Writer m(module, sizeof(module));
  if (positionPrecision) m.putUint(1, positionPrecision);
  Writer s(settings, sizeof(settings));
  if (pskLen) s.putBytes(2, psk, pskLen);
  const size_t nameN = name ? strlen(name) : 0;
  if (nameN) s.putBytes(3, name, nameN);
  s.putBytes(7, module, m.size());
  Writer c(chan, sizeof(chan));
  c.putUint(1, index);
  c.putBytes(2, settings, s.size());
  c.putUint(3, uint32_t(role));
  Writer a(admin, sizeof(admin));
  a.putBytes(33, chan, c.size());  // set_channel
  if (!s.ok() || !c.ok() || !a.ok() || !sendAdmin(admin, a.size())) return false;
  Channel &ch = channels_[index];
  ch.known = true;
  ch.role = uint8_t(role);
  snprintf(ch.name, sizeof(ch.name), "%s", name ? name : "");
  ch.pskLen = pskLen <= sizeof(ch.psk) ? pskLen : 0;
  if (ch.pskLen) memcpy(ch.psk, psk, ch.pskLen);
  ch.positionPrecision = positionPrecision;
  ++rev_;
  return true;
}

bool Client::writeOwner(const char *longName, const char *shortName) {
  uint8_t user[96], admin[110];
  Writer u(user, sizeof(user));
  if (longName && longName[0]) u.putBytes(2, longName, strlen(longName));
  if (shortName && shortName[0]) u.putBytes(3, shortName, strlen(shortName));
  Writer a(admin, sizeof(admin));
  a.putBytes(32, user, u.size());  // set_owner
  if (!u.ok() || !a.ok() || !sendAdmin(admin, a.size())) return false;
  Node *me = nodeFor(localNum_);
  if (longName && longName[0]) snprintf(me->name, sizeof(me->name), "%s", longName);
  if (shortName && shortName[0]) snprintf(me->shortName, sizeof(me->shortName), "%s", shortName);
  ++rev_;
  return true;
}

bool Client::setFavorite(uint32_t node, bool on) {
  if (!sendAdminUint(on ? 39 : 40, node)) return false;
  nodeFor(node)->favorite = on;
  ++rev_;
  return true;
}

bool Client::setIgnored(uint32_t node, bool on) {
  if (!sendAdminUint(on ? 47 : 48, node)) return false;
  nodeFor(node)->ignored = on;
  ++rev_;
  return true;
}

bool Client::removeNode(uint32_t node) {
  if (!sendAdminUint(38, node)) return false;
  for (uint8_t i = 0; i < nodeCount_; ++i)
    if (nodes_[i].id == node) {
      memmove(&nodes_[i], &nodes_[i + 1], sizeof(Node) * (nodeCount_ - i - 1));
      --nodeCount_;
      break;
    }
  ++rev_;
  return true;
}

bool Client::rebootRadio() { return sendAdminUint(97, 3); }
bool Client::resetNodeList() { return sendAdminUint(100, 1); }

bool Client::channelUrl(uint8_t index, char *out, size_t size) const {
  if (index >= kChannels || !channels_[index].known) return false;
  const Channel &c = channels_[index];
  uint8_t settings[80], set[240];
  Writer s(settings, sizeof(settings));
  if (c.pskLen) s.putBytes(2, c.psk, c.pskLen);
  if (c.name[0]) s.putBytes(3, c.name, strlen(c.name));
  Writer w(set, sizeof(set));
  w.putBytes(1, settings, s.size());
  if (loraLen_) w.putBytes(2, loraRaw_, loraLen_);
  if (!w.ok()) return false;
  const int head = snprintf(out, size, "https://meshtastic.org/e/#");
  return head > 0 && size_t(head) < size && base64(set, w.size(), out + head, size - head) > 0;
}

}  // namespace mesh
