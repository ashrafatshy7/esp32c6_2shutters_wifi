#include "StatusLed.h"

#include <Arduino.h>

#include "../core/Types.h"

namespace sc {

void StatusLed::begin(int8_t pin, uint8_t brightness) {
  pin_ = pin;
  brightness_ = brightness;
  loop(millis());
}

void StatusLed::flash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms) {
  flash_ = Color{r, g, b};
  flashUntilMs_ = millis() + ms;
  flashing_ = true;
}

StatusLed::Color StatusLed::scale(Color c) const {
  return Color{static_cast<uint8_t>(c.r * brightness_ / 255), static_cast<uint8_t>(c.g * brightness_ / 255),
               static_cast<uint8_t>(c.b * brightness_ / 255)};
}

void StatusLed::show(Color c) {
  if (pin_ < 0 || c == shown_) return;
  shown_ = c;
  rgbLedWrite(pin_, c.r, c.g, c.b);
}

void StatusLed::loop(uint32_t nowMs) {
  if (pin_ < 0) return;
  if (flashing_) {
    if (!timeReached(nowMs, flashUntilMs_)) return show(scale(flash_));
    flashing_ = false;
  }
  const Color off{0, 0, 0};
  Color c = off;
  switch (mode_) {
    case Mode::Off:
    case Mode::Online: c = off; break;
    case Mode::Boot: c = Color{255, 255, 255}; break;
    case Mode::AccessPoint: c = (nowMs / 500) % 2 ? Color{0, 0, 255} : off; break;
    case Mode::Connecting: c = (nowMs / 250) % 2 ? Color{255, 160, 0} : off; break;
    case Mode::MqttDown: c = (nowMs % 3000) < 120 ? Color{160, 0, 255} : off; break;
    case Mode::Error: c = (nowMs / 150) % 2 ? Color{255, 0, 0} : off; break;
  }
  show(scale(c));
}

}  // namespace sc
