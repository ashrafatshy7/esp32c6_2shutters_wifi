#include "ButtonManager.h"

#include "../core/Log.h"
#include "../shutter/ShutterController.h"

namespace sc {
namespace {
constexpr const char* kTag = "button";
}

void ButtonManager::begin(const AppConfig& cfg, ShutterController& controller) {
  controller_ = &controller;
  debounceMs_ = cfg.buttons.debounceMs;
  longPressMs_ = cfg.buttons.longPressMs;
  longPressAll_ = cfg.buttons.longPressAll;
  count_ = 0;

  const uint32_t now = millis();
  auto add = [&](int8_t pin, uint8_t shutter, ShutterAction action) {
    if (pin == kNoPin || count_ >= kMaxButtons) return;
    pinMode(pin, INPUT_PULLUP);
    const bool pressed = readPressed(pin);
    // A button that is already held at boot only acts after it has been released.
    buttons_[count_++] = Button{pin, shutter, action, pressed, pressed, now, now, true};
    if (pressed) SC_LOGW(kTag, "GPIO %d reads pressed at startup (wiring?)", pin);
  };
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    const ShutterButtons& b = cfg.shutters[i].buttons;
    add(b.up, i, ShutterAction::Open);
    add(b.stop, i, ShutterAction::Stop);
    add(b.down, i, ShutterAction::Close);
  }

  resetEnabled_ = cfg.device.resetPin != kNoPin;
  if (resetEnabled_) {
    pinMode(cfg.device.resetPin, INPUT_PULLUP);
    const bool pressed = readPressed(cfg.device.resetPin);
    reset_ = Button{cfg.device.resetPin, 0, ShutterAction::Stop, pressed, pressed, now, now, pressed};
    resetHoldMs_ = cfg.device.resetHoldS * 1000UL;
  }
  SC_LOGI(kTag, "%u buttons, debounce %u ms, long press for all shutters %s", count_, debounceMs_,
          longPressAll_ ? "on" : "off");
}

bool ButtonManager::debounce(Button& b, uint32_t nowMs) {
  const bool raw = readPressed(b.pin);
  if (raw != b.raw) {
    b.raw = raw;
    b.changedMs = nowMs;
    return false;
  }
  if (raw != b.stable && elapsedMs(nowMs, b.changedMs) >= debounceMs_) {
    b.stable = raw;
    return true;
  }
  return false;
}

void ButtonManager::loop(uint32_t nowMs) {
  for (uint8_t i = 0; i < count_; ++i) {
    Button& b = buttons_[i];
    if (debounce(b, nowMs)) {
      if (b.stable) {
        b.pressedMs = nowMs;
        b.longDone = false;
        controller_->command(b.shutter, b.action, 0, CommandSource::Button);
      }
    } else if (b.stable && longPressAll_ && !b.longDone && elapsedMs(nowMs, b.pressedMs) >= longPressMs_) {
      b.longDone = true;
      SC_LOGI(kTag, "Long press: %s all shutters", toString(b.action));
      controller_->command(kAllShutters, b.action, 0, CommandSource::Button, b.shutter);
    }
  }

  if (resetEnabled_) {
    if (debounce(reset_, nowMs) && reset_.stable) {
      reset_.pressedMs = nowMs;
      reset_.longDone = false;
      SC_LOGI(kTag, "Reset button pressed: hold %lu s for a factory reset", static_cast<unsigned long>(resetHoldMs_ / 1000));
    }
    if (reset_.stable && !reset_.longDone && elapsedMs(nowMs, reset_.pressedMs) >= resetHoldMs_) {
      reset_.longDone = true;
      resetRequested_ = true;
    }
  }
}

bool ButtonManager::takeFactoryResetRequest() {
  const bool r = resetRequested_;
  resetRequested_ = false;
  return r;
}

}  // namespace sc
