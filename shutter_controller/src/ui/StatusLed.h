#pragma once
// Built-in addressable RGB LED, driven without blocking from the main loop.
// The patterns are in LedPattern.h. On top of the current mode:
//   showSuccess()  steady green for 3 s (a Wi-Fi connection was made)
//   identify()     white / blue for a few seconds (requested by the app)
//   flash()        a short colour flash (cyan: a remote code was received)
// The LED is independent of the motors: nothing here touches a relay.

#include <stdint.h>

#include "LedPattern.h"

namespace sc {

class StatusLed {
 public:
  static constexpr uint32_t kSuccessMs = 3000;

  void begin(int8_t pin, uint8_t brightness);
  void setMode(LedMode m, uint32_t nowMs);
  LedMode mode() const { return mode_; }
  void setBrightness(uint8_t b) {
    brightness_ = b;
    shown_ = Rgb{1, 1, 1};  // repaint with the new brightness
  }
  void showSuccess(uint32_t nowMs) { overlay(LedMode::Success, nowMs, kSuccessMs); }
  void identify(uint32_t nowMs, uint32_t forMs) { overlay(LedMode::Identify, nowMs, forMs); }
  void flash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms);
  void loop(uint32_t nowMs);

 private:
  void overlay(LedMode m, uint32_t nowMs, uint32_t forMs);
  Rgb scale(Rgb c) const;
  void show(Rgb c);

  int8_t pin_ = -1;
  uint8_t brightness_ = 0;
  LedMode mode_ = LedMode::Boot;
  uint32_t modeSinceMs_ = 0;
  LedMode overlay_ = LedMode::Off;
  uint32_t overlaySinceMs_ = 0;
  uint32_t overlayUntilMs_ = 0;
  bool overlayOn_ = false;
  Rgb shown_{1, 1, 1};  // forces the first write
  Rgb flash_{0, 0, 0};
  uint32_t flashUntilMs_ = 0;
  bool flashing_ = false;
};

}  // namespace sc
