// Assistant app screens: conversation list (Page::ChatHome), one conversation (Page::Chat),
// conversation actions (Page::ChatActions) and setup (Page::ChatSetup).
// Conversations are saved on the SD card by ChatStore.h after every message.
// Included by OfflineMapNavigator.cpp after the drawing helpers.

namespace mathui { void openChatMath(); }
namespace chatui {
int16_t homeScroll = 0;  // conversation list: pixels scrolled from the top
Page pressPage = Page::Chat;  // page a touch started on; a tap only counts on that page
int16_t scroll = 0;  // pixels scrolled up from the newest message
bool pressing = false, dragging = false;
int16_t x0 = 0, y0 = 0, lastY = 0;
uint32_t lastDraw = 0;
enum class MicState : uint8_t { Idle, Recording, Processing };
MicState micState = MicState::Idle;
bool micWork = false;
char micNote[64];  // microphone state line shown above the message bar
uint16_t currentId = 0;  // saved conversation that is open; 0 = a new, unsaved one
char currentTitle[32];
uint16_t actionId = 0;  // conversation chosen in the list
char actionTitle[32];
void openHome();
void saveCurrent();

constexpr int kLineHeight = 18, kHeader = 44, kFooter = 56;
struct Line { uint8_t msg; uint16_t start, end; };
Line lines[900];
int lineCount = 0;

void emit(uint8_t msg, int start, int end) {
  if (end > start && lineCount < 900) lines[lineCount++] = Line{msg, (uint16_t)start, (uint16_t)end};
}
// Word-wraps text into lines no wider than maxW pixels (font 2).
void wrap(uint8_t msg, const char *t, int maxW) {
  tft.setTextSize(1);
  const int spaceW = tft.textWidth(" ", 2);
  int i = 0, lineStart = 0, lineEnd = 0, lineW = 0;
  while (t[i]) {
    if (t[i] == '\n') { emit(msg, lineStart, lineEnd); ++i; lineStart = lineEnd = i; lineW = 0; continue; }
    if (t[i] == ' ') { ++i; if (!lineW) lineStart = i; continue; }
    int e = i;
    while (t[e] && t[e] != ' ' && t[e] != '\n') ++e;
    char buf[40];
    const int wl = min(e - i, 39);
    memcpy(buf, t + i, wl);
    buf[wl] = 0;
    const int w = tft.textWidth(buf, 2);
    if (lineW && lineW + spaceW + w > maxW) { emit(msg, lineStart, lineEnd); lineStart = i; lineW = 0; }
    if (w > maxW) {  // a word wider than the bubble: split it
      const int chunk = max<int>(4, maxW / 9);
      while (e - i > chunk) { emit(msg, i, i + chunk); i += chunk; }
      lineStart = i; lineW = 0; lineEnd = i;
      continue;
    }
    lineW += (lineW ? spaceW : 0) + w;
    lineEnd = e;
    i = e;
  }
  emit(msg, lineStart, lineEnd);
}

bool unanswered() { return Chat::count && Chat::messages[Chat::count - 1].user; }

void render() {
  tft.setTextDatum(TL_DATUM);
  tft.fillScreen(C_BG);
  const int W = screenWidth(), H = screenHeight();
  const int viewTop = kHeader + 4, viewBottom = H - kFooter - (Chat::error[0] || micNote[0] ? 20 : 0) - 4;
  const int maxW = W - 56;
  lineCount = 0;
  const int total = Chat::count + (Chat::busy || Chat::pending ? 1 : 0);
  // Lay out every message, then draw from the newest upward.
  static uint16_t firstLine[Chat::kMaxMessages + 1], lineTotal[Chat::kMaxMessages + 1];
  for (int m = 0; m < Chat::count; ++m) {
    firstLine[m] = (uint16_t)lineCount;
    wrap((uint8_t)m, Chat::messages[m].text, maxW - 16);
    lineTotal[m] = (uint16_t)(lineCount - firstLine[m]);
  }
  int y = viewBottom + scroll;
  int contentHeight = 0;
  for (int m = total - 1; m >= 0; --m) {
    const bool thinking = m == Chat::count;
    const int rows = thinking ? 1 : max<int>(1, lineTotal[m]);
    const bool drawable = thinking || lineTotal[m] > 0;
    const int h = rows * kLineHeight + 14;
    y -= h;
    contentHeight += h + 8;
    const bool user = !thinking && Chat::messages[m].user;
    int bw = 60;
    if (thinking) bw = 110;
    else if (drawable) for (int k = 0; k < rows; ++k) {
      const Line &ln = lines[firstLine[m] + k];
      char buf[120];
      snprintf(buf, sizeof(buf), "%.*s", (int)min<int>(ln.end - ln.start, 118), Chat::messages[m].text + ln.start);
      bw = max<int>(bw, (int)tft.textWidth(buf, 2) + 20);
    }
    const int bx = user ? W - 10 - bw : 10;
    if (y + h > viewTop && y < viewBottom) {
      cardBox(bx, y, bw, h, user ? C_BLUE : C_CARD, 12);
      tft.setTextColor(inkOn(user ? C_BLUE : C_CARD));
      if (thinking) tft.drawString(Chat::busy ? "Thinking..." : "Sending...", bx + 10, y + 7, 2);
      else if (drawable) for (int k = 0; k < rows; ++k) {
        const Line &ln = lines[firstLine[m] + k];
        char buf[120];
        snprintf(buf, sizeof(buf), "%.*s", (int)min<int>(ln.end - ln.start, 118), Chat::messages[m].text + ln.start);
        tft.drawString(buf, bx + 10, y + 7 + k * kLineHeight, 2);
      }
    }
    y -= 8;
  }
  if (!Chat::count && !Chat::busy && !Chat::pending) {
    tft.setTextColor(C_TEXT);
    tft.drawCentreString("Ask me anything", W / 2, H / 2 - 50, 4);
    tft.setTextColor(C_MUTED);
    tft.drawCentreString(Chat::custom() ? "Using your own server" : "Free service, no account needed", W / 2, H / 2 - 14, 2);
    tft.drawCentreString("Messages are sent over the internet.", W / 2, H / 2 + 8, 2);
    tft.drawCentreString("Do not share private information.", W / 2, H / 2 + 26, 2);
  }
  // Header and footer cover any overflow.
  tft.fillRect(0, 0, W, viewTop, C_BG);
  tft.fillRect(0, viewBottom, W, H - viewBottom, C_BG);
  tft.setTextColor(C_TEXT);
  backButton("Chats");
  headerTitle(currentTitle[0] ? currentTitle : "New chat", 62);
  roundedButton(W - 66, 8, 56, 32, "Setup");
  if (contentHeight > viewBottom - viewTop && scroll < contentHeight - (viewBottom - viewTop)) {
    tft.setTextColor(C_MUTED);
    tft.drawCentreString("drag down for older", W / 2, viewTop + 2, 1);
  }
  const int fy = H - kFooter + 4;
  if (Chat::error[0] || micNote[0]) {
    tft.setTextColor(Chat::error[0] ? C_ALERT : C_MUTED);
    drawFittedText(Chat::error[0] ? Chat::error : micNote, 12, fy - 22, W - 24, 2);
  }
  const bool retry = unanswered() && !Chat::pending && !Chat::busy;
  roundedButton(10, fy, 52, 44, micState == MicState::Recording ? "Stop" : "Mic", micState == MicState::Recording ? C_ALERT : C_CARD);
  roundedButton(66, fy, 58, 44, "Math");
  roundedButton(128, fy, W - 138 - (retry ? 78 : 0), 44, "Type a message...");
  if (retry) roundedButton(W - 82, fy, 72, 44, "Retry", C_GOOD);
}

void renderSetup() {
  pageHeader("Assistant setup");
  const int rowH = listRowHeight();
  char text[120];
  snprintf(text, sizeof(text), "Service: %s", Chat::custom() ? "Your own server" : "Free (no account)");
  roundedButton(10, 50, screenWidth() - 20, rowH - 4, text);
  if (!Chat::custom()) roundedButton(10, 50 + rowH, screenWidth() - 20, rowH - 4, "Use OpenAI (API key)");
  if (Chat::custom()) {
    snprintf(text, sizeof(text), "Address: %s", Chat::settings.url);
    roundedButton(10, 50 + rowH, screenWidth() - 20, rowH - 4, "");
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(text, 20, 50 + rowH + 12, screenWidth() - 40, 2);
    snprintf(text, sizeof(text), "Model: %s", Chat::settings.model[0] ? Chat::settings.model : "(server default)");
    roundedButton(10, 50 + 2 * rowH, screenWidth() - 20, rowH - 4, "");
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(text, 20, 50 + 2 * rowH + 12, screenWidth() - 40, 2);
    snprintf(text, sizeof(text), "API key: %s", Chat::settings.key[0] ? "set (hidden)" : "none");
    roundedButton(10, 50 + 3 * rowH, screenWidth() - 20, rowH - 4, "");
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(text, 20, 50 + 3 * rowH + 12, screenWidth() - 40, 2);
  }
  tft.setTextColor(C_MUTED, C_BG);
  const int ny = 50 + (Chat::custom() ? 4 : 2) * rowH + 6;
  drawFittedText(Chat::custom() ? "Any OpenAI-compatible server: Ollama," : "Free tier: about one reply per 45 s,", 12, ny, screenWidth() - 24, 2);
  drawFittedText(Chat::custom() ? "LM Studio, or a hosted API. The key is" : "short chats. Your words go to", 12, ny + 20, screenWidth() - 24, 2);
  drawFittedText(Chat::custom() ? "stored in flash, readable on the device." : "text.pollinations.ai, unencrypted at rest.", 12, ny + 40, screenWidth() - 24, 2);
}

int maxScroll() {
  // Recomputed in render(); a generous bound keeps dragging simple.
  int total = 0;
  for (int m = 0; m < Chat::count; ++m) total += (int)(strlen(Chat::messages[m].text) / 28 + 2) * kLineHeight + 22;
  return max(0, total - (screenHeight() - kHeader - kFooter - 24));
}

void submit(const char *text);
void startMic() {
  if (micState == MicState::Recording) { voice.micStop(); snprintf(micNote, sizeof(micNote), "Stopping..."); return; }
  if (micState != MicState::Idle) return;
  Chat::error[0] = 0;
  if (!voice.micStart(touchWire, 8)) {
    snprintf(micNote, sizeof(micNote), "%s", voice.error()[0] ? voice.error() : "Microphone unavailable");
    return;
  }
  micState = MicState::Recording;
  snprintf(micNote, sizeof(micNote), "Listening... tap Stop when done");
}
// Saves a recording as a voice note on SD. Returns true when written.
bool saveNote(const int16_t *pcm, uint32_t samples, char *name, size_t size) {
  if (!sdReady) return false;
  NetFetch::ensureDirectory("/voice");
  snprintf(name, size, "/voice/note-%lu.wav", (unsigned long)(millis() / 1000));
  File f = SD.open(name, FILE_WRITE);
  if (!f) return false;
  uint8_t header[44];
  Chat::wavHeader(header, samples);
  const bool ok = f.write(header, 44) == 44 && f.write((const uint8_t *)pcm, samples * 2) == samples * 2;
  f.close();
  return ok;
}
// Called every loop pass: follows the recording, then turns it into text.
void micPoll() {
  if (micState == MicState::Recording) {
    if (voice.micRecording()) {
      static uint32_t lastNote = 0;
      if (millis() - lastNote > 400) {
        lastNote = millis();
        const int bars = (int)min<uint32_t>(10, voice.micLevel() / 800);
        char level[16] = "..........";
        for (int i = 0; i < bars; ++i) level[i] = '#';
        snprintf(micNote, sizeof(micNote), "Listening [%s] tap Stop", level);
        if (page == Page::Chat) screenDirty = true;
      }
      return;
    }
    micState = MicState::Processing;
    snprintf(micNote, sizeof(micNote), "Working on your voice...");
    screenDirty = true;
    micWork = false;
    return;
  }
  if (micState != MicState::Processing) return;
  if (!micWork) { micWork = true; return; }  // let "Working..." reach the screen first
  micWork = false;
  uint32_t samples = 0;
  int16_t *pcm = voice.micData(samples);
  micState = MicState::Idle;
  if (!pcm || samples < 6000) {
    snprintf(micNote, sizeof(micNote), "Too short; hold on a little longer");
    voice.micRelease();
    screenDirty = true;
    return;
  }
  char words[Chat::kMaxText];
  if (Chat::custom()) {
    if (Chat::transcribe(pcm, samples, words, sizeof(words))) { micNote[0] = 0; submit(words); }
    else micNote[0] = 0;  // the reason is in Chat::error
  } else {
    char name[40];
    if (saveNote(pcm, samples, name, sizeof(name))) snprintf(micNote, sizeof(micNote), "Voice note saved: %s", name);
    else snprintf(micNote, sizeof(micNote), "Recorded, but no SD card to save it");
    snprintf(Chat::error, sizeof(Chat::error), "Speech to text needs your own server (Setup)");
  }
  voice.micRelease();
  screenDirty = true;
}

void tapChat(int x, int y) {
  const int W = screenWidth(), H = screenHeight();
  if (y < kHeader) {
    if (x < 80) { openHome(); return; }
    if (x >= W - 66) { page = Page::ChatSetup; return; }
    return;
  }
  if (y >= H - kFooter) {
    if (Chat::busy || Chat::pending) return;
    const bool retry = unanswered();
    if (x < 64) { startMic(); return; }
    if (x < 126) { mathui::openChatMath(); return; }
    if (retry && x >= W - 82) { Chat::pending = true; Chat::error[0] = 0; return; }
    if (!WifiLink::connected()) { showNotice("Join a Wi-Fi network first"); return; }
    beginEditor(EditTarget::Chat, Page::Chat, "");
  }
}
void tapSetup(int x, int y) {
  if (y < 48 && x < 100) { openHome(); return; }
  const int rowH = listRowHeight();
  if (y < 50) return;
  const int row = (y - 50) / rowH;
  if (row == 0) {
    if (Chat::custom()) { Chat::settings.url[0] = 0; saveSettings(); }
    else beginEditor(EditTarget::ChatUrl, Page::ChatSetup, "http://192.168.1.10:11434/v1");
  } else if (!Chat::custom() && row == 1) {
    // OpenAI's API: pay-per-use with a key from platform.openai.com (separate from a ChatGPT login).
    snprintf(Chat::settings.url, sizeof(Chat::settings.url), "https://api.openai.com/v1");
    snprintf(Chat::settings.model, sizeof(Chat::settings.model), "gpt-4o-mini");
    snprintf(Chat::settings.stt, sizeof(Chat::settings.stt), "whisper-1");
    saveSettings();
    beginEditor(EditTarget::ChatKey, Page::ChatSetup, "");
  } else if (Chat::custom() && row == 1) beginEditor(EditTarget::ChatUrl, Page::ChatSetup, Chat::settings.url);
  else if (Chat::custom() && row == 2) beginEditor(EditTarget::ChatModel, Page::ChatSetup, Chat::settings.model);
  else if (Chat::custom() && row == 3) beginEditor(EditTarget::ChatKey, Page::ChatSetup, "");
}
// ---- conversation list and actions ---------------------------------------------------
constexpr int kHomeTop = 50;
int homeMax() {
  const int content = (ChatStore::count + 1) * listRowHeight();
  return max(0, content - (screenHeight() - kHomeTop - 14));
}
// Conversation list: scrolls by dragging.
void renderHome() {
  tft.fillScreen(C_BG);
  const int rowH = listRowHeight(), W = screenWidth(), H = screenHeight();
  const int total = ChatStore::count + 1;
  homeScroll = (int16_t)constrain((int)homeScroll, 0, homeMax());
  for (int i = 0; i < total; ++i) {
    const int y = kHomeTop + i * rowH - homeScroll;
    if (y + rowH <= kHomeTop || y >= H - 12) continue;
    if (i == 0) { roundedButton(10, y, W - 20, rowH - 4, "+ New chat"); continue; }
    const auto &e = ChatStore::entries[i - 1];
    roundedButton(10, y, W - 70, rowH - 4, "");
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(e.title, 20, y + (rowH - 4) / 2 - 8, W - 90, 2);
    roundedButton(W - 56, y, 46, rowH - 4, "");
    for (int dot = -1; dot <= 1; ++dot) tft.fillCircle(W - 33 + dot * 8, y + (rowH - 4) / 2, 2, C_TEXT);
  }
  if (!ChatStore::count) {
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString("Conversations are saved here", 12, kHomeTop + rowH + 8, 2);
  }
  // The header covers rows scrolled under it.
  tft.fillRect(0, 0, W, kHomeTop - 2, C_BG);
  tft.fillRect(0, H - 12, W, 12, C_BG);
  tft.setTextColor(C_TEXT, C_BG);
  tft.setTextDatum(TL_DATUM);
  backButton(appReturn == Page::Home ? "Home" : "Back");
  headerTitle("Assistant", 62);
  roundedButton(W - 66, 8, 56, 32, "Setup");
  if (homeMax() > 0) {  // scroll position marker
    const int track = H - 12 - kHomeTop, thumb = max(24, track * track / (track + homeMax()));
    tft.fillRoundRect(W - 5, kHomeTop + (track - thumb) * homeScroll / homeMax(), 3, thumb, 1, C_MUTED);
  }
}
void tapHome(int x, int y) {
  if (y < 48 && x < 100) { page = appReturn; return; }
  if (y < 48 && x >= screenWidth() - 66) { page = Page::ChatSetup; return; }
  const int total = ChatStore::count + 1;
  if (y < kHomeTop || y >= screenHeight() - 12) return;
  const unsigned i = (y - kHomeTop + homeScroll) / listRowHeight();
  if (i >= (unsigned)total) return;
  if (i == 0) {
    Chat::clear();
    currentId = 0;
    currentTitle[0] = 0;
    micNote[0] = 0;
    scroll = 0;
    page = Page::Chat;
    return;
  }
  const auto &e = ChatStore::entries[i - 1];
  if (x >= screenWidth() - 56) {
    actionId = e.id;
    snprintf(actionTitle, sizeof(actionTitle), "%s", e.title);
    listOffset = 0;
    page = Page::ChatActions;
    return;
  }
  char title[32];
  if (!ChatStore::load(e.id, title, sizeof(title), sdReady)) { showNotice("Could not open that conversation"); return; }
  currentId = e.id;
  snprintf(currentTitle, sizeof(currentTitle), "%s", e.title);
  micNote[0] = 0;
  Chat::error[0] = 0;
  scroll = 0;
  page = Page::Chat;
}
void renderActions() {
  pageHeader(actionTitle);
  const int rowH = listRowHeight();
  roundedButton(10, 50, screenWidth() - 20, rowH - 4, "Open");
  roundedButton(10, 50 + rowH, screenWidth() - 20, rowH - 4, "Rename");
  roundedButton(10, 50 + 2 * rowH, screenWidth() - 20, rowH - 4, "Delete");
}
void tapActions(int x, int y) {
  if (y < 48 && x < 100) { openHome(); return; }
  if (y < 50) return;
  const int row = (y - 50) / listRowHeight();
  if (row == 0) {
    char title[32];
    if (!ChatStore::load(actionId, title, sizeof(title), sdReady)) { showNotice("Could not open that conversation"); return; }
    currentId = actionId;
    snprintf(currentTitle, sizeof(currentTitle), "%s", actionTitle);
    micNote[0] = 0;
    Chat::error[0] = 0;
    scroll = 0;
    page = Page::Chat;
  } else if (row == 1) {
    beginEditor(EditTarget::ChatRename, Page::ChatActions, actionTitle);
  } else if (row == 2) {
    confirmDanger("Delete conversation", "Its messages are removed from the SD card.", "Delete", []() {
      ChatStore::remove(actionId, sdReady);
      if (currentId == actionId) { currentId = 0; currentTitle[0] = 0; Chat::clear(); }
      openHome();
      showNotice("Conversation deleted");
    });
  }
}
void tap(int x, int y) {
  if (page == Page::Chat) tapChat(x, y);
  else if (page == Page::ChatSetup) tapSetup(x, y);
  else if (page == Page::ChatHome) tapHome(x, y);
  else if (page == Page::ChatActions) tapActions(x, y);
}
void press(int x, int y) {
  pressing = true;
  dragging = false;
  pressPage = page;
  x0 = (int16_t)x;
  y0 = lastY = (int16_t)y;
}
void track(bool down, int x, int y) {
  if (page != Page::Chat && page != Page::ChatSetup && page != Page::ChatHome && page != Page::ChatActions) { pressing = false; return; }
  if (!pressing) return;
  if (down) {
    if (page == Page::Chat && !dragging && abs(y - y0) > 10 && y0 >= kHeader && y0 < screenHeight() - kFooter) dragging = true;
    if (page == Page::ChatHome && !dragging && abs(y - y0) > 10 && y0 >= kHomeTop) dragging = true;
    if (dragging && page == Page::ChatHome) {
      homeScroll = (int16_t)constrain(homeScroll - (y - lastY), 0, homeMax());
      if (millis() - lastDraw >= 50) { lastDraw = millis(); screenDirty = true; }
    } else if (dragging) {
      scroll = (int16_t)constrain(scroll + (y - lastY), 0, maxScroll());
      if (millis() - lastDraw >= 50) { lastDraw = millis(); screenDirty = true; }
    }
    lastY = (int16_t)y;
  } else {
    pressing = false;
    if (dragging) screenDirty = true;
    else if (page == pressPage) { tap(x0, y0); screenDirty = true; }
  }
}

// Runs a queued reply request after the screen shows "Thinking..." (blocks a few seconds).
void poll() {
  if (!Chat::pending) return;
  if (!Chat::busy) {  // first pass: draw "Thinking..." before blocking
    Chat::busy = true;
    screenDirty = true;
    return;
  }
  Chat::pending = false;
  Chat::send();
  Chat::busy = false;
  saveCurrent();
  scroll = 0;
  screenDirty = true;
}
// Saves the open conversation, giving a new one an id and a title from its first message.
void saveCurrent() {
  if (!Chat::count || !sdReady) return;
  if (!currentId) {
    currentId = ChatStore::nextId(sdReady);
    snprintf(currentTitle, sizeof(currentTitle), "%.28s", Chat::messages[0].text);
    ChatStore::cleanTitle(currentTitle);
  }
  if (!ChatStore::save(currentId, currentTitle, sdReady)) showNotice("Could not save the conversation");
}
void openHome() {
  ChatStore::refresh(sdReady);
  listOffset = 0;
  homeScroll = 0;
  micNote[0] = 0;
  page = Page::ChatHome;
}
void open() {
  Chat::clear();
  currentId = 0;
  currentTitle[0] = 0;
  openHome();
}
void submit(const char *text) {
  if (!text[0]) return;
  Chat::add(true, text);
  saveCurrent();
  Chat::pending = true;
  Chat::error[0] = 0;
  scroll = 0;
}
}  // namespace chatui
