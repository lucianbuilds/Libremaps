// Drawing primitives for the Meshtastic app: iOS-like palette, fonts, icons, bubbles and
// frosted bars. Included early by OfflineMapNavigator.cpp so the status bar and the home
// screen can use the same icons. Coordinates are app coordinates (below the status bar).
namespace meshui {

uint16_t rgb8(uint8_t r, uint8_t g, uint8_t b) { return rgbNearest(r, g, b); }

struct Palette {
  uint16_t bg, group, card, text, secondary, separator, blue, onBlue, bubbleIn, bubbleInText, green, yellow, red;
};
// Settings theme: Light (0), Night (1), Red (2). Red keeps every color red for night vision.
Palette palette() {
  if (theme == 0)
    return {0xFFFF, C_BG, C_CARD, C_TEXT, C_MUTED, C_LINE, C_BLUE, 0xFFFF, C_NEUTRAL, C_TEXT, C_GOOD, C_ACCENT, C_ALERT};
  if (theme == 1)
    return {0x0000, 0x0000, rgb8(33, 32, 33), 0xFFFF, rgb8(142, 142, 147), rgb8(58, 56, 58), rgb8(0, 122, 255), 0xFFFF,
            rgb8(38, 38, 41), 0xFFFF, rgb8(48, 209, 88), rgb8(255, 214, 10), rgb8(255, 69, 58)};
  return {0x0000, 0x0000, rgb8(32, 0, 0), rgb8(220, 0, 0), rgb8(130, 0, 0), rgb8(70, 0, 0), rgb8(150, 0, 0), rgb8(255, 120, 100),
          rgb8(40, 0, 0), rgb8(220, 0, 0), rgb8(170, 0, 0), rgb8(255, 50, 0), rgb8(255, 0, 0)};
}

// ---- text ----
enum class Face : uint8_t { Body, Bold, Title, Small };
#if CONFIG_BOARD_PROFILE == 1
const lgfx::IFont *faceFont(Face f) {
  switch (f) {
    case Face::Body: return &lgfx::fonts::FreeSans9pt7b;
    case Face::Bold: return &lgfx::fonts::FreeSansBold9pt7b;
    case Face::Title: return &lgfx::fonts::FreeSansBold12pt7b;
    default: return &lgfx::fonts::Font2;
  }
}
int textW(const char *s, Face f) {
  tft.setFont(faceFont(f));
  tft.setTextSize(1);
  return tft.textWidth(s);
}
void put(const char *s, int x, int y, uint16_t color, Face f) {  // y = top of the line
  tft.setFont(faceFont(f));
  tft.setTextSize(1);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(color);
  tft.lgfx::LGFXBase::drawString(s, x, y + tft.contentOffset());
  tft.setFont(&lgfx::fonts::Font0);
}
#else
uint8_t faceFont(Face f) { return f == Face::Title ? 4 : 2; }
int textW(const char *s, Face f) { return tft.textWidth(s, faceFont(f)); }
void put(const char *s, int x, int y, uint16_t color, Face f) {
  tft.setTextColor(color);
  tft.drawString(s, x, y, faceFont(f));
}
#endif
// Draws text cut to `width` with "...". align: 0 left, 1 centered on x, 2 right edge at x.
int fitText(const char *s, int x, int y, int width, uint16_t color, Face f, uint8_t align = 0) {
  if (width <= 0) return 0;
  char out[100];
  snprintf(out, sizeof(out), "%s", s);
  if (textW(out, f) > width) {
    size_t n = strlen(out);
    while (n) {
      out[--n] = 0;
      char trial[104];
      snprintf(trial, sizeof(trial), "%s...", out);
      if (textW(trial, f) <= width) { snprintf(out, sizeof(out), "%s", trial); break; }
    }
  }
  const int w = textW(out, f);
  put(out, align == 1 ? x - w / 2 : align == 2 ? x - w : x, y, color, f);
  return w;
}

// ---- shapes ----
void line(int x0, int y0, int x1, int y1, float r, uint16_t c) {
#if CONFIG_BOARD_PROFILE == 1
  const int o = tft.contentOffset();
  tft.drawWideLine(x0, y0 + o, x1, y1 + o, r, c);
#else
  tft.drawLine(x0, y0, x1, y1, c);
  tft.drawLine(x0 + 1, y0, x1 + 1, y1, c);
#endif
}
void roundFill(int x, int y, int w, int h, int r, uint16_t c) {
#if CONFIG_BOARD_PROFILE == 1
  tft.fillSmoothRoundRect(x, y + tft.contentOffset(), w, h, r, c);
#else
  tft.fillRoundRect(x, y, w, h, r, c);
#endif
}
void dot(int x, int y, int r, uint16_t c) {
#if CONFIG_BOARD_PROFILE == 1
  tft.fillSmoothCircle(x, y + tft.contentOffset(), r, c);
#else
  tft.fillCircle(x, y, r, c);
#endif
}

// ---- icons ----
// Meshtastic mark "/ /\": a slash followed by a peak. Width is 1.5 times the height.
void drawLogo(int x, int y, int h, float r, uint16_t c) {
  line(x, y + h, x + h / 2, y, r, c);
  line(x + h / 2, y + h, x + h, y, r, c);
  line(x + h, y, x + h * 3 / 2, y + h, r, c);
}
// Cell tower: a mast with an antenna dot and two arcs of waves on each side. About 18 x h.
void drawTower(int x, int y, int h, uint16_t c) {
  const int cx = x + 9, cy = y + h / 3;
  line(cx - h / 4, y + h, cx, cy, 0.6f, c);
  line(cx + h / 4, y + h, cx, cy, 0.6f, c);
  line(cx - h / 8, y + h * 3 / 4, cx + h / 8, y + h * 3 / 4, 0.6f, c);
  dot(cx, cy, 2, c);
  for (int deg = -40; deg <= 40; deg += 8) {
    const float a = deg * 0.017453292519943295f;
    for (int radius = h / 2 - 1; radius <= h * 3 / 4; radius += h / 4 + 1) {
      const int dx = lroundf(radius * cosf(a)), dy = lroundf(radius * sinf(a));
      tft.fillRect(cx + dx, cy + dy, 1, 1, c);
      tft.fillRect(cx - dx, cy + dy, 1, 1, c);
    }
  }
}
// Padlock, 11 x 14. Locked: green and closed. Unlocked: yellow with the shackle swung open.
void drawSecurity(int x, int y, bool locked) {
  const Palette p = palette();
  const uint16_t c = locked ? p.green : p.yellow;
  const int sx = locked ? x + 2 : x + 6;
  line(sx, y + 6, sx, y + 3, 0.8f, c);
  line(sx, y + 3, sx + 2, y + 1, 0.8f, c);
  line(sx + 2, y + 1, sx + 4, y + 1, 0.8f, c);
  line(sx + 4, y + 1, sx + 6, y + 3, 0.8f, c);
  line(sx + 6, y + 3, sx + 6, y + (locked ? 6 : 4), 0.8f, c);
  roundFill(x, y + 6, 11, 8, 2, c);
}
void chevronLeft(int cx, int cy, uint16_t c) {
  line(cx + 4, cy - 8, cx - 4, cy, 1.4f, c);
  line(cx - 4, cy, cx + 4, cy + 8, 1.4f, c);
}
void chevronRight(int cx, int cy, uint16_t c) {
  line(cx - 2, cy - 5, cx + 3, cy, 0.9f, c);
  line(cx + 3, cy, cx - 2, cy + 5, 0.9f, c);
}
void checkMark(int cx, int cy, uint16_t c) {
  line(cx - 7, cy, cx - 2, cy + 5, 1.2f, c);
  line(cx - 2, cy + 5, cx + 7, cy - 6, 1.2f, c);
}
void plusIcon(int cx, int cy, int s, uint16_t c) {
  line(cx - s, cy, cx + s, cy, 1.1f, c);
  line(cx, cy - s, cx, cy + s, 1.1f, c);
}
void arrowUp(int cx, int cy, uint16_t c) {
  line(cx, cy + 8, cx, cy - 7, 1.4f, c);
  line(cx - 6, cy - 1, cx, cy - 7, 1.4f, c);
  line(cx + 6, cy - 1, cx, cy - 7, 1.4f, c);
}
void infoIcon(int cx, int cy, uint16_t c, uint16_t bg) {
  dot(cx, cy, 11, c);
  dot(cx, cy, 9, bg);
  dot(cx, cy - 4, 2, c);
  roundFill(cx - 1, cy - 1, 3, 8, 1, c);
}
void composeIcon(int cx, int cy, uint16_t c) {
  line(cx - 9, cy - 6, cx + 1, cy - 6, 0.9f, c);
  line(cx - 9, cy - 6, cx - 9, cy + 9, 0.9f, c);
  line(cx - 9, cy + 9, cx + 6, cy + 9, 0.9f, c);
  line(cx + 6, cy + 9, cx + 6, cy, 0.9f, c);
  line(cx - 3, cy + 3, cx + 9, cy - 9, 1.5f, c);
}
void gearIcon(int cx, int cy, uint16_t c, uint16_t bg) {
  for (int i = 0; i < 8; ++i) {
    const float a = i * 0.7853981633974483f;
    line(cx, cy, cx + lroundf(9 * cosf(a)), cy + lroundf(9 * sinf(a)), 1.6f, c);
  }
  dot(cx, cy, 7, c);
  dot(cx, cy, 3, bg);
}
void starIcon(int cx, int cy, uint16_t c) {
  int px[10], py[10];
  for (int i = 0; i < 10; ++i) {
    const float a = (i * 36 - 90) * 0.017453292519943295f;
    const float r = i & 1 ? 3.2f : 7.5f;
    px[i] = cx + lroundf(r * cosf(a));
    py[i] = cy + lroundf(r * sinf(a));
  }
  for (int i = 0; i < 10; ++i) tft.fillTriangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], c);
}
void avatar(int cx, int cy, int r, const char *initials, uint16_t fill, uint16_t ink) {
  dot(cx, cy, r, fill);
  fitText(initials, cx, cy - 8, 2 * r - 4, ink, Face::Small, 1);
}

// Message bubble: 18 pt corners and, on the last message of a group, a tail toward the sender.
void bubbleShape(int x, int y, int w, int h, uint16_t c, bool tail, bool outgoing) {
  roundFill(x, y, w, h, min(18, h / 2), c);
  if (!tail) return;
  // A curved horn: its outer edge sweeps down to a tip and its underside curves back in.
  constexpr int kRows = 16;
  for (int dy = 0; dy < kRows && dy < h; ++dy) {
    const float out = 10.0f - sqrtf(max(0.0f, 100.0f - float((10 - min(dy, 10)) * (10 - min(dy, 10)))));
    const float u = float(14 - min(dy, 14)) / 14.0f;
    const int right = lroundf(min(6.0f, out));
    const int left = dy ? lroundf(2.0f - 16.0f * sqrtf(max(0.0f, 1.0f - u * u))) : -2;
    const int yy = y + h - 1 - dy;
    if (outgoing) tft.drawFastHLine(x + w + left, yy, right - left + 1, c);
    else tft.drawFastHLine(x - right - 1, yy, right - left + 1, c);
  }
}

// Translucent bar: blurs what is already drawn in the band and tints it.
void frost(int y, int h, uint16_t tint, uint8_t alpha) {
#if CONFIG_BOARD_PROFILE == 1
  constexpr int kMaxW = 480, kMaxH = 68, kR = 5;
  static lgfx::rgb888_t *pixels = nullptr;
  if (!pixels) pixels = (lgfx::rgb888_t *)ps_malloc(sizeof(lgfx::rgb888_t) * kMaxW * kMaxH);
  const int w = min<int>(screenWidth(), kMaxW);
  if (!pixels || h > kMaxH || h <= 0) { tft.fillRect(0, y, w, h, tint); return; }
  const int o = tft.contentOffset();
  tft.readRect(0, y + o, w, h, pixels);
  static lgfx::rgb888_t strip[kMaxW];
  auto blur = [](lgfx::rgb888_t *first, int count, int step) {
    for (int i = 0; i < count; ++i) strip[i] = first[i * step];
    int r = 0, g = 0, b = 0, n = 0;
    for (int i = 0; i <= kR && i < count; ++i) { r += strip[i].r; g += strip[i].g; b += strip[i].b; ++n; }
    for (int i = 0; i < count; ++i) {
      lgfx::rgb888_t &out = first[i * step];
      out.r = r / n; out.g = g / n; out.b = b / n;
      const int add = i + kR + 1, drop = i - kR;
      if (add < count) { r += strip[add].r; g += strip[add].g; b += strip[add].b; ++n; }
      if (drop >= 0) { r -= strip[drop].r; g -= strip[drop].g; b -= strip[drop].b; --n; }
    }
  };
  for (int row = 0; row < h; ++row) blur(pixels + row * w, w, 1);
  for (int col = 0; col < w; ++col) blur(pixels + col, h, w);
  const int tr = (tint >> 11) * 255 / 31, tg = ((tint >> 5) & 63) * 255 / 63, tb = (tint & 31) * 255 / 31;
  for (int i = 0; i < w * h; ++i) {
    pixels[i].r = (pixels[i].r * (255 - alpha) + tr * alpha) / 255;
    pixels[i].g = (pixels[i].g * (255 - alpha) + tg * alpha) / 255;
    pixels[i].b = (pixels[i].b * (255 - alpha) + tb * alpha) / 255;
  }
  tft.pushImage(0, y + o, w, h, pixels);
#else
  (void)alpha;
  tft.fillRect(0, y, screenWidth(), h, tint);
#endif
}

}  // namespace meshui
