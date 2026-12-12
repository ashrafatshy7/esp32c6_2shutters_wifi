#pragma once
// The setup page: connects the controller to the home Wi-Fi and to Home
// Assistant (MQTT broker). Everything else is set in Home Assistant.
//
// It is served only while the setup access point is open (no Wi-Fi configured,
// Wi-Fi not reachable, Home Assistant not reachable, or "Open setup page" pressed
// in Home Assistant). Join the "<hostname>" Wi-Fi network and open
// http://192.168.4.1/ (phones usually open it by themselves).
//
//   GET  /        the form, with the networks in range
//   POST /save    stores the connection settings, then restarts

#include <Arduino.h>
#include <WebServer.h>

#include "../config/Config.h"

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

 private:
  static constexpr uint8_t kMaxNetworks = 20;

  void handleIndex();
  void handleSave();
  void handleNotFound();
  void sendPage(const String& body);
  void startScan(uint32_t nowMs);
  void collectScan();

  WebServer server_{80};
  Context ctx_{};
  String networks_[kMaxNetworks];
  uint8_t networkCount_ = 0;
  bool scanning_ = false;
  uint32_t lastScanMs_ = 0;
  bool hadScan_ = false;
};

}  // namespace sc
