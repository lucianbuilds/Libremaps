#pragma once
// "A heavy task is running" flag for the top-bar spinner. Code that blocks for more than a
// moment (downloads, chat requests, searches) holds a Busy::Scope. The sketch sets `frame` to a
// function that draws one spinner frame, and long loops call Busy::tick() so it keeps turning.
#include <stdint.h>

namespace Busy {
inline volatile uint8_t depth = 0;
inline void (*frame)() = nullptr;
inline bool active() { return depth > 0; }
inline void tick() {
  if (depth && frame) frame();
}
struct Scope {
  Scope() {
    ++depth;
    tick();
  }
  ~Scope() {
    if (depth) --depth;
  }
  Scope(const Scope &) = delete;
  Scope &operator=(const Scope &) = delete;
};
}  // namespace Busy
