// Meshtastic app: channel and direct message conversations, nodes with favorites,
// channel management and sharing, radio settings, first-time radio setup, position
// sharing, notifications and radio low power. The radio is a separate XIAO node reached
// over one wire. Included by OfflineMapNavigator.cpp after the drawing helpers; the
// look (palette, icons, bubbles) comes from MeshStyle.h. Layout follows
// screenWidth()/screenHeight().
#include <Preferences.h>
#include "MeshLink.h"
#include "MeshOneWire.h"

namespace meshui {

MeshOneWire wire(meshPort);  // one-wire link to the radio

// ---- saved preferences ----
Preferences prefs;
bool prefsLoaded = false;
bool autoConnect = true, notify = true;
uint8_t posShare = 1;      // 0 off, 1 approximate (about 350 m), 2 precise
uint8_t posMinutes = 15;
uint32_t setupDoneFor = 0;  // radio that has been through first-time setup
bool towerIcon = false;     // status bar icon: Meshtastic mark (default) or cell tower
uint32_t lowPowerNode = 0;  // radio whose Bluetooth low power mode switched off

void loadPrefs() {
  if (prefsLoaded) return;
  prefsLoaded = true;
  prefs.begin("mesh", false);
  autoConnect = prefs.getBool("auto", true);
  notify = prefs.getBool("notify", true);
  posShare = min<uint8_t>(2, prefs.getUChar("posShare", 1));
  posMinutes = max<uint8_t>(5, prefs.getUChar("posMin", 15));
  setupDoneFor = prefs.getUInt("setupNode", 0);
  towerIcon = prefs.getBool("tower", false);
  lowPowerNode = prefs.getUInt("lpNode", 0);
}
void savePrefs() {
  prefs.putBool("auto", autoConnect);
  prefs.putBool("notify", notify);
  prefs.putUChar("posShare", posShare);
  prefs.putUChar("posMin", posMinutes);
  prefs.putUInt("setupNode", setupDoneFor);
  prefs.putBool("tower", towerIcon);
  prefs.putUInt("lpNode", lowPowerNode);
}

// ---- option tables (values from the firmware protobuf enums) ----
struct Option { uint8_t value; const char *name; };
const Option kRegions[] = {{1, "US"}, {3, "EU 868"}, {2, "EU 433"}, {6, "ANZ"}, {5, "Japan"}, {4, "China"}, {7, "Korea"},
                           {8, "Taiwan"}, {9, "Russia"}, {10, "India"}, {11, "NZ 865"}, {12, "Thailand"}, {14, "Ukraine 433"}, {13, "2.4 GHz"}};
const Option kPresets[] = {{0, "Long Fast (default)"}, {7, "Long Moderate"}, {1, "Long Slow"}, {9, "Long Turbo"}, {3, "Medium Slow"},
                           {4, "Medium Fast"}, {5, "Short Slow"}, {6, "Short Fast"}, {8, "Short Turbo"}};
const Option kRoles[] = {{0, "Client"}, {1, "Client mute"}, {12, "Client base"}, {2, "Router"}, {11, "Router late"},
                         {5, "Tracker"}, {6, "Sensor"}, {8, "Client hidden"}, {7, "TAK"}, {9, "Lost and found"}};
const Option kShare[] = {{0, "Off"}, {1, "Approximate (about 350 m)"}, {2, "Precise"}};
const Option kIntervals[] = {{5, "Every 5 minutes"}, {15, "Every 15 minutes"}, {30, "Every 30 minutes"}, {60, "Every hour"}, {180, "Every 3 hours"}};
const Option kHops[] = {{1, "1 hop"}, {2, "2 hops"}, {3, "3 hops (default)"}, {4, "4 hops"}, {5, "5 hops"}, {6, "6 hops"}, {7, "7 hops"}};
const Option kPowers[] = {{0, "Maximum allowed"}, {2, "2 dBm"}, {10, "10 dBm"}, {14, "14 dBm"}, {17, "17 dBm"}, {20, "20 dBm"}, {22, "22 dBm"}, {27, "27 dBm"}, {30, "30 dBm"}};
const char *const kQuick[] = {"OK", "Yes", "No", "On my way", "Where are you?", "I'm here", "Running late", "Call me when you can", "Need help"};

template <size_t N> const char *optionName(const Option (&list)[N], uint8_t value) {
  for (const auto &o : list) if (o.value == value) return o.name;
  return "other";
}

// ---- state ----
enum class Act : uint8_t {
  None, Connect, Nodes, Channels, Settings, Thread, NodeOpen, NodeDm, NodeFavorite, NodeInfo, NodePosition, NodeTrace,
  NodeIgnore, NodeRemove, ChannelOpen, ChannelAdd, ChannelChat, ChannelEdit, ChannelShare, ChannelDelete, EditName, EditRole,
  EditKey, EditCustomKey, EditPosition, EditSave, LongName, ShortName, Region, Preset, Slot, Hops, Power, DeviceRole,
  Share, Interval, ToggleAuto, ToggleNotify, Announce, Reboot, ResetNodes, ClearHistory, Setup, SetupRegion, SetupPreset,
  SetupSlot, SetupLong, SetupShort, SetupChannel, SetupKey, SetupShare, SetupApply, SetupSkip, Pick, Quick, Apply, Cancel,
  ShareLocation, IconStyle
};
// Row styles. Cards group into iOS-like inset lists; notes are captions between them.
enum Style : uint8_t { kRow = 0, kAccent = 1, kNote = 2, kDanger = 3, kChat = 4, kNodeRow = 5, kValue = 6, kChosen = 7 };
struct Item {
  char label[84], sub[64], tail[16], badge[8];
  Act act;
  uint32_t arg;
  uint8_t style;
  uint8_t lock;  // 0 no icon, 1 open (yellow), 2 locked (green)
  bool unread, star;
};
constexpr uint8_t kItems = 220;
Item *items = nullptr;  // PSRAM
uint8_t itemCount = 0;

Item &add(Act act, uint32_t arg, uint8_t style, const char *format, ...) {
  static Item spare;
  if (!items) items = (Item *)heap_caps_calloc(kItems, sizeof(Item), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  Item &i = items && itemCount < kItems ? items[itemCount++] : spare;
  memset(&i, 0, sizeof(i));
  i.act = act;
  i.arg = arg;
  i.style = style;
  va_list args;
  va_start(args, format);
  vsnprintf(i.label, sizeof(i.label), format, args);
  va_end(args);
  return i;
}

struct Thread { bool dm; uint32_t peer; uint8_t channel; uint8_t unread; uint32_t newest; };
Thread threads[64];
uint8_t threadCount = 0;
bool openDm = false;
uint32_t openPeer = 0;
uint8_t openChannel = 0;
int threadScroll = 0, threadTotal = 0;  // pixels scrolled up from the newest message
bool dragging = false;
int dragStartY = 0, dragStartScroll = 0;
char composeDraft[mesh::kMaxText + 1] = {};
Page nodeReturn = Page::MeshNodes, channelReturn = Page::MeshChannels;

uint32_t nodeShown = 0;
uint8_t channelShown = 0;
// Channel editor
uint8_t editIndex = 0;
char editName[24] = {};
mesh::Role editRole = mesh::Role::Secondary;
enum class Key : uint8_t { Keep, Default, Random, Custom };
Key editKey = Key::Random;
uint8_t customKey[32];
uint8_t customLen = 0;
bool editPosition = false;
// First-time setup draft
mesh::Radio draft;
char draftLong[40] = {}, draftShort[8] = {}, draftChannel[24] = {};
Key draftKey = Key::Keep;
bool setupPending = false;

enum class Field : uint8_t { None, Compose, ChannelName, ChannelKey, LongName, ShortName, Slot, SetupLong, SetupShort, SetupSlot, SetupChannel };
Field field = Field::None;
enum class PickKind : uint8_t { Region, Preset, DeviceRole, Share, Interval, Hops, Power, SetupRegion, SetupPreset, SetupShare };
PickKind pickKind = PickKind::Region;
Page pickReturn = Page::MeshSettings;
enum class Confirm : uint8_t { None, SaveChannel, DeleteChannel, Lora, DeviceRole, Owner, Reboot, ResetNodes, ClearHistory, RemoveNode, Setup };
Confirm confirm = Confirm::None;
Page confirmReturn = Page::MeshSettings;
char confirmText[200] = {};
mesh::Radio pendingRadio;
uint8_t pendingRole = 0;
char ownerLong[40] = {}, ownerShort[8] = {};

bool userOff = false;  // the user pressed Disconnect; stop reconnecting
uint32_t nextConnect = 8000, readyAt = 0, lastPosition = 0;
uint32_t lastRevision = 0, lastNotifiedUid = 0, lastSavedUid = 0;
bool historyLoaded = false;

// ---- helpers ----
// The screen font has no emoji or non-Latin glyphs: replace each such character with `mark`.
void plain(const char *in, char *out, size_t size, const char *mark) {
  size_t used = 0;
  for (const uint8_t *p = (const uint8_t *)in; *p && used + 1 < size; ++p) {
    if (*p < 0x80) {
      if (*p == ' ' && (!used || out[used - 1] == ' ')) continue;
      out[used++] = char(*p);
    } else if (*p >= 0xC0) {
      for (const char *m = mark; *m && used + 1 < size; ++m) out[used++] = *m;
    }
  }
  while (used && out[used - 1] == ' ') --used;
  out[used] = 0;
}
void nodeName(uint32_t id, char *out, size_t size) {
  if (id == mesh::kBroadcast) { snprintf(out, size, "Everyone"); return; }
  const mesh::Node *n = meshLink.findNode(id);
  char clean[40] = {};
  if (n) plain(n->name, clean, sizeof(clean), "");
  if (!clean[0] && n) plain(n->shortName, clean, sizeof(clean), "");
  if (clean[0]) snprintf(out, size, "%s", clean);
  else snprintf(out, size, "!%08lx", (unsigned long)id);
}
void channelName(uint8_t index, char *out, size_t size) {
  const mesh::Channel &c = meshLink.channel(index);
  if (c.name[0]) snprintf(out, size, "%s", c.name);
  else if (c.role == 1) {
    const char *preset = optionName(kPresets, meshLink.radio().preset);
    if (meshLink.radio().preset == 0) preset = "LongFast";
    snprintf(out, size, "%s", preset);
  } else snprintf(out, size, "Channel %u", index);
}
void ageText(uint32_t seconds, char *out, size_t size) {
  if (seconds < 60) snprintf(out, size, "%lus", (unsigned long)seconds);
  else if (seconds < 3600) snprintf(out, size, "%lum", (unsigned long)(seconds / 60));
  else if (seconds < 86400) snprintf(out, size, "%luh", (unsigned long)(seconds / 3600));
  else snprintf(out, size, "%lud", (unsigned long)(seconds / 86400));
}
// Wall clock: GPS time, or the clock set from the network when there is no GPS.
uint32_t nowEpoch() {
  uint32_t e = gpsNavigation.utcEpoch();
  if (!e && NetCheck::clockValid) e = uint32_t(::time(nullptr));
  return e;
}
// "3:42 PM" / "Yesterday" / "Dec 1"; the long form also carries the time on older days.
void timeText(uint32_t epoch, bool longForm, char *out, size_t size) {
  out[0] = 0;
  if (!epoch) return;
  const int64_t local = int64_t(epoch) + utcOffsetMinutes * 60LL;
  const uint32_t now = nowEpoch();
  const long day = long(local / 86400), today = now ? long((int64_t(now) + utcOffsetMinutes * 60LL) / 86400) : -1;
  char clock[16];
  formatLocalClock(int((local % 86400) / 60), clock, sizeof(clock));
  if (day == today) snprintf(out, size, longForm ? "Today %s" : "%s", clock);
  else if (day == today - 1) {
    if (longForm) snprintf(out, size, "Yesterday %s", clock);
    else snprintf(out, size, "Yesterday");
  } else {
    static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const time_t t = time_t(local);
    tm parts{};
    gmtime_r(&t, &parts);
    if (longForm) snprintf(out, size, "%s %d, %s", months[parts.tm_mon], parts.tm_mday, clock);
    else snprintf(out, size, "%s %d", months[parts.tm_mon], parts.tm_mday);
  }
}
void heardText(const mesh::Node &n, char *out, size_t size) {
  const uint32_t now = nowEpoch();
  if (n.heardMillis) ageText((millis() - n.heardMillis) / 1000, out, size);
  else if (n.lastHeard && now > n.lastHeard) ageText(now - n.lastHeard, out, size);
  else out[0] = 0;
}
bool ready() { return meshLink.link() == mesh::Link::Ready; }
bool needReady() {
  if (ready()) return true;
  showNotice("Connect the radio first");
  return false;
}
bool anyChannelSharesPosition() {
  for (uint8_t i = 0; i < mesh::kChannels; ++i) {
    const mesh::Channel &c = meshLink.channel(i);
    if (c.role && c.positionPrecision) return true;
  }
  return false;
}
uint8_t sharePrecision() { return posShare == 2 ? 32 : 16; }
bool decodeKey(const char *text, uint8_t *out, uint8_t &length) {  // base64, either alphabet
  uint32_t acc = 0;
  int bits = 0;
  uint8_t used = 0;
  for (const char *p = text; *p && *p != '='; ++p) {
    int v;
    if (*p >= 'A' && *p <= 'Z') v = *p - 'A';
    else if (*p >= 'a' && *p <= 'z') v = *p - 'a' + 26;
    else if (*p >= '0' && *p <= '9') v = *p - '0' + 52;
    else if (*p == '+' || *p == '-') v = 62;
    else if (*p == '/' || *p == '_') v = 63;
    else if (*p == ' ') continue;
    else return false;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) { bits -= 8; if (used >= 32) return false; out[used++] = uint8_t(acc >> bits); }
  }
  length = used;
  return used == 1 || used == 16 || used == 32;
}
void keyText(const mesh::Channel &c, char *out, size_t size) {
  static const char *k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t used = 0;
  for (uint8_t i = 0; i < c.pskLen && used + 5 < size; i += 3) {
    const uint32_t v = (uint32_t(c.psk[i]) << 16) | (uint32_t(i + 1 < c.pskLen ? c.psk[i + 1] : 0) << 8) | (i + 2 < c.pskLen ? c.psk[i + 2] : 0);
    out[used++] = k[(v >> 18) & 63];
    out[used++] = k[(v >> 12) & 63];
    out[used++] = i + 1 < c.pskLen ? k[(v >> 6) & 63] : '=';
    out[used++] = i + 2 < c.pskLen ? k[v & 63] : '=';
  }
  out[used] = 0;
}

// ---- message history on the SD card ----
constexpr const char *kHistoryPath = "/mesh/chat2.bin";
struct Saved { uint32_t magic, id, from, to, epoch; uint8_t channel, outgoing, state, reserved; char text[mesh::kMaxText + 1]; };
constexpr uint32_t kMagic = 0x3247534d;  // "MSG2"

void loadHistory() {
  if (historyLoaded || !sdReady) return;
  historyLoaded = true;
  File f = SD.open(kHistoryPath, FILE_READ);
  if (!f) return;
  const size_t records = f.size() / sizeof(Saved);
  if (records > mesh::kMessages) f.seek((records - mesh::kMessages) * sizeof(Saved));
  static Saved s;
  while (f.read((uint8_t *)&s, sizeof(s)) == sizeof(s)) {
    if (s.magic != kMagic) continue;
    mesh::Message m;
    m.id = s.id; m.from = s.from; m.to = s.to; m.epoch = s.epoch; m.channel = s.channel;
    m.outgoing = s.outgoing; m.state = (mesh::State)min<uint8_t>(s.state, 6);
    s.text[mesh::kMaxText] = 0;
    snprintf(m.text, sizeof(m.text), "%s", s.text);
    meshLink.restore(m);
  }
  f.close();
  if (meshLink.messageCount()) lastNotifiedUid = meshLink.message(meshLink.messageCount() - 1).uid;
}
void saveNewMessages() {
  static uint32_t retryAt = 0;  // after a card error, wait before trying again
  if (retryAt && int32_t(millis() - retryAt) < 0) return;
  retryAt = 0;
  for (uint8_t i = 0; i < meshLink.messageCount(); ++i) {
    const mesh::Message &m = meshLink.message(i);
    if (m.uid <= lastSavedUid || !m.at) continue;
    if (!sdReady) return;  // try again once the card is back
    SD.mkdir("/mesh");
    File f = SD.open(kHistoryPath, FILE_APPEND);
    if (!f) { retryAt = (millis() + 10000) | 1; return; }
    for (size_t extra = f.size() % sizeof(Saved); extra && extra < sizeof(Saved); ++extra) f.write((uint8_t)0);  // after a cut-off record
    static Saved s;
    memset(&s, 0, sizeof(s));
    s.magic = kMagic; s.id = m.id; s.from = m.from; s.to = m.to; s.epoch = m.epoch; s.channel = m.channel;
    s.outgoing = m.outgoing; s.state = uint8_t(m.state);
    snprintf(s.text, sizeof(s.text), "%s", m.text);
    const bool written = f.write((const uint8_t *)&s, sizeof(s)) == sizeof(s);
    f.close();
    if (!written) { retryAt = (millis() + 10000) | 1; return; }
    lastSavedUid = m.uid;
  }
}

// ---- security ----
// Green lock: only holders of a private key can read it. Yellow: no key, or the public default key.
bool channelLocked(uint8_t index) {
  const mesh::Channel &c = meshLink.channel(index);
  uint8_t length = c.pskLen;
  if (!length && c.role == 2) length = meshLink.channel(0).pskLen;  // secondaries borrow the primary key
  return length >= 16;
}
// Private messages are end-to-end encrypted once the other node's public key is known.
bool nodeLocked(uint32_t id) {
  const mesh::Node *n = meshLink.findNode(id);
  return n && n->publicKey;
}
void initialsOf(uint32_t id, char *out, size_t size) {
  const mesh::Node *n = meshLink.findNode(id);
  char clean[8] = {};
  if (n) plain(n->shortName, clean, sizeof(clean), "");
  if (clean[0]) snprintf(out, size, "%.4s", clean);
  else snprintf(out, size, "%04lx", (unsigned long)(id & 0xffff));
}

// ---- conversations ----
bool inThread(const mesh::Message &m) {
  if (openDm) return (m.outgoing && m.to == openPeer) || (!m.outgoing && m.from == openPeer && m.to != mesh::kBroadcast);
  return m.to == mesh::kBroadcast && m.channel == openChannel;
}
void rebuildThreads() {
  threadCount = 0;
  for (uint8_t c = 0; c < mesh::kChannels; ++c) {
    const mesh::Channel &ch = meshLink.channel(c);
    if (ch.known && ch.role) threads[threadCount++] = Thread{false, 0, c, 0, 0};
  }
  for (uint8_t i = 0; i < meshLink.messageCount(); ++i) {
    const mesh::Message &m = meshLink.message(i);
    const bool dm = m.to != mesh::kBroadcast;
    const uint32_t peer = dm ? (m.outgoing ? m.to : m.from) : 0;
    int found = -1;
    for (uint8_t t = 0; t < threadCount; ++t)
      if (threads[t].dm == dm && (dm ? threads[t].peer == peer : threads[t].channel == m.channel)) found = t;
    if (found < 0) {
      if (threadCount >= 64 || (!dm && m.channel >= mesh::kChannels)) continue;
      threads[threadCount] = Thread{dm, peer, m.channel, 0, 0};
      found = threadCount++;
    }
    if (m.unread) ++threads[found].unread;
    threads[found].newest = m.uid;
  }
}
void openThread(bool dm, uint32_t peer, uint8_t channel) {
  openDm = dm;
  openPeer = peer;
  openChannel = channel;
  threadScroll = 0;
  composeDraft[0] = 0;
  page = Page::MeshThread;
}

// ---- connection ----
void connectRadio() {
  loadPrefs();
  if (!meshPortOpen) {
    wire.begin(CONFIG_MESH_ONEWIRE_PIN, CONFIG_MESH_BAUD, CONFIG_MESH_RX_BUFFER_BYTES);
    meshPortOpen = true;
  }
  readyAt = 0;
  if (!meshLink.open(millis(), esp_random())) showNotice(meshLink.error());
}
void disconnectRadio() {
  if (meshLink.link() != mesh::Link::Off) meshLink.close(millis());
  if (meshPortOpen) { wire.end(); meshPortOpen = false; }
}
const char *linkLabel() {
  switch (meshLink.link()) {
    case mesh::Link::Ready: return "Connected to radio";
    case mesh::Link::Syncing: return "Reading the radio...";
    case mesh::Link::NoRadio: return "No reply from radio";
    default: return "Radio disconnected";
  }
}
bool sendMessage(const char *text) {
  const bool ok = openDm ? meshLink.sendText(openPeer, 0, text, nowEpoch()) : meshLink.sendText(mesh::kBroadcast, openChannel, text, nowEpoch());
  if (!ok) showNotice(meshLink.error());
  threadScroll = 0;
  return ok;
}
bool sendMyPosition(uint32_t to, uint8_t channel, uint8_t precision) {
  return meshLink.sendPosition(to, channel, lastGpsPoint.latE6 * 10, lastGpsPoint.lonE6 * 10, nowEpoch(), precision);
}
void shareLocation() {
  if (!gpsHasFix) { showNotice("No fresh GPS fix to share"); return; }
  if (!needReady()) return;
  char text[100];
  snprintf(text, sizeof(text), "My location: %.5f, %.5f", lastGpsPoint.latE6 / 1000000.0, lastGpsPoint.lonE6 / 1000000.0);
  if (sendMessage(text)) sendMyPosition(openDm ? openPeer : mesh::kBroadcast, openDm ? 0 : openChannel, 32);  // explicit share is exact
}

// ---- first-time setup ----
void startSetup() {
  draft = meshLink.radio();
  if (!draft.region) draft.region = 1;
  const mesh::Node *me = meshLink.findNode(meshLink.localNum());
  snprintf(draftLong, sizeof(draftLong), "%s", me ? me->name : "");
  snprintf(draftShort, sizeof(draftShort), "%s", me ? me->shortName : "");
  snprintf(draftChannel, sizeof(draftChannel), "%s", meshLink.channel(0).name);
  draftKey = Key::Keep;
  setupPending = false;
  listOffset = 0;
  page = Page::MeshSetup;
}
void finishSetup() {
  setupDoneFor = meshLink.localNum();
  savePrefs();
  listOffset = 0;
  page = Page::MeshHome;
}
void applySetup() {
  if (!needReady()) return;
  const mesh::Node *me = meshLink.findNode(meshLink.localNum());
  if (!me || strcmp(me->name, draftLong) || strcmp(me->shortName, draftShort)) meshLink.writeOwner(draftLong, draftShort);
  const mesh::Channel &c = meshLink.channel(0);
  if (strcmp(c.name, draftChannel) || draftKey != Key::Keep || (posShare != 0) != (c.positionPrecision != 0)) {
    uint8_t key[32];
    uint8_t length = c.pskLen;
    memcpy(key, c.psk, sizeof(key));
    if (draftKey == Key::Default) { key[0] = 1; length = 1; }
    if (draftKey == Key::Random) { for (auto &b : key) b = uint8_t(esp_random()); length = 32; }
    meshLink.writeChannel(0, mesh::Role::Primary, draftChannel, key, length, posShare ? sharePrecision() : 0);
  }
  const mesh::Radio &r = meshLink.radio();
  if (r.region != draft.region || r.preset != draft.preset || r.slot != draft.slot || !r.usePreset || !r.txEnabled) {
    draft.usePreset = draft.txEnabled = true;
    if (!meshLink.writeLora(draft)) showNotice(meshLink.error());
  }
  finishSetup();
  showNotice("Setup sent to the radio; it may restart");
}

// ---- list pages ----
void addConversation(const Thread &t) {
  char name[48];
  if (t.dm) nodeName(t.peer, name, sizeof(name));
  else channelName(t.channel, name, sizeof(name));
  Item &item = add(Act::Thread, uint32_t(&t - threads), kChat, "%s", name);
  item.unread = t.unread > 0;
  item.lock = (t.dm ? nodeLocked(t.peer) : channelLocked(t.channel)) ? 2 : 1;
  if (t.dm) initialsOf(t.peer, item.badge, sizeof(item.badge));
  else snprintf(item.badge, sizeof(item.badge), "#");
  snprintf(item.sub, sizeof(item.sub), "No messages yet");
  for (uint8_t m = 0; m < meshLink.messageCount(); ++m) {
    const mesh::Message &msg = meshLink.message(m);
    if (msg.uid != t.newest) continue;
    char words[64];
    plain(msg.text, words, sizeof(words), "?");
    snprintf(item.sub, sizeof(item.sub), "%s%.55s", msg.outgoing ? "You: " : "", words);
    timeText(msg.epoch, false, item.tail, sizeof(item.tail));
  }
}
void addThreads(bool dm) {  // newest conversation first, then channels without messages
  rebuildThreads();
  static bool used[64];
  memset(used, 0, sizeof(used));
  for (;;) {
    int best = -1;
    for (uint8_t t = 0; t < threadCount; ++t)
      if (!used[t] && threads[t].dm == dm && (best < 0 || threads[t].newest > threads[best].newest)) best = t;
    if (best < 0) break;
    used[best] = true;
    addConversation(threads[best]);
  }
}
void buildChannels() {
  addThreads(false);
  if (!itemCount) add(Act::None, 0, kNote, "Connect the radio to read channels.");
  add(Act::ChannelAdd, 0, kAccent, "Add or join a channel");
}
void buildDirect() {
  addThreads(true);
  if (!itemCount) add(Act::None, 0, kNote, "No direct messages yet.");
  add(Act::Nodes, 0, kAccent, "New message: choose a node");
}
void buildNodes() {
  static uint8_t order[mesh::kNodes];
  const uint8_t count = meshLink.nodeCount();
  for (uint8_t i = 0; i < count; ++i) order[i] = i;
  auto before = [](uint8_t a, uint8_t b) {
    const mesh::Node &x = meshLink.node(a), &y = meshLink.node(b);
    if (x.favorite != y.favorite) return x.favorite;
    if (x.heardMillis != y.heardMillis) return x.heardMillis > y.heardMillis;
    return x.lastHeard > y.lastHeard;
  };
  for (uint8_t i = 1; i < count; ++i) {
    const uint8_t v = order[i];
    int j = i - 1;
    while (j >= 0 && before(v, order[j])) { order[j + 1] = order[j]; --j; }
    order[j + 1] = v;
  }
  for (uint8_t i = 0; i < count; ++i) {
    const mesh::Node &n = meshLink.node(order[i]);
    const bool me = n.id == meshLink.localNum();
    char name[48], heard[12];
    nodeName(n.id, name, sizeof(name));
    heardText(n, heard, sizeof(heard));
    Item &item = add(Act::NodeOpen, n.id, kNodeRow, "%s", name);
    initialsOf(n.id, item.badge, sizeof(item.badge));
    item.lock = n.publicKey ? 2 : 1;
    item.star = n.favorite;
    char hops[12] = {}, battery[8] = {};
    if (!me && n.hops == 0) snprintf(hops, sizeof(hops), "  direct");
    else if (!me && n.hops > 0) snprintf(hops, sizeof(hops), "  %d hops", n.hops);
    if (n.battery <= 100) snprintf(battery, sizeof(battery), "  %u%%", n.battery);
    if (me) snprintf(item.sub, sizeof(item.sub), "This radio%s", battery);
    else if (heard[0]) snprintf(item.sub, sizeof(item.sub), "Heard %s ago%s%s%s", heard, hops, battery, n.ignored ? "  ignored" : "");
    else snprintf(item.sub, sizeof(item.sub), "!%08lx%s%s%s", (unsigned long)n.id, hops, battery, n.ignored ? "  ignored" : "");
  }
  if (!count) add(Act::None, 0, kNote, "Connect the radio to see nodes.");
}
void buildNode() {
  const mesh::Node *n = meshLink.findNode(nodeShown);
  if (!n) { add(Act::None, 0, 2, "This node is no longer listed."); return; }
  const bool me = n->id == meshLink.localNum();
  if (!me) {
    add(Act::NodeDm, n->id, kAccent, "Send private message");
    add(Act::NodeFavorite, n->id, 0, "%s", n->favorite ? "Remove from favorites" : "Add to favorites");
  }
  add(Act::None, 0, kValue, "ID !%08lx  (%s)", (unsigned long)n->id, n->shortName[0] ? n->shortName : "unknown");
  if (!n->name[0]) add(Act::None, 0, 2, "Name not received yet. Use Exchange info.");
  if (n->hasSnr) add(Act::None, 0, kValue, "Signal %.1f dB SNR", n->snr);
  if (n->hops >= 0) add(Act::None, 0, kValue, n->hops ? "%d hops away" : "Heard directly", n->hops);
  if (n->battery != 255) add(Act::None, 0, kValue, n->battery > 100 ? "On external power" : "Battery %u%%", n->battery);
  char heard[12];
  heardText(*n, heard, sizeof(heard));
  if (heard[0] && !me) add(Act::None, 0, kValue, "Last heard %s ago", heard);
  if (n->hasPosition) add(Act::None, 0, kValue, "At %.5f, %.5f", n->latE7 / 1e7, n->lonE7 / 1e7);
  add(Act::None, 0, kValue, "%s", n->publicKey ? "Encrypted private messages" : "No public key yet").lock = n->publicKey ? 2 : 1;
  if (me) return;
  add(Act::NodeInfo, n->id, 0, "Exchange info (get name)");
  add(Act::NodePosition, n->id, 0, "Ask for position");
  add(Act::NodeTrace, n->id, 0, "Trace route");
  if (meshLink.traceText()[0]) add(Act::None, 0, 2, "%s", meshLink.traceText());
  add(Act::NodeIgnore, n->id, 0, "%s", n->ignored ? "Stop ignoring" : "Ignore this node");
  add(Act::NodeRemove, n->id, 3, "Remove from node list");
}
void buildChannel() {
  const mesh::Channel &c = meshLink.channel(channelShown);
  const bool locked = channelLocked(channelShown);
  add(Act::None, 0, kValue, "%s", locked ? "Encrypted with a private key" : c.pskLen ? "Public default key" : "Not encrypted").lock = locked ? 2 : 1;
  add(Act::None, 0, kValue, "%s", c.positionPrecision ? "Position allowed here" : "Position not sent here");
  add(Act::None, 0, kNote, "Channel %u%s", channelShown, c.role == 1 ? ", primary" : "");
  add(Act::ChannelChat, channelShown, kRow, "Open chat");
  add(Act::ChannelShare, channelShown, kRow, "Share (QR code and key)");
  add(Act::ChannelEdit, channelShown, kRow, "Edit");
  if (c.role != 1) add(Act::ChannelDelete, channelShown, kDanger, "Delete channel");
}
void buildChannelEdit() {
  add(Act::EditName, 0, 0, "Name: %s", editName[0] ? editName : "(tap to set)");
  add(Act::EditRole, 0, 0, "Role: %s", editRole == mesh::Role::Primary ? "Primary" : "Secondary");
  add(Act::EditKey, 0, 0, "Key: %s", editKey == Key::Keep ? "keep current" : editKey == Key::Default ? "public default"
      : editKey == Key::Random ? "new random 256-bit" : "typed key");
  add(Act::EditCustomKey, 0, 0, "Type a key to join (base64)");
  add(Act::EditPosition, 0, 0, "Position on this channel: %s", editPosition ? "allowed" : "off");
  add(Act::EditSave, 0, 1, "Save channel");
  add(Act::None, 0, 2, "To join, use the same name and key as the others.");
}
void buildSettings() {
  const mesh::Radio &r = meshLink.radio();
  const mesh::Node *me = meshLink.findNode(meshLink.localNum());
  add(Act::None, 0, 2, "%s%s%s", linkLabel(), meshLink.firmware()[0] ? "  fw " : "", meshLink.firmware());
  add(Act::Setup, 0, kAccent, "Run radio setup");
  add(Act::LongName, 0, 0, "Long name: %s", me && me->name[0] ? me->name : "not set");
  add(Act::ShortName, 0, 0, "Short name: %s", me && me->shortName[0] ? me->shortName : "not set");
  add(Act::Region, 0, 0, "Region: %s", r.loraKnown ? (r.region ? optionName(kRegions, r.region) : "NOT SET") : "?");
  add(Act::Preset, 0, 0, "Modem preset: %s", r.loraKnown ? optionName(kPresets, r.preset) : "?");
  add(Act::Slot, 0, 0, "Frequency slot: %u%s", r.slot, r.slot ? "" : " (automatic)");
  add(Act::Hops, 0, 0, "Hop limit: %u", r.hopLimit);
  add(Act::Power, 0, 0, "TX power: %s", r.txPower ? optionName(kPowers, uint8_t(r.txPower)) : "maximum allowed");
  add(Act::DeviceRole, 0, 0, "Device role: %s", r.deviceKnown ? optionName(kRoles, r.role) : "?");
  add(Act::Share, 0, 0, "Send my GPS to primary channel: %s", optionName(kShare, posShare));
  if (posShare) add(Act::Interval, 0, 0, "Position interval: %s", optionName(kIntervals, posMinutes));
  add(Act::ToggleAuto, 0, 0, "Connect automatically: %s", autoConnect ? "on" : "off");
  add(Act::ToggleNotify, 0, 0, "Message notifications: %s", notify ? "on" : "off");
  add(Act::IconStyle, 0, 0, "Status bar icon: %s", towerIcon ? "Cell tower" : "Meshtastic");
  add(Act::None, 0, kNote, "Low power (Settings > Power) turns radio Bluetooth off.");
  add(Act::Announce, 0, kAccent, "Announce my name to the mesh");
  add(Act::Reboot, 0, 0, "Restart radio");
  add(Act::ResetNodes, 0, 3, "Reset radio node list");
  add(Act::ClearHistory, 0, 3, "Delete message history");
}
void buildSetup() {
  add(Act::None, 0, 2, "New radio: set it up, then Apply.");
  add(Act::SetupRegion, 0, 0, "Region: %s", optionName(kRegions, draft.region));
  add(Act::SetupPreset, 0, 0, "Modem preset: %s", optionName(kPresets, draft.preset));
  add(Act::SetupSlot, 0, 0, "Frequency slot: %u%s", draft.slot, draft.slot ? "" : " (automatic)");
  add(Act::SetupLong, 0, 0, "Long name: %s", draftLong[0] ? draftLong : "(tap to set)");
  add(Act::SetupShort, 0, 0, "Short name (4): %s", draftShort[0] ? draftShort : "(tap to set)");
  add(Act::SetupChannel, 0, 0, "Primary channel name: %s", draftChannel[0] ? draftChannel : "default");
  add(Act::SetupKey, 0, 0, "Primary channel key: %s", draftKey == Key::Keep ? "keep current" : draftKey == Key::Default ? "public default" : "new random");
  add(Act::SetupShare, 0, 0, "Send GPS on primary: %s", optionName(kShare, posShare));
  add(Act::SetupApply, 0, 1, "Apply to radio");
  add(Act::SetupSkip, 0, 0, "Skip setup");
}
template <size_t N> void addOptions(const Option (&list)[N], uint8_t current) {
  for (const auto &o : list) add(Act::Pick, o.value, o.value == current ? kChosen : kValue, "%s", o.name);
}
void buildPick() {
  const mesh::Radio &r = meshLink.radio();
  switch (pickKind) {
    case PickKind::Region: addOptions(kRegions, r.region); break;
    case PickKind::Preset: addOptions(kPresets, r.preset); break;
    case PickKind::DeviceRole: addOptions(kRoles, r.role); break;
    case PickKind::Share: addOptions(kShare, posShare); break;
    case PickKind::Interval: addOptions(kIntervals, posMinutes); break;
    case PickKind::Hops: addOptions(kHops, r.hopLimit); break;
    case PickKind::Power: addOptions(kPowers, uint8_t(r.txPower)); break;
    case PickKind::SetupRegion: addOptions(kRegions, draft.region); break;
    case PickKind::SetupPreset: addOptions(kPresets, draft.preset); break;
    case PickKind::SetupShare: addOptions(kShare, posShare); break;
  }
}
void buildQuick() {
  add(Act::ShareLocation, 0, kAccent, "Share my location");
  for (uint8_t i = 0; i < sizeof(kQuick) / sizeof(kQuick[0]); ++i) add(Act::Quick, i, kValue, "%s", kQuick[i]);
}
const char *pageTitle() {
  static char title[40];
  switch (page) {
    case Page::MeshNodes: return "Nodes";
    case Page::MeshNode: nodeName(nodeShown, title, sizeof(title)); return title;
    case Page::MeshChannels: return "Channels";
    case Page::MeshDirect: return "Direct messages";
    case Page::MeshChannel: channelName(channelShown, title, sizeof(title)); return title;
    case Page::MeshChannelEdit: return "Edit channel";
    case Page::MeshShare: return "Share channel";
    case Page::MeshSettings: return "Radio settings";
    case Page::MeshSetup: return "Radio setup";
    case Page::MeshPick: return "Choose";
    case Page::MeshQuick: return "Quick replies";
    default: return "Meshtastic";
  }
}
void build() {
  itemCount = 0;
  switch (page) {
    case Page::MeshNodes: buildNodes(); break;
    case Page::MeshNode: buildNode(); break;
    case Page::MeshChannels: buildChannels(); break;
    case Page::MeshDirect: buildDirect(); break;
    case Page::MeshChannel: buildChannel(); break;
    case Page::MeshChannelEdit: buildChannelEdit(); break;
    case Page::MeshSettings: buildSettings(); break;
    case Page::MeshSetup: buildSetup(); break;
    case Page::MeshPick: buildPick(); break;
    case Page::MeshQuick: buildQuick(); break;
    default: break;
  }
}

// ---- drawing ----
constexpr int kNavH = 50, kInputH = 62;
void navBar(const char *title, const char *backLabel = "Back") {
  const Palette p = palette();
  const int W = screenWidth();
  tft.fillRect(0, 0, W, kNavH, p.group);
  tft.drawFastHLine(0, kNavH - 1, W, p.separator);
  chevronLeft(16, 24, p.blue);
  put(backLabel, 26, 15, p.blue, Face::Body);
  fitText(title, W / 2, 15, W - 170, p.text, Face::Bold, 1);
  if (page == Page::MeshChannels) plusIcon(W - 26, 24, 9, p.blue);
  if (page == Page::MeshDirect) composeIcon(W - 28, 24, p.blue);
}

struct Lines { uint16_t start[14], length[14]; uint8_t count; int width; };
// Word wrap; words wider than the line are split.
void wrap(const char *t, Face face, int maxW, Lines &out) {
  out.count = 0;
  out.width = 0;
  const size_t n = strlen(t);
  size_t at = 0;
  char buffer[240];
  auto measure = [&](size_t from, size_t to) {
    const size_t k = min<size_t>(to - from, sizeof(buffer) - 1);
    memcpy(buffer, t + from, k);
    buffer[k] = 0;
    return textW(buffer, face);
  };
  while (at < n && out.count < 14) {
    size_t end = at, next = at;
    while (next < n) {
      size_t word = next;
      while (word < n && t[word] == ' ') ++word;
      while (word < n && t[word] != ' ') ++word;
      if (measure(at, word) > maxW) break;
      end = next = word;
    }
    if (end == at) {
      end = at + 1;
      while (end < n && measure(at, end + 1) <= maxW) ++end;
    }
    out.start[out.count] = uint16_t(at);
    out.length[out.count++] = uint16_t(end - at);
    out.width = max<int>(out.width, measure(at, end));
    at = end;
    while (at < n && t[at] == ' ') ++at;
  }
  if (!out.count) { out.start[0] = out.length[0] = 0; out.count = 1; }
}
void drawLines(const char *t, const Lines &l, int x, int y, int step, uint16_t color, Face face) {
  char buffer[240];
  for (uint8_t i = 0; i < l.count; ++i) {
    const size_t k = min<size_t>(l.length[i], sizeof(buffer) - 1);
    memcpy(buffer, t + l.start[i], k);
    buffer[k] = 0;
    put(buffer, x, y + i * step, color, face);
  }
}

// ---- home ----
int homeRowHeight() { return min(56, (screenHeight() - 148 - 20) / 3); }
void renderHome() {
  const Palette p = palette();
  const int W = screenWidth(), half = (W - 36) / 2;
  tft.fillScreen(p.group);
  navBar("Meshtastic", "Home");
  const bool on = meshPortOpen && meshLink.link() != mesh::Link::NoRadio;
  roundFill(12, 58, half, 44, 12, on ? p.card : p.blue);
  fitText(on ? "Disconnect" : "Connect radio", 12 + half / 2, 71, half - 10, on ? p.red : p.onBlue, Face::Bold, 1);
  const int sx = 24 + half;
  roundFill(sx, 58, half, 44, 12, p.card);
  const int textX = sx + (half - textW("Settings", Face::Bold) - 26) / 2;
  gearIcon(textX + 9, 80, p.blue, p.card);
  put("Settings", textX + 26, 71, p.blue, Face::Bold);

  const mesh::Node *me = meshLink.findNode(meshLink.localNum());
  char text[96], own[40] = {};
  if (me) plain(me->name, own, sizeof(own), "");
  snprintf(text, sizeof(text), "%s%s%s", linkLabel(), own[0] ? " - " : "", own);
  fitText(text, W / 2, 108, W - 20, p.secondary, Face::Small, 1);
  if (meshLink.error()[0] && !ready()) fitText(meshLink.error(), W / 2, 126, W - 16, p.red, Face::Small, 1);
  else if (setupPending) fitText("Radio setup needed: open Settings", W / 2, 126, W - 16, p.red, Face::Small, 1);

  rebuildThreads();
  unsigned channelUnread = 0, directUnread = 0;
  for (uint8_t t = 0; t < threadCount; ++t) (threads[t].dm ? directUnread : channelUnread) += threads[t].unread;
  const int rowH = homeRowHeight(), top = 148;
  roundFill(12, top, W - 24, rowH * 3, 12, p.card);
  for (uint8_t i = 0; i < 3; ++i) {
    const int y = top + i * rowH, cy = y + rowH / 2;
    const unsigned unread = i == 0 ? channelUnread : i == 1 ? directUnread : 0;
    if (i == 2) snprintf(text, sizeof(text), "Nodes (%u)", meshLink.nodeCount());
    else if (unread) snprintf(text, sizeof(text), "%s (%u)", i ? "Direct messages" : "Channels", unread);
    else snprintf(text, sizeof(text), "%s", i ? "Direct messages" : "Channels");
    if (unread) dot(25, cy, 5, p.red);
    fitText(text, 40, cy - 9, W - 90, p.text, unread ? Face::Bold : Face::Body);
    chevronRight(W - 30, cy, p.secondary);
    if (i < 2) tft.drawFastHLine(40, y + rowH - 1, W - 52, p.separator);
  }
}

// ---- grouped lists ----
bool tallRows() { return page == Page::MeshChannels || page == Page::MeshDirect || page == Page::MeshNodes; }
int meshRowHeight() { return tallRows() ? max<int>(60, listRowHeight()) : listRowHeight(); }
uint8_t visibleRows() { return (screenHeight() - kNavH - 6 - (scrollLists ? 16 : 54)) / meshRowHeight(); }
void drawRow(const Item &i, int y, int h, bool first, bool last) {
  const Palette p = palette();
  const int W = screenWidth(), x = 12, w = W - 24;
  if (i.style == kNote) {
    Lines l;
    wrap(i.label, Face::Small, w - 20, l);
    if (l.count > 2) l.count = 2;
    drawLines(i.label, l, x + 10, y + (h - l.count * 17) / 2, 17, p.secondary, Face::Small);
    return;
  }
  if (first && last) roundFill(x, y, w, h - 2, 12, p.card);
  else if (first) { roundFill(x, y, w, 24, 12, p.card); tft.fillRect(x, y + 12, w, h - 12, p.card); }
  else if (last) { tft.fillRect(x, y, w, h - 12, p.card); roundFill(x, y + h - 24, w, 24, 12, p.card); }
  else tft.fillRect(x, y, w, h, p.card);
  const int cy = y + h / 2;
  int textX = x + 14;
  if (i.style == kChat || i.style == kNodeRow) {
    textX = x + 56;
    if (i.unread) dot(x + 7, cy, 4, p.red);
    avatar(x + 31, cy, 19, i.badge, theme == 2 ? p.separator : rgb8(142, 142, 147), theme == 2 ? p.text : 0xFFFF);
    int right = x + w - 24;
    if (i.tail[0]) right -= fitText(i.tail, right, cy - 20, 80, p.secondary, Face::Small, 2) + 8;
    if (i.star) { starIcon(right - 8, cy - 12, p.yellow); right -= 22; }
    const int used = fitText(i.label, textX, cy - 21, right - textX - 18, p.text, Face::Bold);
    if (i.lock) drawSecurity(textX + used + 6, cy - 19, i.lock == 2);
    fitText(i.sub, textX, cy + 4, x + w - 24 - textX, p.secondary, Face::Small);
    chevronRight(x + w - 12, cy, p.secondary);
  } else {
    if (i.lock) { drawSecurity(textX, cy - 7, i.lock == 2); textX += 22; }
    const bool chevron = i.style == kRow && i.act != Act::None;
    const uint16_t color = i.style == kAccent ? p.blue : i.style == kDanger ? p.red : p.text;
    fitText(i.label, textX, cy - 9, x + w - textX - (chevron || i.style == kChosen ? 30 : 10), color, Face::Body);
    if (chevron) chevronRight(x + w - 14, cy, p.secondary);
    if (i.style == kChosen) checkMark(x + w - 18, cy, p.blue);
  }
  if (!last) tft.drawFastHLine(textX, y + h - 1, x + w - textX, p.separator);
}
void renderList() {
  const Palette p = palette();
  build();
  tft.fillScreen(p.group);
  const uint8_t rows = visibleRows();
  if (listOffset >= itemCount) listOffset = 0;
  const int h = meshRowHeight(), top = kNavH + 6;
  for (uint8_t row = 0; row < rows && listOffset + row < itemCount; ++row) {
    const unsigned n = listOffset + row;
    const bool first = row == 0 || items[n - 1].style == kNote;
    const bool last = row == rows - 1 || n + 1 >= itemCount || items[n + 1].style == kNote;
    drawRow(items[n], top + row * h, h, first, last);
  }
  navBar(pageTitle(), page == Page::MeshSetup ? "Skip" : "Back");
  listPagerSized(listOffset, itemCount, rows);
}

// ---- conversation ----
// Meshtastic has acknowledgements but no read receipts, so there is no "Read" state.
const char *deliveryText(const mesh::Message &m) {
  switch (m.state) {
    case mesh::State::Acked: return m.to == mesh::kBroadcast ? "Delivered to mesh" : "Delivered";
    case mesh::State::Relayed: return "Relayed, awaiting delivery";
    case mesh::State::Failed: return "Not delivered";
    case mesh::State::Unconfirmed: return "No confirmation";
    default: return "Sending...";
  }
}
bool sameSender(const mesh::Message &a, const mesh::Message &b) { return a.outgoing == b.outgoing && (a.outgoing || a.from == b.from); }
bool newTimeGroup(const mesh::Message *previous, const mesh::Message &m) {
  if (!m.epoch) return false;
  if (!previous || !previous->epoch) return true;
  return m.epoch > previous->epoch + 900;
}
// Lays out the open conversation from originY down; draws only when `draw` is set. Returns its height.
int layoutThread(int originY, bool draw) {
  const Palette p = palette();
  const int W = screenWidth(), H = screenHeight(), maxText = W * 3 / 4 - 26;
  static uint8_t list[mesh::kMessages];
  uint8_t count = 0;
  int lastOut = -1;
  for (uint8_t i = 0; i < meshLink.messageCount(); ++i) {
    if (!inThread(meshLink.message(i))) continue;
    if (meshLink.message(i).outgoing) lastOut = count;
    list[count++] = i;
  }
  int y = 0;
  static char body[mesh::kMaxText + 1];
  for (uint8_t k = 0; k < count; ++k) {
    const mesh::Message &m = meshLink.message(list[k]);
    const mesh::Message *before = k ? &meshLink.message(list[k - 1]) : nullptr;
    const mesh::Message *after = k + 1 < count ? &meshLink.message(list[k + 1]) : nullptr;
    const bool stamp = newTimeGroup(before, m);
    const bool groupStart = stamp || !before || !sameSender(*before, m);
    const bool groupEnd = !after || !sameSender(m, *after) || newTimeGroup(&m, *after) || int(k) == lastOut;
    if (stamp) {
      if (draw) {
        char when[32];
        timeText(m.epoch, true, when, sizeof(when));
        fitText(when, W / 2, originY + y + 10, W - 20, p.secondary, Face::Small, 1);
      }
      y += 32;
    } else if (k) y += groupStart ? 10 : 3;
    if (groupStart && !m.outgoing && !openDm) {
      if (draw) {
        char who[40];
        nodeName(m.from, who, sizeof(who));
        fitText(who, 28, originY + y, W - 60, p.secondary, Face::Small);
      }
      y += 17;
    }
    plain(m.text, body, sizeof(body), "?");
    Lines l;
    wrap(body, Face::Body, maxText, l);
    const int bw = max<int>(44, l.width + 26), bh = l.count * 20 + 16;
    const int top = originY + y, x = m.outgoing ? W - 14 - bw : 14;
    if (draw && top + bh > 0 && top < H) {
      bubbleShape(x, top, bw, bh, m.outgoing ? p.blue : p.bubbleIn, groupEnd, m.outgoing);
      drawLines(body, l, x + 13, top + 9, 20, m.outgoing ? p.onBlue : p.bubbleInText, Face::Body);
      if (m.state == mesh::State::Failed && x > 30) {
        dot(x - 16, top + bh / 2, 9, p.red);
        fitText("!", x - 16, top + bh / 2 - 8, 10, p.onBlue, Face::Small, 1);
      }
    }
    y += bh;
    if (int(k) == lastOut) {
      if (draw) fitText(deliveryText(m), W - 18, originY + y + 3, W - 40, m.state == mesh::State::Failed ? p.red : p.secondary, Face::Small, 2);
      y += 20;
    }
  }
  if (!count && draw) fitText("No messages here yet", W / 2, H / 2 - 20, W - 20, p.secondary, Face::Small, 1);
  return count ? y + 14 : 0;
}
void renderThread() {
  const Palette p = palette();
  const int W = screenWidth(), H = screenHeight(), view = H - kNavH - kInputH;
  for (uint8_t i = 0; i < meshLink.messageCount(); ++i)
    if (inThread(meshLink.message(i)) && meshLink.message(i).unread) meshLink.markRead(meshLink.message(i).uid);
  tft.fillScreen(p.bg);
  threadTotal = layoutThread(0, false);
  threadScroll = constrain(threadScroll, 0, max(0, threadTotal - view));
  const int origin = threadTotal <= view ? kNavH + 6 : H - kInputH - threadTotal + 8 + threadScroll;
  layoutThread(origin, true);

  // Navigation bar: translucent over the messages scrolling beneath it.
  frost(0, kNavH, p.group, theme == 0 ? 215 : 200);
  tft.drawFastHLine(0, kNavH - 1, W, p.separator);
  chevronLeft(18, 24, p.blue);
  char title[48];
  if (openDm) nodeName(openPeer, title, sizeof(title));
  else channelName(openChannel, title, sizeof(title));
  const int shown = min<int>(textW(title, Face::Bold), W - 150);
  const bool locked = openDm ? nodeLocked(openPeer) : channelLocked(openChannel);
  const int tx = (W - shown - 17) / 2;
  drawSecurity(tx, 8, locked);
  fitText(title, tx + 17, 7, W - 150, p.text, Face::Bold);
  fitText(openDm ? (locked ? "Private, end-to-end" : "Private, no public key") : (locked ? "Channel, private key" : "Channel, public"),
          W / 2, 29, W - 110, p.secondary, Face::Small, 1);
  infoIcon(W - 26, 24, p.blue, p.group);

  // Input bar.
  const int barY = H - kInputH, cy = barY + 22;
  frost(barY, kInputH, p.group, theme == 0 ? 215 : 200);
  tft.drawFastHLine(0, barY, W, p.separator);
  dot(24, cy, 16, p.bubbleIn);
  plusIcon(24, cy, 7, p.secondary);
  const int fx = 48, fw = W - fx - 54;
  roundFill(fx, cy - 17, fw, 34, 17, p.separator);
  roundFill(fx + 1, cy - 16, fw - 2, 32, 16, p.bg);
  fitText(composeDraft[0] ? composeDraft : "Message", fx + 14, cy - 9, fw - 26, composeDraft[0] ? p.text : p.secondary, Face::Body);
  dot(W - 28, cy, 17, p.blue);
  arrowUp(W - 28, cy, p.onBlue);
  roundFill(W / 2 - 50, H - 9, 100, 4, 2, p.secondary);  // home indicator: tap to go home
}

void renderShare() {
  const Palette p = palette();
  tft.fillScreen(p.group);
  navBar(pageTitle());
  const int W = screenWidth(), H = screenHeight();
  static char url[360];
  char name[32], key[64];
  channelName(channelShown, name, sizeof(name));
  keyText(meshLink.channel(channelShown), key, sizeof(key));
  if (!meshLink.channelUrl(channelShown, url, sizeof(url))) { fitText("Channel not read yet", 16, 70, W - 32, p.text, Face::Body); return; }
  const bool portrait = H >= W;
  const int side = portrait ? min(W - 40, H - 176) : H - 74;
  const int qx = portrait ? (W - side) / 2 : 14, qy = 62;
  tft.fillRect(qx - 5, qy - 5, side + 10, side + 10, 0xFFFF);
  tft.qrcode(url, qx, qy + tft.contentOffset(), side, 6);  // library call: add the status bar offset
  const int tx = portrait ? 16 : side + 30, ty = portrait ? qy + side + 14 : 62, tw = portrait ? W - 32 : W - side - 42;
  const int used = fitText(name, tx, ty, tw - 24, p.text, Face::Bold);
  drawSecurity(tx + used + 8, ty + 2, channelLocked(channelShown));
  put("Key (base64):", tx, ty + 24, p.secondary, Face::Small);
  Lines l;
  wrap(key, Face::Small, tw, l);
  drawLines(key, l, tx, ty + 44, 17, p.text, Face::Small);
}

void render() {
  loadPrefs();
  switch (page) {
    case Page::MeshHome: renderHome(); return;
    case Page::MeshThread: renderThread(); return;
    case Page::MeshShare: renderShare(); return;
    default: renderList(); return;
  }
}

// ---- actions ----
void goTo(Page next) { page = next; listOffset = 0; }
void open() {
  loadPrefs();
  userOff = false;
  if (setupPending && ready()) { startSetup(); return; }
  goTo(Page::MeshHome);
}
void edit(Field f, const char *initial) {
  field = f;
  beginEditor(EditTarget::Mesh, page == Page::MeshQuick ? Page::MeshThread : page, initial);
}
void pick(PickKind kind) {
  pickKind = kind;
  pickReturn = page;
  goTo(Page::MeshPick);
}
void applyConfirm();
// Uses the standard question box; the page underneath stays as it was.
void ask(Confirm what, const char *format, ...) {
  confirm = what;
  confirmReturn = page;
  va_list args;
  va_start(args, format);
  vsnprintf(confirmText, sizeof(confirmText), format, args);
  va_end(args);

  const bool removes = what == Confirm::DeleteChannel || what == Confirm::ClearHistory || what == Confirm::RemoveNode || what == Confirm::ResetNodes;
  const AlertButton buttons[] = {{"Cancel", []() { confirm = Confirm::None; }},
                                 {what == Confirm::Reboot ? "Restart" : removes ? "Delete" : "Apply", applyConfirm, removes ? kAlertDanger : kAlertPrimary}};
  showAlert(what == Confirm::Reboot ? "Restart radio" : removes ? "Delete" : "Apply changes", confirmText, buttons, 2);
}
void openChannelEdit(uint8_t index, bool isNew) {
  const mesh::Channel &c = meshLink.channel(index);
  editIndex = index;
  snprintf(editName, sizeof(editName), "%s", isNew ? "" : c.name);
  editRole = isNew || c.role != 1 ? mesh::Role::Secondary : mesh::Role::Primary;
  editKey = isNew ? Key::Random : Key::Keep;
  editPosition = isNew ? false : c.positionPrecision != 0;
  goTo(Page::MeshChannelEdit);
}
void radioChange(const mesh::Radio &next, const char *what) {
  pendingRadio = next;
  ask(Confirm::Lora, "%s The radio restarts. Check your local radio rules.", what);
}
void applyPick(uint8_t value) {
  mesh::Radio next = meshLink.radio();
  switch (pickKind) {
    case PickKind::Region: next.region = value; page = pickReturn; radioChange(next, "Change the region?"); return;
    case PickKind::Preset: next.preset = value; next.usePreset = true; page = pickReturn; radioChange(next, "Change the modem preset? All nodes you talk to must match."); return;
    case PickKind::Hops: next.hopLimit = value; page = pickReturn; radioChange(next, "Change the hop limit?"); return;
    case PickKind::Power: next.txPower = int8_t(value); page = pickReturn; radioChange(next, "Change transmit power? Check your antenna and limits."); return;
    case PickKind::DeviceRole: pendingRole = value; page = pickReturn; ask(Confirm::DeviceRole, "Change the device role? The radio restarts."); return;
    case PickKind::Share: case PickKind::SetupShare: posShare = value; lastPosition = 0; savePrefs(); break;
    case PickKind::Interval: posMinutes = value; savePrefs(); break;
    case PickKind::SetupRegion: draft.region = value; break;
    case PickKind::SetupPreset: draft.preset = value; break;
  }
  goTo(pickReturn);
}
void applyConfirm() {
  bool ok = true;
  const Confirm what = confirm;
  confirm = Confirm::None;
  Page next = confirmReturn;
  switch (what) {
    case Confirm::SaveChannel: {
      const mesh::Channel &c = meshLink.channel(editIndex);
      uint8_t key[32];
      uint8_t length = c.pskLen;
      memcpy(key, c.psk, sizeof(key));
      if (editKey == Key::Default) { key[0] = 1; length = 1; }
      if (editKey == Key::Random) { for (auto &b : key) b = uint8_t(esp_random()); length = 32; }
      if (editKey == Key::Custom) { memcpy(key, customKey, customLen); length = customLen; }
      ok = meshLink.writeChannel(editIndex, editRole, editName, key, length, editPosition ? sharePrecision() : 0);
      channelShown = editIndex;
      next = Page::MeshChannels;
      break;
    }
    case Confirm::DeleteChannel: ok = meshLink.writeChannel(channelShown, mesh::Role::Disabled, "", nullptr, 0, 0); next = Page::MeshChannels; break;
    case Confirm::Lora: ok = meshLink.writeLora(pendingRadio); next = Page::MeshSettings; break;
    case Confirm::DeviceRole: ok = meshLink.writeDeviceRole(pendingRole); next = Page::MeshSettings; break;
    case Confirm::Owner: ok = meshLink.writeOwner(ownerLong, ownerShort); next = Page::MeshSettings; break;
    case Confirm::Reboot: ok = meshLink.rebootRadio(); next = Page::MeshHome; break;
    case Confirm::ResetNodes: ok = meshLink.resetNodeList(); next = Page::MeshHome; break;
    case Confirm::ClearHistory: meshLink.clearMessages(); if (sdReady) SD.remove(kHistoryPath); next = Page::MeshSettings; break;
    case Confirm::RemoveNode: ok = meshLink.removeNode(nodeShown); next = Page::MeshNodes; break;
    case Confirm::Setup: applySetup(); return;
    default: break;
  }
  showNotice(ok ? "Done" : meshLink.error());
  goTo(next);
}

void finishEditor(const char *text) {
  const Field f = field;
  field = Field::None;
  switch (f) {
    case Field::Compose:
      page = Page::MeshThread;
      snprintf(composeDraft, sizeof(composeDraft), "%s", text);
      if (composeDraft[0] && sendMessage(composeDraft)) composeDraft[0] = 0;
      return;
    case Field::ChannelName: snprintf(editName, sizeof(editName), "%.11s", text); page = Page::MeshChannelEdit; return;
    case Field::ChannelKey:
      page = Page::MeshChannelEdit;
      if (decodeKey(text, customKey, customLen)) editKey = Key::Custom;
      else showNotice("Key must be base64 of 1, 16 or 32 bytes");
      return;
    case Field::LongName: case Field::ShortName: {
      const mesh::Node *me = meshLink.findNode(meshLink.localNum());
      snprintf(ownerLong, sizeof(ownerLong), "%s", f == Field::LongName ? text : (me ? me->name : ""));
      snprintf(ownerShort, sizeof(ownerShort), "%.4s", f == Field::ShortName ? text : (me ? me->shortName : ""));
      page = Page::MeshSettings;
      if (text[0]) ask(Confirm::Owner, "Set your name to %s (%s)?", ownerLong, ownerShort);
      return;
    }
    case Field::Slot: {
      mesh::Radio next = meshLink.radio();
      next.slot = uint16_t(constrain(atoi(text), 0, 511));
      page = Page::MeshSettings;
      radioChange(next, "Change the frequency slot? All nodes you talk to must match.");
      return;
    }
    case Field::SetupLong: snprintf(draftLong, sizeof(draftLong), "%.38s", text); break;
    case Field::SetupShort: snprintf(draftShort, sizeof(draftShort), "%.4s", text); break;
    case Field::SetupSlot: draft.slot = uint16_t(constrain(atoi(text), 0, 511)); break;
    case Field::SetupChannel: snprintf(draftChannel, sizeof(draftChannel), "%.11s", text); break;
    default: break;
  }
  page = Page::MeshSetup;
}

void act(Act a, uint32_t arg) {
  switch (a) {
    case Act::Connect:
      if (meshPortOpen && meshLink.link() != mesh::Link::NoRadio) { userOff = true; disconnectRadio(); }
      else { userOff = false; connectRadio(); }
      break;
    case Act::Nodes: goTo(Page::MeshNodes); break;
    case Act::IconStyle: towerIcon = !towerIcon; savePrefs(); break;
    case Act::ShareLocation: page = Page::MeshThread; shareLocation(); break;
    case Act::Channels: goTo(Page::MeshChannels); break;
    case Act::Settings: goTo(Page::MeshSettings); break;
    case Act::Thread: if (arg < threadCount) openThread(threads[arg].dm, threads[arg].peer, threads[arg].channel); break;
    case Act::NodeOpen: nodeShown = arg; nodeReturn = Page::MeshNodes; goTo(Page::MeshNode); break;
    case Act::NodeDm: openThread(true, arg, 0); break;
    case Act::NodeFavorite: { const mesh::Node *n = meshLink.findNode(arg); if (n && needReady() && !meshLink.setFavorite(arg, !n->favorite)) showNotice(meshLink.error()); break; }
    case Act::NodeIgnore: { const mesh::Node *n = meshLink.findNode(arg); if (n && needReady() && !meshLink.setIgnored(arg, !n->ignored)) showNotice(meshLink.error()); break; }
    case Act::NodeInfo: if (needReady()) showNotice(meshLink.requestUserInfo(arg) ? "Asked; the name appears when it answers" : meshLink.error()); break;
    case Act::NodePosition: if (needReady()) showNotice(meshLink.requestPosition(arg) ? "Asked for position" : meshLink.error()); break;
    case Act::NodeTrace: if (needReady() && !meshLink.traceRoute(arg)) showNotice(meshLink.error()); break;
    case Act::NodeRemove: if (needReady()) ask(Confirm::RemoveNode, "Remove this node from the radio's list?"); break;
    case Act::ChannelOpen: channelShown = arg; channelReturn = Page::MeshChannels; goTo(Page::MeshChannel); break;
    case Act::ChannelAdd: {
      if (!needReady()) break;
      uint8_t free = 0;
      for (uint8_t i = 1; i < mesh::kChannels && !free; ++i) if (!meshLink.channel(i).role) free = i;
      if (free) openChannelEdit(free, true);
      else showNotice("All 8 channels are in use");
      break;
    }
    case Act::ChannelChat: openThread(false, 0, arg); break;
    case Act::ChannelShare: page = Page::MeshShare; break;
    case Act::ChannelEdit: if (needReady()) openChannelEdit(arg, false); break;
    case Act::ChannelDelete: if (needReady()) ask(Confirm::DeleteChannel, "Delete this channel from the radio?"); break;
    case Act::EditName: edit(Field::ChannelName, editName); break;
    case Act::EditRole: if (editIndex) showNotice("Channel 0 is the primary channel"); editRole = editIndex ? mesh::Role::Secondary : mesh::Role::Primary; break;
    case Act::EditKey: editKey = editKey == Key::Keep ? Key::Random : editKey == Key::Random ? Key::Default : editKey == Key::Default ? Key::Keep : Key::Random; break;
    case Act::EditCustomKey: edit(Field::ChannelKey, ""); break;
    case Act::EditPosition: editPosition = !editPosition; break;
    case Act::EditSave:
      if (!editName[0] && editRole != mesh::Role::Primary) { showNotice("Give the channel a name"); break; }
      ask(Confirm::SaveChannel, "Save channel %u '%s' to the radio?%s", editIndex, editName, editKey == Key::Keep ? "" : " Its key changes.");
      break;
    case Act::Setup: if (needReady()) startSetup(); break;
    case Act::LongName: if (needReady()) { const mesh::Node *me = meshLink.findNode(meshLink.localNum()); edit(Field::LongName, me ? me->name : ""); } break;
    case Act::ShortName: if (needReady()) { const mesh::Node *me = meshLink.findNode(meshLink.localNum()); edit(Field::ShortName, me ? me->shortName : ""); } break;
    case Act::Region: if (needReady()) pick(PickKind::Region); break;
    case Act::Preset: if (needReady()) pick(PickKind::Preset); break;
    case Act::Slot: if (needReady()) edit(Field::Slot, ""); break;
    case Act::Hops: if (needReady()) pick(PickKind::Hops); break;
    case Act::Power: if (needReady()) pick(PickKind::Power); break;
    case Act::DeviceRole: if (needReady()) pick(PickKind::DeviceRole); break;
    case Act::Share: pick(PickKind::Share); break;
    case Act::Interval: pick(PickKind::Interval); break;
    case Act::ToggleAuto: autoConnect = !autoConnect; savePrefs(); break;
    case Act::ToggleNotify: notify = !notify; savePrefs(); break;
    case Act::Announce: if (needReady()) showNotice(meshLink.requestUserInfo(mesh::kBroadcast) ? "Name sent to the mesh" : meshLink.error()); break;
    case Act::Reboot: if (needReady()) ask(Confirm::Reboot, "Restart the radio?"); break;
    case Act::ResetNodes: if (needReady()) ask(Confirm::ResetNodes, "Forget every node the radio has heard, including favorites?"); break;
    case Act::ClearHistory: ask(Confirm::ClearHistory, "Delete all messages on this device and the SD card?"); break;
    case Act::SetupRegion: pick(PickKind::SetupRegion); break;
    case Act::SetupPreset: pick(PickKind::SetupPreset); break;
    case Act::SetupShare: pick(PickKind::SetupShare); break;
    case Act::SetupSlot: edit(Field::SetupSlot, ""); break;
    case Act::SetupLong: edit(Field::SetupLong, draftLong); break;
    case Act::SetupShort: edit(Field::SetupShort, draftShort); break;
    case Act::SetupChannel: edit(Field::SetupChannel, draftChannel); break;
    case Act::SetupKey: draftKey = draftKey == Key::Keep ? Key::Random : draftKey == Key::Random ? Key::Default : Key::Keep; break;
    case Act::SetupApply: ask(Confirm::Setup, "Send these settings to the radio? Region %s. It may restart. Check local radio rules.", optionName(kRegions, draft.region)); break;
    case Act::SetupSkip: finishSetup(); break;
    case Act::Pick: applyPick(uint8_t(arg)); break;
    case Act::Quick: page = Page::MeshThread; if (needReady() && arg < sizeof(kQuick) / sizeof(kQuick[0])) sendMessage(kQuick[arg]); break;
    case Act::Apply: applyConfirm(); break;
    case Act::Cancel: confirm = Confirm::None; goTo(confirmReturn); break;
    default: break;
  }
}

void back() {
  switch (page) {
    case Page::MeshHome: page = appReturn; return;
    case Page::MeshThread: goTo(openDm ? Page::MeshDirect : Page::MeshChannels); return;
    case Page::MeshNode: if (nodeReturn == Page::MeshThread) page = Page::MeshThread; else goTo(nodeReturn); return;
    case Page::MeshChannel: if (channelReturn == Page::MeshThread) page = Page::MeshThread; else goTo(channelReturn); return;
    case Page::MeshChannelEdit: goTo(Page::MeshChannels); return;
    case Page::MeshShare: goTo(Page::MeshChannel); return;
    case Page::MeshPick: goTo(pickReturn); return;
    case Page::MeshQuick: page = Page::MeshThread; return;
    case Page::MeshSetup: finishSetup(); return;
    default: goTo(Page::MeshHome); return;
  }
}
void touchThread(int x, int y) {
  const int W = screenWidth(), H = screenHeight();
  if (y < kNavH) {
    if (x < 100) back();
    else if (x >= W - 60) {
      if (openDm) { nodeShown = openPeer; nodeReturn = Page::MeshThread; goTo(Page::MeshNode); }
      else { channelShown = openChannel; channelReturn = Page::MeshThread; goTo(Page::MeshChannel); }
    }
    return;
  }
  if (y >= H - kInputH) {
    if (x < 46) goTo(Page::MeshQuick);
    else if (x >= W - 52 && composeDraft[0]) { if (needReady() && sendMessage(composeDraft)) composeDraft[0] = 0; }
    else if (needReady()) edit(Field::Compose, composeDraft);
    return;
  }
  dragging = true;
  dragStartY = y;
  dragStartScroll = threadScroll;
}
// Called every touch poll: drags the open conversation.
void track(bool down, int x, int y) {
  (void)x;
  if (!dragging) return;
  if (page != Page::MeshThread) { dragging = false; return; }
  static uint32_t drawnAt = 0;
  const int view = screenHeight() - kNavH - kInputH;
  const int next = constrain(dragStartScroll + y - dragStartY, 0, max(0, threadTotal - view));
  if (next != threadScroll && (!down || millis() - drawnAt >= 40)) { drawnAt = millis(); threadScroll = next; screenDirty = true; }
  if (!down) dragging = false;
}
void touch(int16_t x, int16_t y) {
  const int W = screenWidth(), H = screenHeight();
  if (page == Page::MeshThread) { touchThread(x, y); return; }
  if (y < kNavH) {
    if (x < 100) back();
    else if (x >= W - 60 && page == Page::MeshChannels) act(Act::ChannelAdd, 0);
    else if (x >= W - 60 && page == Page::MeshDirect) goTo(Page::MeshNodes);
    return;
  }
  if (page == Page::MeshShare) return;
  if (page == Page::MeshHome) {
    if (y >= 56 && y < 104) act(x < W / 2 ? Act::Connect : Act::Settings, 0);
    else if (y >= 148 && y < 148 + 3 * homeRowHeight()) {
      const int row = (y - 148) / homeRowHeight();
      goTo(row == 0 ? Page::MeshChannels : row == 1 ? Page::MeshDirect : Page::MeshNodes);
    }
    return;
  }
  build();
  const uint8_t rows = visibleRows();
  if (!scrollLists && y >= H - 52) {
    if (x < 90) listOffset = listOffset >= rows ? listOffset - rows : 0;
    else if (x > W - 90 && listOffset + rows < itemCount) listOffset += rows;
    return;
  }
  const int top = kNavH + 6;
  if (y < top || (y - top) / meshRowHeight() >= rows) return;
  const unsigned index = listOffset + (y - top) / meshRowHeight();
  if (index < itemCount && items[index].act != Act::None) act(items[index].act, items[index].arg);
}

// ---- status bar icon ----
// Green when a packet from another node arrived in the last 15 minutes.
bool heardRecently() {
  constexpr uint32_t kWindow = 900;
  if (meshLink.meshHeardAt() && millis() - meshLink.meshHeardAt() < kWindow * 1000UL) return true;
  const uint32_t now = nowEpoch();
  if (!now) return false;
  for (uint8_t i = 0; i < meshLink.nodeCount(); ++i) {  // the radio's own record, from before we connected
    const mesh::Node &n = meshLink.node(i);
    if (n.id != meshLink.localNum() && n.lastHeard && n.lastHeard + kWindow > now && n.lastHeard < now + kWindow) return true;
  }
  return false;
}
uint8_t statusState() {  // 0 hidden (no radio), 1 quiet, 2 heard
  if (!meshPortOpen || !ready()) return 0;
  return heardRecently() ? 2 : 1;
}
void drawStatusIcon(int x, int y) {
  const uint8_t state = statusState();
  if (!state) return;
  loadPrefs();
  const uint16_t color = state == 2 ? C_GOOD : C_ALERT;
  if (towerIcon) drawTower(x, y - 1, 14, color);
  else drawLogo(x, y + 1, 11, 1.1f, color);
}

// ---- radio low power ----
// Settings > Power > Low power mode switches the radio's Bluetooth off, and back on when the
// mode ends. Light sleep is not used: a sleeping radio cannot hear the wired link.
void applyLowPower(uint32_t now) {
  if (!ready() || !readyAt || now - readyAt < 4000 || setupPending) return;
  const mesh::Radio &r = meshLink.radio();
  const uint32_t me = meshLink.localNum();
  if (!r.btKnown) return;
  if (lowPowerMode && r.btEnabled && lowPowerNode != me) {
    if (!meshLink.writeBluetooth(false)) return;
    lowPowerNode = me;
    savePrefs();
    showNotice("Low power: radio Bluetooth off (radio restarts)");
  } else if (!lowPowerMode && lowPowerNode == me) {
    if (!r.btEnabled && !meshLink.writeBluetooth(true)) return;
    lowPowerNode = 0;
    savePrefs();
    showNotice("Radio Bluetooth back on (radio restarts)");
  }
}

// ---- background work, called every loop ----
void poll() {
  loadPrefs();
  loadHistory();
  const uint32_t now = millis();
  if (autoConnect && !userOff && (!meshPortOpen || meshLink.link() == mesh::Link::NoRadio) && int32_t(now - nextConnect) >= 0) {
    nextConnect = now + 60000;
    connectRadio();
  }
  if (!meshPortOpen) return;
  meshLink.poll(now);
  const bool mine = page >= Page::MeshHome && page <= Page::MeshConfirm;
  if (ready()) {
    if (!readyAt) {
      readyAt = now ? now : 1;
      if (meshLink.localNum() != setupDoneFor) {
        setupPending = true;
        if (page == Page::MeshHome) startSetup();
        else showNotice("New radio found: open Meshtastic to set it up");
        screenDirty = true;
      }
    }
    // Give the radio this screen's GPS as its own position, so it needs no GPS of its own. The packet is
    // addressed to the radio itself and is not transmitted. The radio may then send its position on any
    // channel that allows it, so while sharing is off this waits until no channel does.
    static uint32_t ownAt = 0;
    if (gpsHasFix && !gpsPositionRejected && !setupPending && now - readyAt > 15000 && (!ownAt || now - ownAt >= 30000) &&
        (!lastPosition || now - lastPosition >= 11000) && (posShare || !anyChannelSharesPosition())) {
      ownAt = now ? now : 1;
      meshLink.sendOwnPosition(lastGpsPoint.latE6 * 10, lastGpsPoint.lonE6 * 10, gpsNavigation.altitudeMeters(), gpsNavigation.satellites(), nowEpoch());
    }
    // Position sharing from this device's GPS, on the primary channel.
    if (posShare && gpsHasFix && !setupPending && meshLink.channel(0).role && now - readyAt > 60000 &&
        (!lastPosition || now - lastPosition >= posMinutes * 60000UL) && now - ownAt >= 11000) {  // the radio takes one position per 10 s
      lastPosition = now ? now : 1;
      sendMyPosition(mesh::kBroadcast, 0, sharePrecision());
    }
    applyLowPower(now);
  }
  const uint32_t epoch = nowEpoch();
  if (epoch)
    for (uint8_t i = 0; i < meshLink.messageCount(); ++i) {
      const mesh::Message &m = meshLink.message(i);
      if (!m.epoch && m.at) meshLink.fillEpoch(m.uid, epoch - (now - m.at) / 1000);
    }
  saveNewMessages();
  for (uint8_t i = 0; i < meshLink.messageCount(); ++i) {
    const mesh::Message &m = meshLink.message(i);
    if (m.uid <= lastNotifiedUid) continue;
    lastNotifiedUid = m.uid;
    if (m.outgoing || !m.at) continue;
    if (page == Page::MeshThread && inThread(m)) continue;
    if (notify) {
      char who[32], words[48], text[64];
      nodeName(m.from, who, sizeof(who));
      plain(m.text, words, sizeof(words), "?");
      snprintf(text, sizeof(text), "%.20s: %.38s", who, words);
      showNotice(text);
      screenDirty = true;
    }
  }
  if (meshLink.revision() != lastRevision) {
    static uint32_t drawnAt = 0;
    if (mine && page != Page::MeshShare && !touchGuard.engaged() && now - drawnAt > 1000) {
      drawnAt = now;
      lastRevision = meshLink.revision();
      screenDirty = true;
    }
  }
}

}  // namespace meshui
