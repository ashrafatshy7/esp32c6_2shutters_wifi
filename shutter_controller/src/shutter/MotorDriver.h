#pragma once
// How a shutter's motor is actually moved (the relays; a fake in the host tests).

#include <stdint.h>

#include "../core/Types.h"

namespace sc {

class MotorDriver {
 public:
  virtual ~MotorDriver() = default;

  virtual bool begin() = 0;
  virtual void command(MotorCommand cmd, uint32_t nowMs) = 0;
  virtual void loop(uint32_t nowMs) { (void)nowMs; }

  // millis() at which the most recent command took effect at the motor, or 0
  // while it is still pending (relay dead time). Used to keep the position
  // estimate in step with the real motor.
  virtual uint32_t effectiveAtMs() const = 0;
  // Direction the motor is currently powered in (as far as the driver knows).
  virtual Direction activeDirection() const = 0;
};

}  // namespace sc
