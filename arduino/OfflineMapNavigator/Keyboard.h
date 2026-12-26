// The one on-screen keyboard, laid out like the iOS one: shift on the left of the third row,
// delete on its right, and 123 / ABC, a wide space bar and return along the bottom.
// Letter layout: QWERTY, QWERTZ or AZERTY (Settings > General > Keyboard, and first-time setup).
// Included by OfflineMapNavigator.cpp after the drawing helpers and MeshApp.h.

namespace kb {
enum class Layer : uint8_t { Letters, Numbers, Symbols };
enum class Shift : uint8_t { Off, Once, Lock };
Layer layer = Layer::Letters;
Shift shift = Shift::Off;
uint32_t shiftAt = 0;  // last tap on shift; a second quick tap locks capitals
uint32_t typedAt = 0;  // when the newest letter of a password was typed; 0 = every letter is hidden
constexpr uint32_t kShowLetterMs = 500;

enum : char { kShift = 1, kDelete, kLayer, kReturn, kMore };
struct Key { int16_t x, y, w, h; char code; };
constexpr uint8_t kMaxKeys = 40;
Key keys[kMaxKeys];
uint8_t keyCount = 0;

// Passwords and keys: hidden, and never capitalized.
bool secret() { return editTarget == EditTarget::WifiPassword || editTarget == EditTarget::ChatKey; }
bool exactText() {
  return secret() || editTarget == EditTarget::ChatUrl || editTarget == EditTarget::ChatModel ||
         (editTarget == EditTarget::Mesh && meshui::field == meshui::Field::ChannelKey);
}
bool numeric() {
  return editTarget == EditTarget::Mesh && (meshui::field == meshui::Field::Slot || meshui::field == meshui::Field::SetupSlot);
}
// Capitals at the start of the text and after a sentence.
void autoShift() {
  if (shift == Shift::Lock) return;
  const size_t n = strlen(editText);
  const bool start = !n || (n >= 2 && editText[n - 1] == ' ' && strchr(".?!", editText[n - 2]));
  shift = start && !exactText() ? Shift::Once : Shift::Off;
}
void begin() {
  layer = numeric() ? Layer::Numbers : Layer::Letters;
  shift = Shift::Off;
  shiftAt = typedAt = 0;
  autoShift();
}

const char *rowText(uint8_t row) {
  static const char *letters[3][3] = {{"qwertyuiop", "asdfghjkl", "zxcvbnm"},
                                      {"qwertzuiop", "asdfghjkl", "yxcvbnm"},
                                      {"azertyuiop", "qsdfghjklm", "wxcvbn'"}};
  static const char *numbers[3] = {"1234567890", "-/:;()$&@\"", ".,?!'"};
  static const char *symbols[3] = {"[]{}#%^*+=", "_\\|~<>`", ".,?!'"};
  return layer == Layer::Letters ? letters[min<uint8_t>(2, keyboardLayout)][row] : layer == Layer::Numbers ? numbers[row] : symbols[row];
}
int rowHeight() { return isPortrait() ? (gloveControls ? 58 : 50) : (gloveControls ? 48 : 46); }
int top() { return screenHeight() - 16 - 4 * rowHeight(); }

// Key cells touch each other, so a tap between two keys still counts for the nearer one.
void add(int x, int row, int w, char code) {
  if (keyCount < kMaxKeys) keys[keyCount++] = Key{(int16_t)x, (int16_t)(top() + row * rowHeight()), (int16_t)w, (int16_t)rowHeight(), code};
}
void layout() {
  keyCount = 0;
  const int W = screenWidth(), left = 3, width = W - 6;
  for (uint8_t row = 0; row < 3; ++row) {
    const char *text = rowText(row);
    const int n = strlen(text);
    if (row < 2) {
      const int cells = layer == Layer::Letters ? 10 : n, start = left + (cells - n) * width / (2 * cells);
      for (int i = 0; i < n; ++i) add(start + i * width / cells, row, width / cells, text[i]);
    } else {
      const int side = width * 3 / 20, inner = width - 2 * side;
      add(left, row, side, layer == Layer::Letters ? kShift : kMore);
      for (int i = 0; i < n; ++i) add(left + side + i * inner / n, row, inner / n, text[i]);
      add(left + width - side, row, side, kDelete);
    }
  }
  const int side = width / 4;
  add(left, 3, side, kLayer);
  add(left + side, 3, width - 2 * side, ' ');
  add(left + width - side, 3, side, kReturn);
}

const char *returnLabel() {
  switch (editTarget) {
    case EditTarget::Search: case EditTarget::WeatherCity: case EditTarget::MapSearch: case EditTarget::BikeSearch: case EditTarget::TrailSearch: return "Search";
    case EditTarget::Chat: return "Send";
    case EditTarget::Mesh: return meshui::field == meshui::Field::Compose ? "Send" : "Save";
    case EditTarget::WifiPassword: return "Join";
    default: return "Save";
  }
}
const char *title() {
  switch (editTarget) {
    case EditTarget::Weather: return "Weather note";
    case EditTarget::Search: return "Search";
    case EditTarget::WifiPassword: return "Wi-Fi password";
    case EditTarget::WeatherCity: return "City name";
    case EditTarget::Chat: return "Message";
    case EditTarget::ChatUrl: return "Server address";
    case EditTarget::ChatModel: return "Model name";
    case EditTarget::ChatKey: return "API key";
    case EditTarget::ChatRename: return "Rename chat";
    case EditTarget::TrailRename: return "Rename";
    case EditTarget::TrailSearch: case EditTarget::BikeSearch: return "Search trails";
    case EditTarget::TrailFolderNew: return "New folder";
    case EditTarget::MapSearch: return "City, trail or park";
    case EditTarget::Mesh:
      switch (meshui::field) {
        case meshui::Field::ChannelName: case meshui::Field::SetupChannel: return "Channel name";
        case meshui::Field::ChannelKey: return "Channel key";
        case meshui::Field::LongName: case meshui::Field::SetupLong: return "Long name";
        case meshui::Field::ShortName: case meshui::Field::SetupShort: return "Short name";
        case meshui::Field::Slot: case meshui::Field::SetupSlot: return "Frequency slot";
        default: return "Message";
      }
    default: return "Name";
  }
}

void shiftIcon(int cx, int cy, uint16_t ink, uint16_t back) {
  tft.fillTriangle(cx, cy - 9, cx - 9, cy + 1, cx + 9, cy + 1, ink);
  tft.fillRect(cx - 4, cy + 1, 9, 6, ink);
  if (shift == Shift::Off) {
    tft.fillTriangle(cx, cy - 6, cx - 5, cy - 1, cx + 5, cy - 1, back);
    tft.fillRect(cx - 2, cy - 1, 5, 6, back);
  }
  if (shift == Shift::Lock) tft.fillRect(cx - 4, cy + 9, 9, 2, ink);
}
void deleteIcon(int cx, int cy, uint16_t ink, uint16_t back) {
  tft.fillTriangle(cx - 11, cy, cx - 4, cy - 7, cx - 4, cy + 7, ink);
  tft.fillRoundRect(cx - 5, cy - 7, 16, 15, 2, ink);
  meshui::line(cx - 1, cy - 3, cx + 6, cy + 4, 0.8f, back);
  meshui::line(cx - 1, cy + 4, cx + 6, cy - 3, 0.8f, back);
}

// The text box: the newest lines of the text, with the cursor at the end.
void drawText() {
  static char shown[sizeof(editText)];
  const size_t n = strlen(editText);
  snprintf(shown, sizeof(shown), "%s", editText);
  if (secret()) for (size_t i = 0; i < n; ++i) if (i + 1 < n || !typedAt) shown[i] = '*';
  const int W = screenWidth(), boxTop = 48, fits = max(1, (top() - 8 - boxTop - 14) / 20);
  constexpr int kLines = 6;
  const int rows = min(fits, editTarget == EditTarget::Weather || editTarget == EditTarget::Chat || editTarget == EditTarget::Mesh ? 5 : 2);
  size_t start[kLines + 1] = {};
  int count = 1, width = 0;
  for (size_t i = 0; i < n; ++i) {
    const char one[] = {shown[i], 0};
    const int w = tft.textWidth(one, 2);
    if (width + w > W - 48) {
      if (count > kLines - 1) { memmove(start, start + 1, sizeof(size_t) * (kLines - 1)); --count; }
      start[count++] = i;
      width = 0;
    }
    width += w;
  }
  const int first = max(0, count - rows), h = rows * 20 + 14;
  cardBox(10, boxTop, W - 20, h, C_CARD);
  tft.setTextColor(C_TEXT, C_CARD);
  int endX = 22, endY = boxTop + 8;
  for (int i = first; i < count; ++i) {
    char line[sizeof(editText)];
    const size_t stop = i + 1 < count ? start[i + 1] : n;
    snprintf(line, sizeof(line), "%.*s", (int)(stop - start[i]), shown + start[i]);
    endY = boxTop + 8 + (i - first) * 20;
    tft.drawString(line, 22, endY, 2);
    endX = 22 + tft.textWidth(line, 2);
  }
  tft.fillRect(endX + 1, endY, 2, 16, C_BLUE);
}
void render() {
  pageHeader(title());
  drawText();
  layout();
  tft.fillRect(0, top() - 4, screenWidth(), screenHeight() - top() + 4, C_NEUTRAL);
  for (uint8_t i = 0; i < keyCount; ++i) {
    const Key &k = keys[i];
    const int x = k.x + 2, y = k.y + 3, w = k.w - 4, h = k.h - 6, cx = k.x + k.w / 2, cy = k.y + k.h / 2;
    const bool plain = k.code >= ' ', lit = k.code == kShift && shift != Shift::Off;
    const uint16_t fill = k.code == kReturn ? C_GOOD : plain || lit ? C_CARD : C_LINE;
    tft.fillRoundRect(x, y, w, h, 6, fill);
    homeZoneBlock(x, y, w, h);
    const uint16_t ink = k.code == kReturn ? inkOn(fill) : C_TEXT;
    if (k.code == kShift) shiftIcon(cx, cy, ink, fill);
    else if (k.code == kDelete) deleteIcon(cx, cy, ink, fill);
    else {
      char one[2] = {k.code, 0};
      if (shift != Shift::Off && layer == Layer::Letters) one[0] = (char)toupper(one[0]);
      const char *label = k.code == ' ' ? "space" : k.code == kReturn ? returnLabel() : k.code == kLayer ? (layer == Layer::Letters ? "123" : "ABC")
                        : k.code == kMore ? (layer == Layer::Numbers ? "#+=" : "123") : one;
      meshui::fitText(label, cx, cy - 8, w - 2, ink, k.code == kReturn ? meshui::Face::Bold : meshui::Face::Body, 1);
    }
  }
}
// Applies a tap. Returns true when return was pressed.
bool tap(int x, int y, size_t cap) {
  layout();
  if (y < top() - 4) return false;
  const Key *hit = nullptr;
  int best = INT32_MAX;
  for (uint8_t i = 0; i < keyCount; ++i) {
    const Key &k = keys[i];
    if (y >= k.y + k.h && k.y + k.h < top() + 4 * rowHeight()) continue;
    if (y < k.y && k.y > top()) continue;
    const int d = x < k.x ? k.x - x : x >= k.x + k.w ? x - k.x - k.w + 1 : 0;
    if (d < best) { best = d; hit = &k; }
  }
  if (!hit) return false;
  const size_t n = strlen(editText);
  switch (hit->code) {
    case kReturn: return true;
    case kShift:
      if (shift == Shift::Once && millis() - shiftAt < 400) shift = Shift::Lock;
      else shift = shift == Shift::Off ? Shift::Once : Shift::Off;
      shiftAt = millis();
      return false;
    case kLayer: layer = layer == Layer::Letters ? Layer::Numbers : Layer::Letters; return false;
    case kMore: layer = layer == Layer::Numbers ? Layer::Symbols : Layer::Numbers; return false;
    case kDelete:
      if (n) editText[n - 1] = 0;
      typedAt = 0;
      autoShift();
      return false;
    default: break;
  }
  if (n >= cap || n + 1 >= sizeof(editText)) return false;
  char c = hit->code;
  if (layer == Layer::Letters && shift != Shift::Off) c = (char)toupper(c);
  editText[n] = c;
  editText[n + 1] = 0;
  typedAt = secret() ? (millis() ? millis() : 1) : 0;
  if (c == ' ' && !exactText()) layer = Layer::Letters;
  autoShift();
  return false;
}
// Called every loop: hides the newest password letter once it has been readable for half a second.
void poll() {
  if (!typedAt || millis() - typedAt < kShowLetterMs) return;
  typedAt = 0;
  if (page == Page::Editor) screenDirty = true;
}
}  // namespace kb
