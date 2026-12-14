#pragma once
// Status LED patterns (pure C++, host-tested). The built-in RGB LED is the only
// indicator on the board, so each state has its own colour and rhythm:
//
//   Boot              white, steady                     starting
//   Unconfigured      short white blip every 2 s        no Wi-Fi network saved
//   SmartConfigReady  fast white blink (100 ms)         both STOP held 5 s: release now for EZ mode
//   SmartConfig       fast cyan blink (125 ms)          EZ mode (ESPTouch V2) active
//   SoftAp            slow blue blink (500 ms)          AP mode active
//   Connecting        yellow double blink               joining the Wi-Fi network
//   Success           green, steady (shown for 3 s)     connected
//   ConnectionError   three red flashes, then a pause   Wi-Fi failed / reconnecting
//   MqttDown          short purple blip every 3 s       Wi-Fi OK, MQTT broker not reachable
//   Error             fast red blink                    configuration or hardware error
//   Identify          white / blue alternating          "identify" from the app
//   Off               off                               everything connected

#include <stdint.h>

namespace sc {

enum class LedMode : uint8_t {
  Off,
  Boot,
  Unconfigured,
  SmartConfigReady,
  SmartConfig,
  SoftAp,
  Connecting,
  Success,
  ConnectionError,
  MqttDown,
  Error,
  Identify,
};

struct Rgb {
  uint8_t r, g, b;
  bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
  bool lit() const { return r || g || b; }
};

// Colour at `t` ms after the mode started.
Rgb ledColorAt(LedMode mode, uint32_t t);
const char* toString(LedMode m);

}  // namespace sc
