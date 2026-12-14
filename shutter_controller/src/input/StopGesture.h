#pragma once
// The Wi-Fi configuration gesture on the two existing STOP buttons (shutter 1
// and shutter 2). Pure C++ (host-tested); it only reads the debounced levels, so
// the buttons keep their normal STOP function at all times.
//
//   both held < 5 s, then released     nothing (normal STOP presses)
//   both held 5 s                      SmartConfigReady (LED feedback)
//   released between 5 s and 10 s     StartSmartConfig (ESPTouch V2, "EZ mode")
//   both still held at 10 s            StartSoftAp at once (no SmartConfig first)
//
// The time is measured from the moment the second button went down. After any
// outcome both buttons must be released before a new gesture is accepted, so
// holding on past 10 s triggers nothing more. A single button never triggers.

#include <stdint.h>

namespace sc {

class StopGesture {
 public:
  enum class Event : uint8_t { None, BothPressed, SmartConfigReady, StartSmartConfig, StartSoftAp };

  static constexpr uint32_t kSmartConfigMs = 5000;
  static constexpr uint32_t kSoftApMs = 10000;

  // a, b: debounced STOP levels (true = pressed). At most one event per call.
  Event update(bool a, bool b, uint32_t nowMs);

  // True from SmartConfigReady until the buttons are released (LED feedback).
  bool readyShown() const { return phase_ == Phase::Held && ready_; }
  bool held() const { return phase_ == Phase::Held; }
  uint32_t heldMs(uint32_t nowMs) const;

 private:
  enum class Phase : uint8_t { WaitRelease, Idle, Held };
  Phase phase_ = Phase::WaitRelease;  // a button held at boot must be released first
  uint32_t startMs_ = 0;
  bool ready_ = false;
};

const char* toString(StopGesture::Event e);

}  // namespace sc
