#include "System.h"

#include <Arduino.h>

#include "Log.h"
#include "Types.h"

namespace sc {
namespace {
bool gPending = false;
uint32_t gAtMs = 0;
const char* gReason = "";
bool gFactoryReset = false;
}  // namespace

void System::scheduleRestart(uint32_t delayMs, const char* reason) {
  const uint32_t at = millis() + delayMs;
  if (gPending && !timeReached(gAtMs, at)) return;  // an earlier restart is already scheduled
  gPending = true;
  gAtMs = at;
  gReason = reason ? reason : "";
  SC_LOGI("system", "Restart in %lu ms (%s)", static_cast<unsigned long>(delayMs), gReason);
}

bool System::restartPending() { return gPending; }
bool System::restartDue(uint32_t nowMs) { return gPending && timeReached(nowMs, gAtMs); }
const char* System::restartReason() { return gReason; }

void System::scheduleFactoryReset(const char* reason) {
  gFactoryReset = true;
  scheduleRestart(500, reason);
}

bool System::factoryResetPending() { return gFactoryReset; }

}  // namespace sc
