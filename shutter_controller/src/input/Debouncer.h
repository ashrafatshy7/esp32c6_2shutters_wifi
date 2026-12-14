#pragma once
// Software debounce for one push button: a new level is accepted once the raw
// input has stayed at it for `debounceMs`. Pure C++ (host-tested); timestamps
// are millis() values and wrap safely.

#include <stdint.h>

#include "../core/Types.h"

namespace sc {

class Debouncer {
 public:
  void reset(bool level, uint32_t nowMs) {
    raw_ = stable_ = level;
    changedMs_ = nowMs;
  }
  // Feeds the raw level. True when the debounced level changed in this call.
  bool update(bool raw, uint32_t nowMs, uint16_t debounceMs) {
    if (raw != raw_) {
      raw_ = raw;
      changedMs_ = nowMs;
      return false;
    }
    if (raw != stable_ && elapsedMs(nowMs, changedMs_) >= debounceMs) {
      stable_ = raw;
      return true;
    }
    return false;
  }
  bool stable() const { return stable_; }

 private:
  bool raw_ = false;
  bool stable_ = false;
  uint32_t changedMs_ = 0;
};

}  // namespace sc
