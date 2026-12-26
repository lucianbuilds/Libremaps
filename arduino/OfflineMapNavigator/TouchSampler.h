#pragma once
// Reads the touch panel every 10 ms on the other processor core, so a finger is seen while
// the main loop is drawing or waiting for the SD card. The main loop takes the samples in
// order, each with the time it was read, and runs the same gesture code as before.
#include <Arduino.h>
#include "Perf.h"

template <class Panel> class TouchSampler {
 public:
  using Result = typename Panel::Result;
  struct Sample { Result result; uint16_t x, y; uint32_t at; };
  explicit TouchSampler(Panel &panel) : panel_(panel) {}
  bool begin(const volatile uint8_t *rotation, bool swap, bool invertX, bool invertY) {
    rotation_ = rotation; swap_ = swap; invertX_ = invertX; invertY_ = invertY;
    return xTaskCreatePinnedToCore(run, "touch", 4096, this, 3, nullptr, 0) == pdPASS;
  }
  bool take(Sample &out) {
    portENTER_CRITICAL(&lock_);
    const bool any = count_ != 0;
    if (any) { out = ring_[head_]; head_ = (head_ + 1) % kSize; --count_; }
    portEXIT_CRITICAL(&lock_);
    return any;
  }
  // True when the next sample is also a finger on the glass, so the one in hand is out of date.
  bool nextIsPressed() {
    portENTER_CRITICAL(&lock_);
    const bool pressed = count_ && ring_[head_].result == Result::Pressed;
    portEXIT_CRITICAL(&lock_);
    return pressed;
  }
  // True when any sample not taken yet is a finger on the glass.
  bool pressWaiting() {
    portENTER_CRITICAL(&lock_);
    bool pressed = false;
    for (uint8_t i = 0; i < count_ && !pressed; ++i) pressed = ring_[(head_ + i) % kSize].result == Result::Pressed;
    portEXIT_CRITICAL(&lock_);
    return pressed;
  }

 private:
  static constexpr uint8_t kSize = 64;
  static void run(void *self) { static_cast<TouchSampler *>(self)->loop(); }
  void loop() {
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
      Sample s{Result::Released, 0, 0, 0};
      if (Perf::fingerAt(s.x, s.y)) s.result = Result::Pressed;
      else s.result = panel_.read(s.x, s.y, *rotation_, swap_, invertX_, invertY_);
      s.at = millis();
      push(s);
      vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
  }
  void push(const Sample &s) {
    portENTER_CRITICAL(&lock_);
    // Keep the first and the latest of a run without a finger. A long press while the loop is
    // busy keeps its start and its latest position.
    const uint8_t last = (head_ + count_ + kSize - 1) % kSize, before = (head_ + count_ + kSize - 2) % kSize;
    const bool run = count_ >= 2 && ring_[last].result == s.result && ring_[before].result == s.result;
    if ((run && (s.result != Result::Pressed || count_ > 32)) || count_ == kSize) ring_[last] = s;
    else { ring_[(head_ + count_) % kSize] = s; ++count_; }
    portEXIT_CRITICAL(&lock_);
  }
  Panel &panel_;
  const volatile uint8_t *rotation_ = nullptr;
  bool swap_ = false, invertX_ = false, invertY_ = false;
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  Sample ring_[kSize]{};
  uint8_t head_ = 0, count_ = 0;
};
