#pragma once
// Two relays per motor: one for UP, one for DOWN. Each relay has its own on-level,
// so high- and low-level trigger modules can be mixed.
//  * Interlock: the two relays are never on together (break before make).
//  * Dead time: when reversing, both stay off for dead_time_ms first.
//  * Watchdog: a relay is never left on longer than maxOnMs, whatever happens.

#include "../config/Config.h"
#include "MotorDriver.h"

namespace sc {

class RelayMotorDriver : public MotorDriver {
 public:
  void configure(const RelayConfig& cfg, uint32_t maxOnMs, const char* name);
  // New reverse delay and safety limit, effective immediately.
  void setTiming(uint16_t deadTimeMs, uint32_t maxOnMs) {
    cfg_.deadTimeMs = deadTimeMs;
    maxOnMs_ = maxOnMs;
  }
  bool begin() override;
  void command(MotorCommand cmd, uint32_t nowMs) override;
  void loop(uint32_t nowMs) override;
  uint32_t effectiveAtMs() const override { return effectiveAt_; }
  Direction activeDirection() const override { return active_; }

 private:
  void drive(Direction d, uint32_t nowMs);
  void write(int8_t pin, bool activeHigh, bool on);
  void writeUp(bool on) { write(cfg_.upPin, cfg_.upActiveHigh, on); }
  void writeDown(bool on) { write(cfg_.downPin, cfg_.downActiveHigh, on); }

  RelayConfig cfg_{};
  uint32_t maxOnMs_ = 0;
  const char* name_ = "";
  Direction active_ = Direction::None;
  Direction wanted_ = Direction::None;
  bool pending_ = false;
  uint32_t offSinceMs_ = 0;
  uint32_t onSinceMs_ = 0;
  uint32_t effectiveAt_ = 0;
};

}  // namespace sc
