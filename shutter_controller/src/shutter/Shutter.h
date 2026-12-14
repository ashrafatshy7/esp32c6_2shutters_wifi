#pragma once
// One shutter: estimates its position from the configured travel times (up and
// down separately) and drives its motor through a MotorDriver.
// Position: 0 = closed, 100 = open (Home Assistant convention).
// Pure C++ (no Arduino dependency) so it is covered by the host tests.

#include <stdint.h>

#include "../config/Config.h"
#include "MotorDriver.h"

namespace sc {

class Shutter {
 public:
  enum class Motion : int8_t { Closing = -1, Idle = 0, Opening = 1 };

  void begin(uint8_t index, const ShutterConfig* cfg, MotorDriver* driver, float position, uint32_t nowMs);

  // A request from Home Assistant, a button, the remote...: drives the motor.
  // Returns false, without touching the relays, when the shutter is standing
  // still and already fully open (Open / position 100) or fully closed
  // (Close / position 0).
  bool command(ShutterAction action, float position, uint32_t nowMs);
  bool alreadyAt(ShutterAction action, uint32_t nowMs) const;
  // Overrides the estimated position (e.g. after a manual calibration).
  void setKnownPosition(float position, uint32_t nowMs);
  void loop(uint32_t nowMs);

  uint8_t index() const { return index_; }
  const ShutterConfig& config() const { return *cfg_; }
  float position() const { return position_; }
  uint8_t positionPercent() const;
  Motion motion() const;  // what the shutter is doing or about to do
  bool idle() const { return !pending_ && seg_.dir == 0; }
  bool hasTarget() const { return goal_ == Goal::Position; }
  float target() const { return target_; }
  // Home Assistant cover state: opening, closing, open, closed or stopped.
  const char* stateName() const;
  // Incremented on every visible change (state or whole-percent position).
  uint32_t revision() const { return revision_; }

 private:
  enum class Goal : uint8_t { None, Endpoint, Position };
  struct Segment {
    int8_t dir;  // +1 opening, -1 closing, 0 still
    uint32_t sinceMs;
    float from;
  };

  float positionAt(uint32_t t) const;
  uint32_t travelMs(int8_t dir) const;
  void issue(MotorCommand cmd, uint32_t nowMs);
  void handleGoal(uint32_t nowMs);
  void updateRevision();

  uint8_t index_ = 0;
  const ShutterConfig* cfg_ = nullptr;
  MotorDriver* driver_ = nullptr;

  Segment seg_{0, 0, 0.0f};
  bool pending_ = false;  // a motor command has not taken effect yet
  int8_t pendingDir_ = 0;
  Goal goal_ = Goal::None;
  float target_ = 0.0f;

  float position_ = 0.0f;
  uint32_t revision_ = 0;
  int lastReportedPct_ = -1;
  Motion lastReportedMotion_ = Motion::Idle;
};

}  // namespace sc
