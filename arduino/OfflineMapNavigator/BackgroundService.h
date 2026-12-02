#pragma once
#include <Arduino.h>

// Cooperative, single-threaded service. Hooks must not touch SD, display, view
// state, or navigation state: callers can be halfway through an operation.
namespace BackgroundService {
using Hook = void (*)(void *);
void setHook(Hook hook, void *context = nullptr);
void run();
}
