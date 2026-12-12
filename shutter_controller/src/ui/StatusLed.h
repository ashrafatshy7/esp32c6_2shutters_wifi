#pragma once
// Built-in addressable RGB LED:
//   white          booting
//   blue blink     setup page open: join the "shutters-xxxxxx" Wi-Fi, open 192.168.4.1
//   yellow blink   connecting to Wi-Fi
//   purple blip    Wi-Fi up, MQTT broker not connected
//   off            all connected
//   red blink      error in the configuration or hardware
// Short cyan flash: a remote code was received.

#include <stdint.h>

namespace sc {

class StatusLed {
 public:
  enum class Mode : uint8_t { Off, Boot, AccessPoint, Connecting, MqttDown, Online, Error };

  void begin(int8_t pin, uint8_t brightness);
  void setMode(Mode m) { mode_ = m; }
  void setBrightness(uint8_t b) {
    brightness_ = b;
    shown_ = Color{1, 1, 1};  // repaint with the new brightness
  }
  void flash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms);
  void loop(uint32_t nowMs);

 private:
  struct Color {
    uint8_t r, g, b;
    bool operator==(const Color& o) const { return r == o.r && g == o.g && b == o.b; }
  };
  Color scale(Color c) const;
  void show(Color c);

  int8_t pin_ = -1;
  uint8_t brightness_ = 0;
  Mode mode_ = Mode::Boot;
  Color shown_{1, 1, 1};  // forces the first write
  Color flash_{0, 0, 0};
  uint32_t flashUntilMs_ = 0;
  bool flashing_ = false;
};

}  // namespace sc
