#pragma once
#include "OfflineMapsGpsWire.h"

// Producer only: called by GPS::publishUpdate, never writes a UART or an SD.
// Consumer only: SerialModule emits the latest bounded snapshot in PROTO mode.
namespace OfflineMapsGateway {
void publish(const OfflineMapsGpsWire::Sample &sample);
bool payload(uint8_t *out,size_t capacity,uint32_t now);
bool due(uint32_t now);
void emitted(uint32_t now);
void disconnected();
}
