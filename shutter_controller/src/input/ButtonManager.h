#pragma once
// Physical push buttons (to GND, internal pull-up): UP / STOP / DOWN per shutter,
// debounced in software. The action runs on the press edge (no delay); holding a
// button for long_press_ms also applies it to every other shutter when enabled.
// STOP has priority: UP / DOWN of a shutter are ignored while its STOP is held.
//
// Both STOP buttons together (shutter 1 + shutter 2) stop every shutter at once
// and drive the Wi-Fi gesture (StopGesture.h): release after 5 s = EZ mode, keep
// holding to 10 s = AP mode. The gesture never moves a motor.
// Also watches the factory-reset button.

#include <Arduino.h>

#include "../config/Config.h"
#include "Debouncer.h"
#include "StopGesture.h"

namespace sc {

class ShutterController;

class ButtonManager {
 public:
  void begin(const AppConfig& cfg, ShutterController& controller);
  void loop(uint32_t nowMs);
  // True once when the reset button has been held for reset_hold_s.
  bool takeFactoryResetRequest();
  // The latest Wi-Fi gesture result (StartSmartConfig / StartSoftAp), once.
  StopGesture::Event takeGestureEvent();
  // Both STOP buttons held for 5 s and not yet released (LED feedback).
  bool gestureReady() const { return gesture_.readyShown(); }
  bool stopHeld(uint8_t shutter) const;
  // New debounce / long-press settings, effective immediately.
  void setTiming(const ButtonsConfig& b) {
    debounceMs_ = b.debounceMs;
    longPressMs_ = b.longPressMs;
    longPressAll_ = b.longPressAll;
  }

 private:
  struct Button {
    int8_t pin;
    uint8_t shutter;
    ShutterAction action;
    Debouncer input;  // stable(): true = pressed
    uint32_t pressedMs;
    bool longDone;
  };

  bool readPressed(int8_t pin) const { return digitalRead(pin) == LOW; }
  bool debounce(Button& b, uint32_t nowMs) { return b.input.update(readPressed(b.pin), nowMs, debounceMs_); }

  static constexpr uint8_t kMaxButtons = kShutterCount * 3;
  Button buttons_[kMaxButtons] = {};
  uint8_t count_ = 0;
  int8_t stopIndex_[kShutterCount] = {};  // index in buttons_, -1 = none
  StopGesture gesture_;
  StopGesture::Event gestureEvent_ = StopGesture::Event::None;
  Button reset_{};
  bool resetEnabled_ = false;
  bool resetRequested_ = false;
  uint32_t resetHoldMs_ = 0;
  uint16_t debounceMs_ = 0;
  uint16_t longPressMs_ = 0;
  bool longPressAll_ = false;
  ShutterController* controller_ = nullptr;
};

}  // namespace sc
