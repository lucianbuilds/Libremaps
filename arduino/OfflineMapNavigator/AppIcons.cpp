#include "AppIcons.h"
#include "AppIconData.h"
#include <math.h>

namespace appicons {
namespace {
const Icon *find(uint8_t symbol) {
  for (const Icon &icon : kIcons)
    if (icon.symbol == symbol) return &icon;
  return nullptr;
}

// Mixes two colors, `weight` of 256 parts from `b`.
uint16_t mix(uint16_t a, uint16_t b, int weight) {
  const int r = (a >> 11) * (256 - weight) + (b >> 11) * weight;
  const int g = ((a >> 5) & 63) * (256 - weight) + ((b >> 5) & 63) * weight;
  const int l = (a & 31) * (256 - weight) + (b & 31) * weight;
  return (uint16_t)(((r + 128) >> 8) << 11 | ((g + 128) >> 8) << 5 | ((l + 128) >> 8));
}

// Brightness as a shade of red, darkened in the middle so large light areas do not glare.
// Runs from the Red theme's tile color, so dark icons keep their outline, to its text color.
uint16_t toRed(uint16_t c) {
  const int light = ((c >> 11) * 2 * 77 + ((c >> 5) & 63) * 150 + (c & 31) * 2 * 29) >> 8;  // 0 to 62
  return (uint16_t)((3 + light * light * 24 / (62 * 62)) << 11);
}

// Any size other than the two stored ones is scaled from the large picture.
void scaledRow(const uint16_t *source, int size, int y, uint16_t *out) {
  const int step = (kLarge << 8) / size, limit = (kLarge - 1) << 8;
  int sy = y * step + step / 2 - 128;
  sy = sy < 0 ? 0 : sy > limit ? limit : sy;
  const uint16_t *top = source + (sy >> 8) * kLarge, *bottom = (sy >> 8) + 1 < kLarge ? top + kLarge : top;
  for (int x = 0; x < size; ++x) {
    int sx = x * step + step / 2 - 128;
    sx = sx < 0 ? 0 : sx > limit ? limit : sx;
    const int left = sx >> 8, right = left + 1 < kLarge ? left + 1 : left;
    out[x] = mix(mix(top[left], top[right], sx & 255), mix(bottom[left], bottom[right], sx & 255), sy & 255);
  }
}
}  // namespace

bool has(uint8_t symbol) { return find(symbol) != nullptr; }

int row(uint8_t symbol, int size, int radius, int y, uint16_t bg, bool red, uint16_t *out) {
  const Icon *icon = find(symbol);
  if (!icon) return 0;
  if (size == kSmall || size == kLarge) {
    const uint16_t *source = (size == kSmall ? icon->small : icon->large) + y * size;
    for (int x = 0; x < size; ++x) out[x] = source[x];
  } else {
    scaledRow(icon->large, size, y, out);
  }
  if (red)
    for (int x = 0; x < size; ++x) out[x] = toRed(out[x]);

  const int edge = y < size - 1 - y ? y : size - 1 - y;  // rows from the nearest of top and bottom
  if (edge >= radius) return 0;
  int skip = 0;
  const float dy = radius - edge - 0.5f;
  for (int x = 0; x < radius; ++x) {
    const float dx = radius - x - 0.5f, cover = radius - sqrtf(dx * dx + dy * dy) + 0.5f;
    if (cover >= 1) break;
    if (cover <= 0) { skip = x + 1; continue; }
    const int weight = (int)(cover * 256);
    out[x] = mix(bg, out[x], weight);
    out[size - 1 - x] = mix(bg, out[size - 1 - x], weight);
  }
  return skip;
}
}  // namespace appicons
