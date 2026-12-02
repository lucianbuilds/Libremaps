#pragma once
#include <stdint.h>
#include "config.h"

// Used bytes are live graph/search allocations. Available bytes are the
// allocator's CURRENT free PSRAM, not the board's nominal total capacity.
namespace RoutingMemory {
inline bool canAllocate(uint64_t used,uint64_t requested,uint64_t available){
  return used<=CONFIG_ROUTER_MEMORY_BYTES&&requested<=CONFIG_ROUTER_MEMORY_BYTES-used&&
    available>=requested&&available-requested>=CONFIG_ROUTER_UI_RESERVE_BYTES;
}
}
