// Bike app entry point: includes its parts, or stands in for them on boards without the memory for it.
// Included from OfflineMapNavigator.cpp after TrailsUI.h. BikeHooks.h declares what WorkoutUI.h calls.
#pragma once
#if CONFIG_BOARD_PROFILE == 1
#include "BikeTrails.h"
#include "BikeMap.h"
#include "BikeUI.h"
#else
namespace bike {
void open() {}
bool riding() { return false; }
void openOnTrail() {}
void onFix(uint32_t, const GeoPoint &) {}
void poll(uint32_t) {}
void render() {}
void press(int, int) {}
void track(bool, int, int) {}
void applySearch(const char *) {}
}  // namespace bike
#endif
