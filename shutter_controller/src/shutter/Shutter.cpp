#include "Shutter.h"

#include <math.h>

namespace sc {
namespace {

constexpr float kOpen = 100.0f;
constexpr float kClosed = 0.0f;
constexpr float kPositionTolerance = 0.5f;  // percent

float clampPct(float p) { return p < kClosed ? kClosed : p > kOpen ? kOpen : p; }

int8_t dirOf(MotorCommand c) { return static_cast<int8_t>(directionOf(c)); }

}  // namespace

void Shutter::begin(uint8_t index, const ShutterConfig* cfg, MotorDriver* driver, float position, uint32_t nowMs) {
  index_ = index;
  cfg_ = cfg;
  driver_ = driver;
  position_ = clampPct(position);
  seg_ = Segment{0, nowMs, position_};
  pending_ = false;
  goal_ = Goal::None;
  updateRevision();
}

uint32_t Shutter::travelMs(int8_t dir) const {
  const uint32_t t = dir > 0 ? cfg_->travelUpMs : cfg_->travelDownMs;
  return t ? t : 1;
}

float Shutter::positionAt(uint32_t t) const {
  if (seg_.dir == 0) return seg_.from;
  const int32_t dt = static_cast<int32_t>(t - seg_.sinceMs);
  if (dt <= 0) return seg_.from;
  const float moved = kOpen * static_cast<float>(dt) / static_cast<float>(travelMs(seg_.dir));
  return clampPct(seg_.from + seg_.dir * moved);
}

void Shutter::issue(MotorCommand cmd, uint32_t nowMs) {
  driver_->command(cmd, nowMs);
  pending_ = true;
  pendingDir_ = dirOf(cmd);
}

bool Shutter::alreadyAt(ShutterAction action, uint32_t nowMs) const {
  if (!idle()) return false;  // moving (or about to): a command may still change that
  const float cur = positionAt(nowMs);
  if (action == ShutterAction::Open) return cur >= kOpen - kPositionTolerance;
  if (action == ShutterAction::Close) return cur <= kClosed + kPositionTolerance;
  return false;
}

bool Shutter::command(ShutterAction action, float position, uint32_t nowMs) {
  if (action == ShutterAction::SetPosition) {
    const float p = clampPct(position);
    if (p >= kOpen - kPositionTolerance) action = ShutterAction::Open;
    else if (p <= kClosed + kPositionTolerance) action = ShutterAction::Close;
  }
  // Already fully open / fully closed and still: leave the relays alone.
  if (alreadyAt(action, nowMs)) return false;

  switch (action) {
    case ShutterAction::Open:
      goal_ = Goal::Endpoint;
      target_ = kOpen;
      issue(MotorCommand::Up, nowMs);
      break;
    case ShutterAction::Close:
      goal_ = Goal::Endpoint;
      target_ = kClosed;
      issue(MotorCommand::Down, nowMs);
      break;
    case ShutterAction::Stop:
      goal_ = Goal::None;
      issue(MotorCommand::Stop, nowMs);
      break;
    case ShutterAction::SetPosition: {
      const float p = clampPct(position);  // strictly between the ends (see above)
      const float cur = positionAt(nowMs);
      const int8_t moving = pending_ ? pendingDir_ : seg_.dir;
      if (fabsf(p - cur) < kPositionTolerance) {
        goal_ = Goal::None;
        if (moving != 0) issue(MotorCommand::Stop, nowMs);
        break;
      }
      const MotorCommand needed = p > cur ? MotorCommand::Up : MotorCommand::Down;
      goal_ = Goal::Position;
      target_ = p;
      if (moving != dirOf(needed)) issue(needed, nowMs);
      break;
    }
  }
  loop(nowMs);
  return true;
}

void Shutter::setKnownPosition(float position, uint32_t nowMs) {
  const float p = clampPct(position);
  seg_ = Segment{seg_.dir, nowMs, p};
  position_ = p;
  updateRevision();
}

void Shutter::loop(uint32_t nowMs) {
  driver_->loop(nowMs);

  if (pending_) {
    const uint32_t eff = driver_->effectiveAtMs();
    if (eff != 0 && timeReached(nowMs, eff)) {
      seg_ = Segment{pendingDir_, eff, positionAt(eff)};
      pending_ = false;
    }
  }
  position_ = positionAt(nowMs);
  if (!pending_ && seg_.dir != 0) handleGoal(nowMs);
  updateRevision();
}

void Shutter::handleGoal(uint32_t nowMs) {
  const int8_t dir = seg_.dir;
  if (goal_ == Goal::Position) {
    const float remaining = dir > 0 ? target_ - position_ : position_ - target_;
    if (remaining <= 0.0f) {
      goal_ = Goal::None;
      issue(MotorCommand::Stop, nowMs);
    }
    return;
  }

  // Moving towards an end position (Open/Close, or no goal).
  const float end = dir > 0 ? kOpen : kClosed;
  if (position_ != end) return;
  const float distance = dir > 0 ? kOpen - seg_.from : seg_.from - kClosed;
  const uint32_t reachedAt = seg_.sinceMs + static_cast<uint32_t>(distance * travelMs(dir) / kOpen);
  if (timeReached(nowMs, reachedAt + cfg_->endOverrunMs)) {
    // Run a little longer than computed so the shutter really reaches its end.
    goal_ = Goal::None;
    issue(MotorCommand::Stop, nowMs);
  }
}

Shutter::Motion Shutter::motion() const {
  const int8_t d = pending_ ? pendingDir_ : seg_.dir;
  return d > 0 ? Motion::Opening : d < 0 ? Motion::Closing : Motion::Idle;
}

uint8_t Shutter::positionPercent() const { return static_cast<uint8_t>(lroundf(position_)); }

const char* Shutter::stateName() const {
  switch (motion()) {
    case Motion::Opening: return "opening";
    case Motion::Closing: return "closing";
    case Motion::Idle: break;
  }
  const uint8_t p = positionPercent();
  if (p >= 100) return "open";
  if (p == 0) return "closed";
  return "stopped";
}

void Shutter::updateRevision() {
  const int pct = positionPercent();
  const Motion m = motion();
  if (pct != lastReportedPct_ || m != lastReportedMotion_) {
    lastReportedPct_ = pct;
    lastReportedMotion_ = m;
    ++revision_;
  }
}

}  // namespace sc
