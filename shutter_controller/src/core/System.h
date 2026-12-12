#pragma once
// Deferred restart / factory reset: lets a web or MQTT handler answer first;
// the application performs it from its main loop.

#include <stdint.h>

namespace sc {

class System {
 public:
  static void scheduleRestart(uint32_t delayMs, const char* reason);
  static bool restartPending();
  static bool restartDue(uint32_t nowMs);
  static const char* restartReason();
  // Restart and erase all settings and positions first.
  static void scheduleFactoryReset(const char* reason);
  static bool factoryResetPending();
};

}  // namespace sc
