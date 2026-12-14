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
  for (int8_t& s : stopIndex_) s = -1;

  const uint32_t now = millis();
  auto add = [&](int8_t pin, uint8_t shutter, ShutterAction action) {
    if (pin == kNoPin || count_ >= kMaxButtons) return;
    pinMode(pin, INPUT_PULLUP);
    const bool pressed = readPressed(pin);
    // A button that is already held at boot only acts after it has been released.
    Button& b = buttons_[count_];
    b = Button{pin, shutter, action, Debouncer{}, now, true};
    b.input.reset(pressed, now);
    if (action == ShutterAction::Stop) stopIndex_[shutter] = static_cast<int8_t>(count_);
    ++count_;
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
    reset_ = Button{cfg.device.resetPin, 0, ShutterAction::Stop, Debouncer{}, now, pressed};
    reset_.input.reset(pressed, now);
    resetHoldMs_ = cfg.device.resetHoldS * 1000UL;
  }
  SC_LOGI(kTag, "%u buttons, debounce %u ms, long press for all shutters %s", count_, debounceMs_,
          longPressAll_ ? "on" : "off");
}

bool ButtonManager::stopHeld(uint8_t shutter) const {
  return shutter < kShutterCount && stopIndex_[shutter] >= 0 && buttons_[stopIndex_[shutter]].input.stable();
}

void ButtonManager::loop(uint32_t nowMs) {
  bool changed[kMaxButtons] = {};
  for (uint8_t i = 0; i < count_; ++i) changed[i] = debounce(buttons_[i], nowMs);

  // STOP presses first, so a STOP pressed in the same pass as UP / DOWN wins.
  for (int pass = 0; pass < 2; ++pass) {
    for (uint8_t i = 0; i < count_; ++i) {
      Button& b = buttons_[i];
      if ((b.action == ShutterAction::Stop) != (pass == 0)) continue;
      if (changed[i]) {
        if (!b.input.stable()) continue;
        b.pressedMs = nowMs;
        b.longDone = false;
        if (b.action != ShutterAction::Stop && stopHeld(b.shutter)) {
          b.longDone = true;
          SC_LOGI(kTag, "%s ignored: STOP of shutter %u is held", toString(b.action), b.shutter + 1);
          continue;
        }
        controller_->command(b.shutter, b.action, 0, CommandSource::Button);
      } else if (b.input.stable() && longPressAll_ && !b.longDone && elapsedMs(nowMs, b.pressedMs) >= longPressMs_) {
        b.longDone = true;
        if (b.action != ShutterAction::Stop && stopHeld(b.shutter)) continue;
        SC_LOGI(kTag, "Long press: %s all shutters", toString(b.action));
        controller_->command(kAllShutters, b.action, 0, CommandSource::Button, b.shutter);
      }
    }
  }

  // Wi-Fi gesture on the two STOP buttons. It only reads them: the STOP presses
  // above already ran, and nothing here moves a motor.
  if (kShutterCount >= 2 && stopIndex_[0] >= 0 && stopIndex_[1] >= 0) {
    const StopGesture::Event e = gesture_.update(stopHeld(0), stopHeld(1), nowMs);
    switch (e) {
      case StopGesture::Event::BothPressed:
        controller_->command(kAllShutters, ShutterAction::Stop, 0, CommandSource::Button);
        SC_LOGI(kTag, "Both STOP buttons: all shutters stopped (release after 5 s = EZ mode, hold 10 s = AP mode)");
        break;
      case StopGesture::Event::SmartConfigReady:
        SC_LOGI(kTag, "Both STOP buttons held 5 s: release now for EZ mode, keep holding for AP mode");
        break;
      case StopGesture::Event::StartSmartConfig:
      case StopGesture::Event::StartSoftAp:
        SC_LOGW(kTag, "STOP gesture: %s", toString(e));
        gestureEvent_ = e;
        break;
      case StopGesture::Event::None:
        break;
    }
  }

  if (resetEnabled_) {
    if (debounce(reset_, nowMs) && reset_.input.stable()) {
      reset_.pressedMs = nowMs;
      reset_.longDone = false;
      SC_LOGI(kTag, "Reset button pressed: hold %lu s for a factory reset", static_cast<unsigned long>(resetHoldMs_ / 1000));
    }
    if (reset_.input.stable() && !reset_.longDone && elapsedMs(nowMs, reset_.pressedMs) >= resetHoldMs_) {
      reset_.longDone = true;
      resetRequested_ = true;
    }
  }
}

StopGesture::Event ButtonManager::takeGestureEvent() {
  const StopGesture::Event e = gestureEvent_;
  gestureEvent_ = StopGesture::Event::None;
  return e;
}

bool ButtonManager::takeFactoryResetRequest() {
  const bool r = resetRequested_;
  resetRequested_ = false;
  return r;
}

}  // namespace sc
