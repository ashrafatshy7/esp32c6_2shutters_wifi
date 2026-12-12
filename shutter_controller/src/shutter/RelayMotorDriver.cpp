#include "RelayMotorDriver.h"

#include <Arduino.h>

#include "../core/Log.h"

namespace sc {
namespace {
constexpr const char* kTag = "relay";
}

void RelayMotorDriver::configure(const RelayConfig& cfg, uint32_t maxOnMs, const char* name) {
  cfg_ = cfg;
  maxOnMs_ = maxOnMs;
  name_ = name;
}

void RelayMotorDriver::write(int8_t pin, bool activeHigh, bool on) {
  if (pin == kNoPin) return;
  digitalWrite(pin, (on == activeHigh) ? HIGH : LOW);
}

bool RelayMotorDriver::begin() {
  if (cfg_.upPin == kNoPin || cfg_.downPin == kNoPin) {
    SC_LOGE(kTag, "%s: relay pins are not configured", name_);
    return false;
  }
  // Set the "off" level before switching the pins to outputs, so the relays do not click at boot.
  writeUp(false);
  writeDown(false);
  pinMode(cfg_.upPin, OUTPUT);
  pinMode(cfg_.downPin, OUTPUT);
  writeUp(false);
  writeDown(false);
  active_ = wanted_ = Direction::None;
  pending_ = false;
  offSinceMs_ = millis() - cfg_.deadTimeMs;  // allow an immediate first start
  effectiveAt_ = millis() | 1u;
  SC_LOGI(kTag, "%s: UP relay GPIO %d (on %s), DOWN relay GPIO %d (on %s), dead time %u ms", name_, cfg_.upPin,
          cfg_.upActiveHigh ? "HIGH" : "LOW", cfg_.downPin, cfg_.downActiveHigh ? "HIGH" : "LOW", cfg_.deadTimeMs);
  return true;
}

void RelayMotorDriver::drive(Direction d, uint32_t nowMs) {
  // Break before make: both off first, then at most one on.
  writeUp(false);
  writeDown(false);
  if (active_ != Direction::None && d != active_) offSinceMs_ = nowMs;
  if (d == Direction::Up) writeUp(true);
  if (d == Direction::Down) writeDown(true);
  if (d != Direction::None && d != active_) onSinceMs_ = nowMs;
  active_ = d;
}

void RelayMotorDriver::command(MotorCommand cmd, uint32_t nowMs) {
  wanted_ = directionOf(cmd);
  if (wanted_ == Direction::None) {
    drive(Direction::None, nowMs);
    pending_ = false;
    effectiveAt_ = nowMs | 1u;
    return;
  }
  if (wanted_ == active_) {  // already running that way
    pending_ = false;
    effectiveAt_ = nowMs | 1u;
    return;
  }
  if (active_ != Direction::None) drive(Direction::None, nowMs);  // reversing: off first
  pending_ = true;
  effectiveAt_ = 0;
  loop(nowMs);
}

void RelayMotorDriver::loop(uint32_t nowMs) {
  if (pending_ && elapsedMs(nowMs, offSinceMs_) >= cfg_.deadTimeMs) {
    drive(wanted_, nowMs);
    pending_ = false;
    effectiveAt_ = nowMs | 1u;
  }
  if (active_ != Direction::None && maxOnMs_ && elapsedMs(nowMs, onSinceMs_) >= maxOnMs_) {
    SC_LOGW(kTag, "%s: relay on for %lu ms, switching off (safety limit)", name_, static_cast<unsigned long>(maxOnMs_));
    drive(Direction::None, nowMs);
    effectiveAt_ = nowMs | 1u;
  }
}

}  // namespace sc
