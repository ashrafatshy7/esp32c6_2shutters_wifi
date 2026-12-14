#pragma once
// The browser setup page of AP mode: an alternative to the app for joining the
// home Wi-Fi, and the place to enter the MQTT broker (Home Assistant, optional).
//
// It is served only while AP mode is on (STOP gesture held 10 s, the app, Home
// Assistant "Open setup page", or a new controller with no network saved). Join
// the "SmartHome-C6-XXXX" network (WPA2, password on the label) and open
// http://192.168.4.1/ (phones usually open it by themselves).
//
//   GET  /        the form, with the networks in range
//   POST /save    tries the Wi-Fi network first and saves it only once it
//                 connected; MQTT settings are saved at once (restart to apply)
//
// Requests arrive through MainBridge (LocalServer), so this runs in the main loop.

#include <Arduino.h>

#include "../config/Config.h"
#include "../core/MainBridge.h"

namespace sc {

class ConfigStore;
class WifiService;
class MqttService;

class WebUi {
 public:
  struct Context {
    AppConfig* cfg;
    ConfigStore* store;
    WifiService* wifi;
    MqttService* mqtt;
  };

  void begin(const Context& ctx);
  void loop(uint32_t nowMs);

  void renderIndex(BridgeJob& j);
  void save(BridgeJob& j);

 private:
  static constexpr uint8_t kMaxNetworks = 20;

  void startScan(uint32_t nowMs);
  void collectScan();
  String page(const String& body) const;

  Context ctx_{};
  String networks_[kMaxNetworks];
  uint8_t networkCount_ = 0;
  bool scanning_ = false;
  uint32_t lastScanMs_ = 0;
  bool hadScan_ = false;
  bool restartAfterConnect_ = false;
};

// Value of `key` in an application/x-www-form-urlencoded body ("" if absent).
String formValue(const String& body, const char* key);

}  // namespace sc
