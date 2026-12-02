#pragma once
#include "Lock.h"
namespace concurrency {
struct LockGuard {Lock *p;explicit LockGuard(Lock *l):p(l){p->mutex.lock();}~LockGuard(){p->mutex.unlock();}};
}
