#include "BackgroundService.h"

namespace BackgroundService {
namespace {
Hook service = nullptr;
void *context = nullptr;
uint32_t lastRun = 0;
bool hasRun = false, running = false;
}
void setHook(Hook hook, void *value) {
  service = hook;
  context = value;
  hasRun = false;
}
void run() {
  if (!service || running) return;
  const uint32_t now = millis();
  if (hasRun && uint32_t(now - lastRun) < 2) return;
  lastRun = now;
  hasRun = true;
  running = true;
  service(context);
  running = false;
}
}
