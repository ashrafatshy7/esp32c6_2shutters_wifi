#pragma once
// Owns the shutters and their relays, routes commands from every source,
// maps remote codes to shutters, runs the "learn a remote button" procedure and
// keeps the positions in flash across restarts.

#include <Arduino.h>
#include <Preferences.h>

#include "../config/Config.h"
#include "../config/ConfigStore.h"
#include "../rf/RfReceiver.h"
#include "RelayMotorDriver.h"
#include "Shutter.h"

namespace sc {

class ShutterController : public RfCodeListener {
 public:
  struct LearnStatus {
    bool active;
    uint8_t shutter;
    MotorCommand button;
    char message[128];
  };

  bool begin(AppConfig& cfg, ConfigStore& store);
  void loop(uint32_t nowMs);

  static constexpr uint8_t count() { return kShutterCount; }
  const Shutter& shutter(uint8_t i) const { return shutters_[i]; }
  const RelayMotorDriver& relays(uint8_t i) const { return relays_[i]; }

  // index may be kAllShutters; `except` skips one shutter (long press "all").
  bool command(uint8_t index, ShutterAction action, float position, CommandSource source,
               uint8_t except = kAllShutters);
  void calibrate(uint8_t index, float position);

  void onRfCode(const RfEvent& e) override;
  // Which shutter / button a received code belongs to. Returns false for unknown codes.
  bool identify(uint64_t code, uint8_t& shutter, MotorCommand& button, bool& isRelease) const;

  bool startLearn(uint8_t shutter, MotorCommand button, uint32_t nowMs);
  void cancelLearn();
  const LearnStatus& learnStatus() const { return learn_; }
  uint32_t learnRevision() const { return learnRevision_; }  // changes with every learn message

  // Applies changed travel times and relay timing (other settings are read live).
  void applyTiming();

  void persistAll();
  void erasePositions();

 private:
  enum class LearnStage : uint8_t { Idle, WaitPress, WaitRelease };

  void learnCode(uint64_t code, uint32_t nowMs);
  void storeLearned(int16_t release);
  void finishLearn(const char* message, bool save);
  void persist(uint8_t i, bool force);
  void setLearnMessage(const char* message);
  uint32_t relayMaxOnMs(const ShutterConfig& sc) const;

  AppConfig* cfg_ = nullptr;
  ConfigStore* store_ = nullptr;
  Shutter shutters_[kShutterCount];
  RelayMotorDriver relays_[kShutterCount];
  bool relaysOk_[kShutterCount] = {};
  float saved_[kShutterCount] = {};
  Preferences prefs_;
  bool prefsOk_ = false;

  LearnStatus learn_{};
  uint32_t learnRevision_ = 0;
  LearnStage learnStage_ = LearnStage::Idle;
  uint32_t learnDeadlineMs_ = 0;
  uint32_t learnRemoteId_ = 0;
  uint16_t learnChannel_ = 0;
  uint8_t learnPress_ = 0;
};

}  // namespace sc
