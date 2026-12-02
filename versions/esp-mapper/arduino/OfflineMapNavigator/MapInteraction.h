#pragma once

#include "MapTypes.h"

namespace MapInteraction {
GeoPoint panCenter(const MapView &origin, float dxPixels, float dyPixels);
GeoPoint pointAtScreen(const MapView &view, float x, float y,
                       uint16_t width, uint16_t height);
void project(const GeoPoint &point, const MapView &view, uint16_t width,
             uint16_t height, float &x, float &y);
void zoomAtScreen(MapView &view, float factor, float x, float y,
                  uint16_t width, uint16_t height, float minimum, float maximum);
}  // namespace MapInteraction
