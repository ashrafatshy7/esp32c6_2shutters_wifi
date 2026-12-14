#pragma once
// Creates every module from the configuration and runs them.

#include "../config/Config.h"
#include "../config/ConfigStore.h"
#include "../core/MainBridge.h"
#include "../identity/ClientRegistry.h"
#include "../identity/DeviceIdentity.h"
#include "../input/ButtonManager.h"
#include "../net/HaBridge.h"
#include "../net/LocalApi.h"
#include "../net/LocalServer.h"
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
  void handleGesture();
  // A settings patch (Home Assistant or the app): applied live, or saved and
  // restarted. False with `errors` when it was rejected.
  bool applyPatch(JsonVariantConst patch, String& errors, bool& restarting);
  void restart();

  AppConfig config_{};
  ConfigStore store_;
  RfReceiver rx_;
  ShutterController shutters_;
  ButtonManager buttons_;
  DeviceIdentity identity_;
  ClientRegistry clients_;
  MainBridge bridge_;
  LocalServer server_;
  LocalApi api_;
  WifiService wifi_;
  MqttService mqtt_;
  HaBridge ha_;
  WebUi web_;
  SerialConsole console_;
  StatusLed led_;

  bool hardwareOk_ = true;
  uint32_t lastRfRevision_ = 0;
};

}  // namespace sc
