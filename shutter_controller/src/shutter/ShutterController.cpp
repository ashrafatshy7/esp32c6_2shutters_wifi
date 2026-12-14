#include "ShutterController.h"

#include <math.h>

#include "../core/Log.h"

namespace sc {
namespace {

constexpr const char* kTag = "shutter";
constexpr const char* kPosNamespace = "sc_pos";
constexpr uint32_t kLearnPressTimeoutMs = 30000;
constexpr uint32_t kLearnReleaseTimeoutMs = 3000;  // the release code follows within ~1-2 s
constexpr uint32_t kRelaySafetyMarginMs = 5000;
constexpr float kPersistStep = 0.5f;  // percent

void key(char* out, size_t cap, uint8_t i) { snprintf(out, cap, "p%u", static_cast<unsigned>(i)); }

}  // namespace

bool ShutterController::begin(AppConfig& cfg, ConfigStore& store) {
  cfg_ = &cfg;
  store_ = &store;
  prefsOk_ = prefs_.begin(kPosNamespace, false);
  if (!prefsOk_) SC_LOGE(kTag, "Cannot open NVS: positions are not kept across restarts");

  const uint32_t now = millis();
  bool allOk = true;
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    ShutterConfig& sc = cfg.shutters[i];
    relays_[i].configure(sc.relay, relayMaxOnMs(sc), sc.name);
    relaysOk_[i] = relays_[i].begin();
    allOk &= relaysOk_[i];

    char k[8];
    key(k, sizeof(k), i);
    const float pos = prefsOk_ ? prefs_.getFloat(k, 0.0f) : 0.0f;
    saved_[i] = pos;
    shutters_[i].begin(i, &sc, &relays_[i], pos, now);
    SC_LOGI(kTag, "%u: \"%s\" up %.1f s, down %.1f s, position %.0f %%", i + 1, sc.name, sc.travelUpMs / 1000.0f,
            sc.travelDownMs / 1000.0f, pos);
  }
  return allOk;
}

uint32_t ShutterController::relayMaxOnMs(const ShutterConfig& sc) const {
  const uint32_t longest = sc.travelUpMs > sc.travelDownMs ? sc.travelUpMs : sc.travelDownMs;
  return longest + sc.endOverrunMs + kRelaySafetyMarginMs;
}

void ShutterController::applyTiming() {
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    const ShutterConfig& sc = cfg_->shutters[i];
    relays_[i].setTiming(sc.relay.deadTimeMs, relayMaxOnMs(sc));
  }
}

void ShutterController::setLearnMessage(const char* message) {
  strlcpy(learn_.message, message, sizeof(learn_.message));
  ++learnRevision_;
}

void ShutterController::loop(uint32_t nowMs) {
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    shutters_[i].loop(nowMs);
    persist(i, false);
  }
  if (learnStage_ != LearnStage::Idle && timeReached(nowMs, learnDeadlineMs_)) {
    if (learnStage_ == LearnStage::WaitPress) {
      finishLearn("Timed out: no remote code received", false);
    } else {
      // No release code arrived: some remotes have none. Keep the button code.
      storeLearned(kNoCode);
      finishLearn("Learned the button code (no release code was received)", true);
    }
  }
}

bool ShutterController::command(uint8_t index, ShutterAction action, float position, CommandSource source,
                                uint8_t except) {
  if (index == kAllShutters) {
    bool any = false;
    for (uint8_t i = 0; i < kShutterCount; ++i)
      if (i != except) any |= command(i, action, position, source);
    return any;
  }
  if (index >= kShutterCount) return false;
  if (!relaysOk_[index]) {
    SC_LOGW(kTag, "%u: ignored %s, the relays are not configured", index + 1, toString(action));
    return false;
  }
  if (action == ShutterAction::SetPosition)
    SC_LOGI(kTag, "%u: set position %.0f %% (%s)", index + 1, position, toString(source));
  else
    SC_LOGI(kTag, "%u: %s (%s)", index + 1, toString(action), toString(source));
  if (!shutters_[index].command(action, position, millis()))
    SC_LOGI(kTag, "%u: already fully %s, relays not switched", index + 1,
            shutters_[index].positionPercent() >= 50 ? "open" : "closed");
  return true;  // accepted: nothing to do is not an error for the caller
}

void ShutterController::calibrate(uint8_t index, float position) {
  if (index >= kShutterCount) return;
  shutters_[index].setKnownPosition(position, millis());
  persist(index, true);
  SC_LOGI(kTag, "%u: position set to %.0f %%", index + 1, position);
}

bool ShutterController::identify(uint64_t code, uint8_t& shutter, MotorCommand& button, bool& isRelease) const {
  const uint32_t id = aok::remoteIdOf(code);
  const uint16_t ch = aok::channelOf(code);
  const int16_t cmd = aok::commandOf(code);
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    const RemoteCodes& r = cfg_->shutters[i].rf;
    if (!remoteConfigured(r) || r.remoteId != id || r.channel != ch) continue;
    const struct {
      int16_t code;
      MotorCommand button;
      bool release;
    } table[] = {
        {r.up, MotorCommand::Up, false},     {r.stop, MotorCommand::Stop, false},
        {r.down, MotorCommand::Down, false}, {r.upRelease, MotorCommand::Up, true},
        {r.stopRelease, MotorCommand::Stop, true}, {r.downRelease, MotorCommand::Down, true},
    };
    for (const auto& t : table) {
      if (t.code != kNoCode && t.code == cmd) {
        shutter = i;
        button = t.button;
        isRelease = t.release;
        return true;
      }
    }
  }
  return false;
}

void ShutterController::onRfCode(const RfEvent& e) {
  if (learnStage_ != LearnStage::Idle) {
    learnCode(e.code, e.atMs);
    return;
  }
  const uint32_t id = aok::remoteIdOf(e.code);
  const uint16_t ch = aok::channelOf(e.code);
  const int16_t cmd = aok::commandOf(e.code);
  // A remote may be shared by several shutters, so check them all.
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    const RemoteCodes& r = cfg_->shutters[i].rf;
    if (!r.listen || !remoteConfigured(r) || r.remoteId != id || r.channel != ch) continue;
    MotorCommand button;
    if (cmd == r.up) button = MotorCommand::Up;
    else if (cmd == r.down) button = MotorCommand::Down;
    else if (cmd == r.stop) button = MotorCommand::Stop;
    else continue;  // a release code, or a button that is not mapped
    command(i, actionOf(button), 0, CommandSource::Remote);
  }
}

// ------------------------------------------------------------ learning

bool ShutterController::startLearn(uint8_t shutter, MotorCommand button, uint32_t nowMs) {
  if (shutter >= kShutterCount) return false;
  learn_.active = true;
  learn_.shutter = shutter;
  learn_.button = button;
  char msg[sizeof(learn_.message)];
  snprintf(msg, sizeof(msg), "Press and release %s on the remote for %s", toString(button),
           cfg_->shutters[shutter].name);
  setLearnMessage(msg);
  learnStage_ = LearnStage::WaitPress;
  learnDeadlineMs_ = nowMs + kLearnPressTimeoutMs;
  SC_LOGI(kTag, "Learn: %s", learn_.message);
  return true;
}

void ShutterController::cancelLearn() {
  if (learnStage_ != LearnStage::Idle) finishLearn("Cancelled", false);
}

void ShutterController::learnCode(uint64_t code, uint32_t nowMs) {
  const uint32_t id = aok::remoteIdOf(code);
  const uint16_t ch = aok::channelOf(code);
  const uint8_t cmd = aok::commandOf(code);

  if (learnStage_ == LearnStage::WaitPress) {
    learnRemoteId_ = id;
    learnChannel_ = ch;
    learnPress_ = cmd;
    learnStage_ = LearnStage::WaitRelease;
    learnDeadlineMs_ = nowMs + kLearnReleaseTimeoutMs;
    char msg[sizeof(learn_.message)];
    snprintf(msg, sizeof(msg), "Got %02X from remote %06lX, waiting for the release code", cmd,
             static_cast<unsigned long>(id));
    setLearnMessage(msg);
    return;
  }
  if (id != learnRemoteId_ || ch != learnChannel_ || cmd == learnPress_) return;  // another remote, or a repeat

  storeLearned(cmd);
  char msg[96];
  snprintf(msg, sizeof(msg), "Learned %s: remote %06lX channel %04X, code %02X, release %02X", toString(learn_.button),
           static_cast<unsigned long>(id), ch, learnPress_, cmd);
  finishLearn(msg, true);
}

void ShutterController::storeLearned(int16_t release) {
  RemoteCodes& r = cfg_->shutters[learn_.shutter].rf;
  // Another remote than before: its old codes do not apply any more.
  if (r.remoteId != learnRemoteId_ || r.channel != learnChannel_)
    r.up = r.upRelease = r.stop = r.stopRelease = r.down = r.downRelease = kNoCode;
  r.remoteId = learnRemoteId_;
  r.channel = learnChannel_;
  switch (learn_.button) {
    case MotorCommand::Up: r.up = learnPress_; r.upRelease = release; break;
    case MotorCommand::Down: r.down = learnPress_; r.downRelease = release; break;
    case MotorCommand::Stop: r.stop = learnPress_; r.stopRelease = release; break;
  }
}

void ShutterController::finishLearn(const char* message, bool save) {
  if (save && !store_->save(*cfg_)) message = "Learned, but saving to flash failed";
  setLearnMessage(message);
  learn_.active = false;
  learnStage_ = LearnStage::Idle;
  SC_LOGI(kTag, "Learn: %s", message);
}

// ------------------------------------------------------------ persistence

void ShutterController::persist(uint8_t i, bool force) {
  if (!prefsOk_) return;
  const Shutter& s = shutters_[i];
  if (!force && !s.idle()) return;  // write once the shutter stops, not while it moves
  const float p = s.position();
  if (!force && fabsf(p - saved_[i]) < kPersistStep) return;
  char k[8];
  key(k, sizeof(k), i);
  prefs_.putFloat(k, p);
  saved_[i] = p;
}

void ShutterController::persistAll() {
  for (uint8_t i = 0; i < kShutterCount; ++i) persist(i, true);
}

void ShutterController::erasePositions() {
  if (prefsOk_) prefs_.clear();
  prefsOk_ = false;  // nothing is written any more until the restart
}

}  // namespace sc
