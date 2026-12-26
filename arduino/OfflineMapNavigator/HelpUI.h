// Help (Settings > Help): eight topics, each with common questions that expand to an explanation.
// Included by OfflineMapNavigator.cpp after the other app UIs.
//   Page::HelpHome   the eight topics (a normal list: scrolls or pages, see Settings > General)
//   Page::HelpTopic  one topic's questions; tap a question to open or close its answer, drag to scroll

namespace help {
struct Faq {
  const char *q, *a;
};
struct Topic {
  const char *name;
  const Faq *faqs;
  uint8_t count;
};

static const Faq kGps[] = {
    {"No satellite icon in the top bar",
     "The icon only shows once the board hears data from a GPS receiver. Check the receiver has power, and that its TX wire goes to the board's receive pin (Settings > GPS > GPS receiver setup)."},
    {"The satellite icon is red",
     "Red means the receiver is talking to the board but has no trusted position yet. Go outside with a clear view of the sky and wait. It turns green when a fix is locked."},
    {"It takes a long time to get a fix",
     "A cold start can take several minutes, longer if the receiver was off for days or moved far. Indoors, in a vehicle with a metal roof or under heavy tree cover it may never lock."},
    {"My position jumps around",
     "Look at the bars next to the green icon: one bar means few satellites. Settings > GPS > GPS signal shows satellites and HDOP (lower is better). Move away from tall buildings."},
    {"The clock shows the wrong time",
     "Time comes from GPS first, then from Wi-Fi. Set your time zone in Settings > General, or turn on Auto time zone and join Wi-Fi once."},
};
static const Faq kSd[] = {
    {"It says there is no SD card",
     "Power off, reseat the microSD card and start again. Use a FAT32 card; 32 GB or smaller is the safest."},
    {"The map says there is nothing to load",
     "The card needs a top-level maps folder with the index and the map packs made by the Map Builder. Copy the whole folder, not just one file."},
    {"Weather, chats or workouts are not saved",
     "They are stored on the card: weather in /weather, chats in /chat, workouts in /workouts. Without a working card they cannot be saved."},
    {"The card seems full",
     "Camera data and weather downloads use space. Check Settings > Device information, then delete old files on a computer."},
};
static const Faq kMaps[] = {
    {"It says no map coverage here",
     "Your position is outside the areas stored on the card. Build map packs for the area with the Map Builder and copy them over."},
    {"The map is slow to redraw",
     "Turn off layers you do not need (Maps menu > Layers), lower the map detail in Map settings, or zoom in a step."},
    {"How do I leave the map?",
     "Tap the grey bar at the bottom centre of the screen, or press the BOOT button. Both always go to the home screen."},
    {"Search finds nothing",
     "Offline search only knows what is in the map packs. When Wi-Fi is on, the Search page shows a Search Online button."},
    {"I get no camera warnings",
     "Download camera data in Settings > Apps > Maps > Camera data download (needs Wi-Fi), and check camera warnings are on in Settings > Apps > Driving."},
};
static const Faq kWifi[] = {
    {"It will not connect to my network",
     "Check the password. The board uses 2.4 GHz Wi-Fi only. A phone hotspot must be set to 2.4 GHz; Settings > Wi-Fi > Phone hotspot has the steps."},
    {"What does Auto connect do?",
     "When no network is joined, the board scans every 20 seconds and joins the strongest network it has saved. Turn it off in Settings > Wi-Fi. If you disconnect yourself it stays off until you join something."},
    {"What is the spinning circle by the clock?",
     "It shows that something slow is running, such as a download, a search or a chat reply. It goes away when the task is done."},
    {"Wi-Fi freezes or drops at the start",
     "Joining can take a few seconds. If it keeps failing, raise Connect timeout in Settings > Wi-Fi, and move closer to the router."},
    {"Update check fails",
     "It needs Wi-Fi with internet and a correct clock. Join a network, wait for the clock to set, and try again from Device information."},
};
static const Faq kDriving[] = {
    {"Speed shows two dashes",
     "The speed needs a green satellite icon (a fix). Standing still can also show a dash while the receiver settles."},
    {"No spoken camera warnings",
     "Check the Sound button on the Driving screen is on, voice clips exist in the card's audio folder, and camera warnings are on in Settings > Apps > Driving."},
    {"I cannot reset the trip",
     "The reset is only allowed when the vehicle has stopped and the GPS speed is fresh. Tap Reset trip twice to confirm."},
    {"Start the device on the Driving screen",
     "Use Settings > Autostart. Turn it on and pick Driving. It opens once the device has finished starting up."},
};
static const Faq kDevice[] = {
    {"The battery percentage looks wrong",
     "It is an estimate from the battery voltage and moves while charging or under load. It settles a few minutes after unplugging."},
    {"The screen is frozen",
     "Wait a few seconds: some tasks, such as joining Wi-Fi or loading a map, block the screen briefly. If it stays frozen, power cycle the board or press RST."},
    {"How do I save power?",
     "Turn on Low power mode in Settings > Power, turn off Wi-Fi when not needed, and lower the backlight."},
    {"Where do I see device details?",
     "Settings > Device information shows storage, memory, clock source, Wi-Fi and update status."},
};
static const Faq kApps[] = {
    {"Weather shows no forecast",
     "Join Wi-Fi and open Weather. Add cities with the plus button; each city downloads when opened. Forecasts are saved on the card for offline use."},
    {"The Assistant says the service is resting",
     "The free chat service allows about one reply every 45 seconds. Wait, or add your own server in the Assistant's Setup."},
    {"How do I graph an equation?",
     "Open Calculator, choose Graph, and type an equation such as y=2x+1, x=3 or x^2+y^2=25. Tap Plot, then tap where curves cross to read the point."},
    {"Where do workouts go?",
     "Finished workouts are saved to the card in /workouts, and rides from the Bike app in /bike. Without a card the app cannot save."},
    {"How do I record a trail?",
     "Open the Maps menu and choose New trail (record). Walk, ride or paddle, then tap the red bar on the map (or the same menu item) to stop. It is saved in the Trails app."},
    {"Where do the Trails app's trails come from?",
     "Your own recordings, hikes archived by New hike, and named trails read from the map on the card (the Trails layer of the SD Map Builder). Save a map trail to keep a copy."},
};
static const Faq kTouch[] = {
    {"Touch is not responding",
     "Give the board a moment after boot. Dirty or wet screens misread touches. Settings > Device information shows whether the touch chip is ready."},
    {"Buttons are too small",
     "Turn on Glove controls in Settings > General. Buttons and rows get larger."},
    {"How do I rotate the screen?",
     "Settings > General > Orientation. Portrait and landscape are both supported."},
    {"Lists use Prev and Next buttons",
     "Lists scroll by dragging. If you prefer buttons, turn off Scrolling lists in Settings > General."},
};

static const Topic kTopics[8] = {
    {"GPS", kGps, sizeof(kGps) / sizeof(kGps[0])},
    {"SD card", kSd, sizeof(kSd) / sizeof(kSd[0])},
    {"Maps", kMaps, sizeof(kMaps) / sizeof(kMaps[0])},
    {"Wi-Fi and online", kWifi, sizeof(kWifi) / sizeof(kWifi[0])},
    {"Driving", kDriving, sizeof(kDriving) / sizeof(kDriving[0])},
    {"Device and power", kDevice, sizeof(kDevice) / sizeof(kDevice[0])},
    {"Apps", kApps, sizeof(kApps) / sizeof(kApps[0])},
    {"Touch and display", kTouch, sizeof(kTouch) / sizeof(kTouch[0])},
};

uint8_t topic = 0;
int16_t scroll = 0;
int8_t openItem = -1;  // the expanded question, -1 for none
bool pressing = false, dragging = false;
int16_t x0 = 0, y0 = 0, lastY = 0;
uint32_t lastDraw = 0;

constexpr int kTop = 50, kLine = 18, kPad = 6;

// Word-wraps `text` into `width` pixels. Draws when draw is set. Returns the height used.
int wrapped(const char *text, int x, int y, int width, bool draw, uint16_t ink, uint16_t bg) {
  char line[96];
  int lines = 0;
  const char *p = text;
  while (*p) {
    size_t n = 0;
    const char *lastBreak = nullptr;
    size_t breakAt = 0;
    while (p[n] && n + 1 < sizeof(line)) {
      line[n] = p[n];
      line[n + 1] = 0;
      if (p[n] == ' ') {
        lastBreak = p + n;
        breakAt = n;
      }
      if (tft.textWidth(line, 2) > width) {
        if (lastBreak) n = breakAt;
        else if (n > 0) --n;
        break;
      }
      ++n;
    }
    if (n == 0) n = 1;
    line[n] = 0;
    if (draw) {
      tft.setTextColor(ink, bg);
      tft.drawString(line, x, y + lines * kLine, 2);
    }
    ++lines;
    p += n;
    while (*p == ' ') ++p;
  }
  return lines * kLine;
}

int questionHeight(const Faq &f) { return wrapped(f.q, 0, 0, screenWidth() - 64, false, 0, 0) + 16; }
int answerHeight(const Faq &f) { return wrapped(f.a, 0, 0, screenWidth() - 44, false, 0, 0) + 10; }
int totalHeight() {
  const Topic &t = kTopics[topic];
  int h = 0;
  for (uint8_t i = 0; i < t.count; ++i) h += questionHeight(t.faqs[i]) + (i == openItem ? answerHeight(t.faqs[i]) : 0) + kPad;
  return h;
}
int maxScroll() { return max(0, totalHeight() - (screenHeight() - kTop - 14)); }

void open() {
  topic = 0;
  listOffset = 0;
  page = Page::HelpHome;
}

// ---- topics list ---------------------------------------------------------------------------
void renderHome() {
  pageHeader("Help");
  const int rowH = listRowHeight();
  for (unsigned row = 0; row < listPageSize() && listOffset + row < 8; ++row)
    roundedButton(10, 50 + row * rowH, screenWidth() - 20, rowH - 4, kTopics[listOffset + row].name);
  listPager(listOffset, 8);
}
void tapHome(int x, int y) {
  if (y < 48 && x < 100) { page = Page::SystemSettings; settingsOffset = 0; return; }
  if (handlePager(x, y, listOffset, 8) || y < 50 || y >= 50 + (int)listPageSize() * listRowHeight()) return;
  const unsigned i = listOffset + (y - 50) / listRowHeight();
  if (i >= 8) return;
  topic = (uint8_t)i;
  scroll = 0;
  openItem = -1;
  page = Page::HelpTopic;
}

// ---- one topic's questions ---------------------------------------------------------------
void renderTopic() {
  tft.fillScreen(C_BG);
  const int W = screenWidth(), H = screenHeight();
  const Topic &t = kTopics[topic];
  scroll = (int16_t)constrain((int)scroll, 0, maxScroll());
  int y = kTop - scroll;
  for (uint8_t i = 0; i < t.count; ++i) {
    const int qh = questionHeight(t.faqs[i]);
    const bool open = i == openItem;
    const int ah = open ? answerHeight(t.faqs[i]) : 0;
    if (y + qh + ah > kTop && y < H - 12) {
      cardBox(8, y, W - 16, qh + ah, C_CARD);
      wrapped(t.faqs[i].q, 18, y + 8, W - 64, true, C_TEXT, C_CARD);
      tft.setTextColor(C_MUTED, C_CARD);
      tft.drawCentreString(open ? "-" : "+", W - 28, y + qh / 2 - 8, 2);
      if (open) wrapped(t.faqs[i].a, 18, y + qh - 4, W - 44, true, C_MUTED, C_CARD);
    }
    y += qh + ah + kPad;
  }
  // The header covers anything scrolled under it.
  tft.fillRect(0, 0, W, kTop - 2, C_BG);
  tft.fillRect(0, H - 12, W, 12, C_BG);
  tft.setTextColor(C_TEXT, C_BG);
  tft.setTextDatum(TL_DATUM);
  backButton("Back");
  headerTitle(t.name);
  if (maxScroll() > 0) {
    const int track = H - 12 - kTop, thumb = max(24, track * track / (track + maxScroll()));
    tft.fillRoundRect(W - 4, kTop + (track - thumb) * scroll / maxScroll(), 3, thumb, 1, C_MUTED);
  }
}
void tapTopic(int x, int y) {
  if (y < 48 && x < 100) { listOffset = 0; page = Page::HelpHome; return; }
  if (y < kTop) return;
  const Topic &t = kTopics[topic];
  int top = kTop - scroll;
  for (uint8_t i = 0; i < t.count; ++i) {
    const int h = questionHeight(t.faqs[i]) + (i == openItem ? answerHeight(t.faqs[i]) : 0);
    if (y >= top && y < top + h) {
      openItem = i == openItem ? -1 : (int8_t)i;
      return;
    }
    top += h + kPad;
  }
}
void press(int x, int y) {
  pressing = true;
  dragging = false;
  x0 = (int16_t)x;
  y0 = lastY = (int16_t)y;
}
void track(bool down, int x, int y) {
  if (page != Page::HelpTopic) { pressing = false; return; }
  if (!pressing) return;
  if (down) {
    if (!dragging && y0 >= kTop && abs(y - y0) > 10) dragging = true;
    if (dragging) {
      scroll = (int16_t)constrain(scroll - (y - lastY), 0, maxScroll());
      if (millis() - lastDraw >= 50) { lastDraw = millis(); screenDirty = true; }
    }
    lastY = (int16_t)y;
  } else {
    pressing = false;
    if (dragging) screenDirty = true;
    else { tapTopic(x0, y0); screenDirty = true; }
  }
}
}  // namespace help
