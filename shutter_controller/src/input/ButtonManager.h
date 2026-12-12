#pragma once
// Physical push buttons (to GND, internal pull-up): UP / STOP / DOWN per shutter,
// debounced in software. The action runs on the press edge (no delay); holding a
// button for long_press_ms also applies it to every other shutter when enabled.
// Also watches the factory-reset button.

#include <Arduino.h>

#include "../config/Config.h"

namespace sc {

class ShutterController;

class ButtonManager {
 public:
  void begin(const AppConfig& cfg, ShutterController& controller);
  void loop(uint32_t nowMs);
  // True once when the reset button has been held for reset_hold_s.
  bool takeFactoryResetRequest();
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
    bool stable;  // debounced: true = pressed
    bool raw;
    uint32_t changedMs;
    uint32_t pressedMs;
    bool longDone;
  };

  bool readPressed(int8_t pin) const { return digitalRead(pin) == LOW; }
  bool debounce(Button& b, uint32_t nowMs);

  static constexpr uint8_t kMaxButtons = kShutterCount * 3;
  Button buttons_[kMaxButtons] = {};
  uint8_t count_ = 0;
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
