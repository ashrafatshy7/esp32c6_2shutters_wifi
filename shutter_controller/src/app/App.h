#pragma once
// Creates every module from the configuration and runs them.

#include "../config/Config.h"
#include "../config/ConfigStore.h"
#include "../input/ButtonManager.h"
#include "../net/HaBridge.h"
#include "../net/MqttService.h"
#include "../net/WebUi.h"
#include "../net/WifiService.h"
#include "../rf/RfReceiver.h"
#include "../shutter/ShutterController.h"
#include "../ui/SerialConsole.h"
#include "../ui/StatusLed.h"

namespace sc {

class App {
 public:
  void setup();
  void loop();

 private:
  void updateLed(uint32_t nowMs);
  void updateSetupNeed(uint32_t nowMs);
  // A settings patch from Home Assistant: applied live, or saved and restarted.
  void applySettings(JsonVariantConst patch);
  void restart();

  AppConfig config_{};
  ConfigStore store_;
  RfReceiver rx_;
  ShutterController shutters_;
  ButtonManager buttons_;
  WifiService wifi_;
  MqttService mqtt_;
  HaBridge ha_;
  WebUi web_;
  SerialConsole console_;
  StatusLed led_;

  bool hardwareOk_ = true;
  uint32_t lastRfRevision_ = 0;
  uint32_t haDownSinceMs_ = 0;
};

}  // namespace sc
