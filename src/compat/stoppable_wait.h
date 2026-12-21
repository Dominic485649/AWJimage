#pragma once
#include "stop_compat.h"
#include <chrono>
#include <condition_variable>

namespace awj::compat {
template<class Lock, class Predicate>
void stoppable_wait(std::condition_variable_any& cv, Lock& lock, stop_token stop, Predicate ready) {
#if AWJ_USE_PORTABLE_STDLIB
  // Native API 26 has no stop callbacks. Ordinary releases still notify immediately.
  while (!stop.stop_requested() && !ready())
    cv.wait_for(lock, std::chrono::milliseconds{20});
#else
  cv.wait(lock, stop, ready);
#endif
}
}
