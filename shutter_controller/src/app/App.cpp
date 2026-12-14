#include "App.h"

#include <Arduino.h>

#include "../core/Log.h"
#include "../core/System.h"
#include "../core/Version.h"

namespace sc {
namespace {
constexpr const char* kTag = "app";
constexpr uint32_t kSerialWaitMs = 1500;  // time for the USB serial monitor to attach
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
  led_.setMode(LedMode::Boot, millis());

  // Shutters, buttons and the receiver first: local control works whatever the
  // network does.
  hardwareOk_ &= shutters_.begin(config_, store_);
  hardwareOk_ &= rx_.begin(config_.rf, &shutters_);
  buttons_.begin(config_, shutters_);

  WifiService::startRadio(config_.device.hostname);  // MAC + true random numbers for the identity
  if (!identity_.begin()) SC_LOGE(kTag, "Device identity could not be loaded or created");
  clients_.load();
  bridge_.begin();
  web_.begin(WebUi::Context{&config_, &store_, &wifi_, &mqtt_});
  server_.begin(bridge_, api_, web_);
  wifi_.begin(config_, store_, identity_, server_.handlePtr());

  char will[96];
  snprintf(will, sizeof(will), "%s/status", config_.mqtt.baseTopic);
  mqtt_.begin(config_.mqtt, config_.device.hostname, will);
  ha_.begin(config_, store_, mqtt_, shutters_, wifi_, rx_, [this](JsonVariantConst p) {
    String errors;
    bool restarting = false;
    if (!applyPatch(p, errors, restarting)) ha_.settingsRejected();
  });
  api_.begin(LocalApi::Context{&config_, &store_, &shutters_, &wifi_, &mqtt_, &identity_, &clients_, &led_,
                               [this](JsonVariantConst p, String& errors, bool& restarting) {
                                 return applyPatch(p, errors, restarting);
                               }},
             server_);
  console_.begin(Serial, SerialConsole::Context{&config_, &store_, &shutters_, &rx_, &wifi_, &mqtt_, &identity_,
                                                &clients_});

  SC_LOGI(kTag, "Device %s, %u paired app(s)", identity_.deviceId(), clients_.count());
  if (!hardwareOk_) SC_LOGE(kTag, "Some hardware could not be started: check the settings");
  SC_LOGI(kTag, "Ready. Type 'help' for serial commands.");
}

void App::loop() {
  const uint32_t now = millis();

  rx_.loop();
  buttons_.loop(now);
  shutters_.loop(now);
  handleGesture();
  bridge_.poll();  // HTTP / WebSocket requests, answered here (single-task state)
  wifi_.loop(now);
  const bool newConnection = wifi_.takeConnectedEvent();
  if (newConnection) {
    mqtt_.start();
    led_.showSuccess(now);
  }
  server_.setApActive(wifi_.apActive());
  ha_.loop(now);
  web_.loop(now);
  api_.loop(now);
  console_.loop();

  if (buttons_.takeFactoryResetRequest()) System::scheduleFactoryReset("reset button held");
  updateLed(now);
  if (System::restartDue(now)) restart();

  delay(1);  // let the idle task run (task watchdog)
}

void App::handleGesture() {
  // Wi-Fi reset only: calibration, travel times, remotes, the identity and the
  // paired apps are kept. The previous network stays saved until a new one works.
  switch (buttons_.takeGestureEvent()) {
    case StopGesture::Event::StartSmartConfig:
      wifi_.requestProvisioning(ProvMode::SmartConfig);
      break;
    case StopGesture::Event::StartSoftAp:
      wifi_.requestProvisioning(ProvMode::SoftAp);
      break;
    default:
      break;
  }
}

void App::updateLed(uint32_t nowMs) {
  if (rx_.revision() != lastRfRevision_) {
    lastRfRevision_ = rx_.revision();
    led_.flash(0, 255, 255, 150);
  }
  const ProvisioningFsm& fsm = wifi_.fsm();
  LedMode mode;
  if (buttons_.gestureReady()) mode = LedMode::SmartConfigReady;
  else if (fsm.state() == ProvState::SmartConfig) mode = LedMode::SmartConfig;
  else if (fsm.state() == ProvState::SoftAp) mode = LedMode::SoftAp;
  else if (!hardwareOk_ || (!store_.lastLoadOk() && store_.loadMessages().length())) mode = LedMode::Error;
  else if (fsm.state() == ProvState::Error) mode = LedMode::Error;
  else if (fsm.state() == ProvState::Unconfigured) mode = LedMode::Unconfigured;
  else if (fsm.state() == ProvState::WifiConnecting) mode = LedMode::Connecting;
  else if (fsm.state() == ProvState::Reconnecting) mode = fsm.attemptRunning() ? LedMode::Connecting : LedMode::ConnectionError;
  else if (mqtt_.configured() && !mqtt_.connected()) mode = LedMode::MqttDown;
  else mode = LedMode::Off;
  led_.setMode(mode, nowMs);
  led_.loop(nowMs);
}

bool App::applyPatch(JsonVariantConst patch, String& errors, bool& restarting) {
  const AppConfig before = config_;
  String warnings;
  restarting = false;
  if (!store_.applyPatch(config_, patch, errors, warnings)) {
    SC_LOGW(kTag, "Setting not applied:\n%s", errors.c_str());
    return false;
  }
  if (warnings.length()) SC_LOGD(kTag, "Settings warnings:\n%s", warnings.c_str());
  if (ConfigStore::restartNeeded(before, config_)) {
    restarting = true;
    System::scheduleRestart(kRestartDelayMs, "settings changed");
    return true;
  }
  Log::setLevel(static_cast<LogLevel>(config_.device.logLevel));
  led_.setBrightness(config_.led.brightness);
  buttons_.setTiming(config_.buttons);
  shutters_.applyTiming();
  wifi_.applySettings();
  SC_LOGI(kTag, "Settings applied");
  return true;
}

void App::restart() {
  if (System::factoryResetPending()) {
    SC_LOGW(kTag, "Factory reset: erasing settings, positions and paired apps (the device identity stays)");
    shutters_.erasePositions();
    store_.erase();
    clients_.clear();
  } else {
    shutters_.persistAll();
  }
  SC_LOGW(kTag, "Restarting (%s)", System::restartReason());
  Serial.flush();
  delay(100);
  ESP.restart();
}

}  // namespace sc
