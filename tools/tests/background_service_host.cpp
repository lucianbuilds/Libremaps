#include "BackgroundService.h"
#include <cassert>
#include <cstdio>

static void count(void *raw) {
  ++*static_cast<unsigned *>(raw);
  BackgroundService::run(); // Must not recursively invoke itself.
}
int main() {
  unsigned calls=0, replacement=0;
  BackgroundService::run();
  BackgroundService::setHook(count,&calls);
  BackgroundService::run();
  assert(calls==1);
  BackgroundService::run();
  advanceMillis(1);BackgroundService::run();assert(calls==1);
  advanceMillis(1);BackgroundService::run();assert(calls==2);
  hostMillis=0xfffffffeUL;BackgroundService::run();assert(calls==3);
  hostMillis=0;BackgroundService::run();assert(calls==4);
  BackgroundService::setHook(count,&replacement);
  BackgroundService::run();assert(replacement==1&&calls==4);
  BackgroundService::setHook(nullptr);
  advanceMillis(10);BackgroundService::run();assert(replacement==1);
  puts("Background service: throttle, rollover, context, reset and recursion checks passed");
}
