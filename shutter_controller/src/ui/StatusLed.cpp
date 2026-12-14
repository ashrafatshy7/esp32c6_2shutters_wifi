#include "StatusLed.h"

#include <Arduino.h>

#include "../core/Types.h"

namespace sc {

void StatusLed::begin(int8_t pin, uint8_t brightness) {
  pin_ = pin;
  brightness_ = brightness;
  modeSinceMs_ = millis();
  loop(modeSinceMs_);
}

void StatusLed::setMode(LedMode m, uint32_t nowMs) {
  if (m == mode_) return;
  mode_ = m;
  modeSinceMs_ = nowMs;  // patterns start at their beginning
}

void StatusLed::overlay(LedMode m, uint32_t nowMs, uint32_t forMs) {
  overlay_ = m;
  overlaySinceMs_ = nowMs;
  overlayUntilMs_ = nowMs + forMs;
  overlayOn_ = true;
}

void StatusLed::flash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms) {
  flash_ = Rgb{r, g, b};
  flashUntilMs_ = millis() + ms;
  flashing_ = true;
}

Rgb StatusLed::scale(Rgb c) const {
  return Rgb{static_cast<uint8_t>(c.r * brightness_ / 255), static_cast<uint8_t>(c.g * brightness_ / 255),
             static_cast<uint8_t>(c.b * brightness_ / 255)};
}

void StatusLed::show(Rgb c) {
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
  // Provisioning feedback always wins over an overlay.
  const bool provisioningMode =
      mode_ == LedMode::SmartConfigReady || mode_ == LedMode::SmartConfig || mode_ == LedMode::SoftAp;
  if (overlayOn_ && !timeReached(nowMs, overlayUntilMs_) && !provisioningMode)
    return show(scale(ledColorAt(overlay_, elapsedMs(nowMs, overlaySinceMs_))));
  overlayOn_ = overlayOn_ && !timeReached(nowMs, overlayUntilMs_);
  show(scale(ledColorAt(mode_, elapsedMs(nowMs, modeSinceMs_))));
}

}  // namespace sc
