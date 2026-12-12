#include "App.h"

#include <Arduino.h>

#include "../core/Log.h"
#include "../core/System.h"
#include "../core/Version.h"

namespace sc {
namespace {
constexpr const char* kTag = "app";
constexpr uint32_t kSerialWaitMs = 1500;           // time for the USB serial monitor to attach
constexpr uint32_t kSetupAfterHaDownMs = 300000;   // Wi-Fi up, Home Assistant unreachable this long: open setup
constexpr uint32_t kRestartDelayMs = 1500;
}  // namespace

void App::setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && millis() - start < kSerialWaitMs) delay(10);
  Log::begin(Serial);
  SC_LOGI(kTag, "%s %s (%s)", kFirmwareName, kFirmwareVersion, kBuildDate);

  store_.load(config_);
  Log::setLevel(static_cast<LogLevel>(config_.device.logLevel));

  led_.begin(config_.led.pin, config_.led.brightness);
  led_.setMode(StatusLed::Mode::Boot);

  hardwareOk_ &= shutters_.begin(config_, store_);
  hardwareOk_ &= rx_.begin(config_.rf, &shutters_);
  buttons_.begin(config_, shutters_);

  wifi_.begin(config_);
  char will[96];
  snprintf(will, sizeof(will), "%s/status", config_.mqtt.baseTopic);
  mqtt_.begin(config_.mqtt, config_.device.hostname, will);
  ha_.begin(config_, store_, mqtt_, shutters_, wifi_, rx_, [this](JsonVariantConst p) { applySettings(p); });
  web_.begin(WebUi::Context{&config_, &store_, &wifi_, &mqtt_});
  haDownSinceMs_ = millis();
  console_.begin(Serial, SerialConsole::Context{&config_, &store_, &shutters_, &rx_, &wifi_, &mqtt_});

  if (!hardwareOk_) SC_LOGE(kTag, "Some hardware could not be started: check the settings");
  SC_LOGI(kTag, "Ready. Type 'help' for serial commands.");
}

void App::loop() {
  const uint32_t now = millis();

  rx_.loop();
  buttons_.loop(now);
  shutters_.loop(now);
  wifi_.loop(now);
  if (wifi_.takeConnectedEvent()) mqtt_.start();
  ha_.loop(now);
  updateSetupNeed(now);
  web_.loop(now);
  console_.loop();

  if (buttons_.takeFactoryResetRequest()) System::scheduleFactoryReset("reset button held");
  updateLed(now);
  if (System::restartDue(now)) restart();

  delay(1);  // let the idle task run (task watchdog)
}

void App::updateLed(uint32_t nowMs) {
  if (rx_.revision() != lastRfRevision_) {
    lastRfRevision_ = rx_.revision();
    led_.flash(0, 255, 255, 150);
  }
  StatusLed::Mode mode;
  if (!store_.lastLoadOk() && store_.loadMessages().length()) mode = StatusLed::Mode::Error;
  else if (!hardwareOk_) mode = StatusLed::Mode::Error;
  else if (wifi_.apActive()) mode = StatusLed::Mode::AccessPoint;
  else if (!wifi_.connected()) mode = StatusLed::Mode::Connecting;
  else if (mqtt_.configured() && !mqtt_.connected()) mode = StatusLed::Mode::MqttDown;
  else mode = StatusLed::Mode::Online;
  led_.setMode(mode);
  led_.loop(nowMs);
}

void App::updateSetupNeed(uint32_t nowMs) {
  // Without Wi-Fi, WifiService opens the setup page by itself.
  bool need = false;
  if (!config_.mqtt.host[0]) need = true;
  else if (!wifi_.connected() || mqtt_.connected()) haDownSinceMs_ = nowMs;
  else need = elapsedMs(nowMs, haDownSinceMs_) >= kSetupAfterHaDownMs;
  wifi_.requireSetup(need);
}

void App::applySettings(JsonVariantConst patch) {
  const AppConfig before = config_;
  String errors, warnings;
  if (!store_.applyPatch(config_, patch, errors, warnings)) {
    SC_LOGW(kTag, "Setting not applied:\n%s", errors.c_str());
    ha_.settingsRejected();
    return;
  }
  if (warnings.length()) SC_LOGW(kTag, "Settings warnings:\n%s", warnings.c_str());
  if (ConfigStore::restartNeeded(before, config_)) {
    System::scheduleRestart(kRestartDelayMs, "settings changed");
    return;
  }
  Log::setLevel(static_cast<LogLevel>(config_.device.logLevel));
  led_.setBrightness(config_.led.brightness);
  buttons_.setTiming(config_.buttons);
  shutters_.applyTiming();
  SC_LOGI(kTag, "Settings applied");
}

void App::restart() {
  if (System::factoryResetPending()) {
    SC_LOGW(kTag, "Factory reset: erasing settings and positions");
    shutters_.erasePositions();
    store_.erase();
  } else {
    shutters_.persistAll();
  }
  SC_LOGW(kTag, "Restarting (%s)", System::restartReason());
  Serial.flush();
  delay(100);
  ESP.restart();
}

}  // namespace sc
