// What the Workout app needs to know about the Bike app (BikeApp.h), which is included after it.
#pragma once
namespace bike {
constexpr uint8_t kWorkoutType = 3;  // Bike in WorkoutCore.h
constexpr bool kAvailable = CONFIG_BOARD_PROFILE == 1;
void open();
bool riding();
void openOnTrail();  // starts on trails::followLine
}  // namespace bike
