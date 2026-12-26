#pragma once
// Full-color home screen icons, compiled into the program so drawing never reads the card.
// Artwork: tools/app_icons/*.svg, converted by tools/make_app_icons.py. Apps without an
// icon here (Meshtastic, Trails) are still drawn by drawAppSymbol().
#include <stdint.h>

namespace appicons {
constexpr int kMaxSize = 96;

// True when `symbol` (the drawAppSymbol number) has a full-color icon.
bool has(uint8_t symbol);

// Writes one row of the icon as RGB565 to `out` (room for `size` pixels) and returns how many pixels
// to skip at each end because they lie outside the rounded corner. Corner edges are mixed with `bg`.
// `red` turns the icon into shades of red for the night vision theme.
int row(uint8_t symbol, int size, int radius, int y, uint16_t bg, bool red, uint16_t *out);

// Draws the icon with its top left corner at x, y in app coordinates (below the status bar).
// Returns false, drawing nothing, when there is no icon for `symbol` or the size is out of range.
template <class Display>
bool draw(Display &display, uint8_t symbol, int x, int y, int size, int radius, uint16_t bg, bool red) {
  if (size < 8 || size > kMaxSize || !has(symbol)) return false;
  uint16_t pixels[kMaxSize];
  const bool swap = display.getSwapBytes();
  display.setSwapBytes(true);  // the rows are in the processor's byte order
  for (int line = 0; line < size; ++line) {
    const int skip = row(symbol, size, radius, line, bg, red, pixels);
    display.pushImage(x + skip, y + line + display.contentOffset(), size - 2 * skip, 1, pixels + skip);
  }
  display.setSwapBytes(swap);
  return true;
}
}  // namespace appicons
