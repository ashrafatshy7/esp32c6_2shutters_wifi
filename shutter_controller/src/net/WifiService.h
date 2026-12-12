#pragma once
// Wi-Fi station with a fallback setup access point and captive portal.
//  * No SSID configured: the access point stays open (named after the hostname).
//  * SSID configured but not connected after connect_timeout_s: the access point
//    opens next to the station, and the network is retried every ap_retry_s
//    while nobody is connected to the access point.
//  * requireSetup(true) (Home Assistant not reachable) also opens it, next to a
//    working station, and keeps it open.
//  * Otherwise, once connected, the access point closes when it has no clients.
// Also runs mDNS (<hostname>.local) and ArduinoOTA once the station has an IP.

#include <Arduino.h>
#include <DNSServer.h>
#include <WiFi.h>

#include <atomic>

#include "../config/Config.h"

namespace sc {

class WifiService {
 public:
  void begin(const AppConfig& cfg);
  void loop(uint32_t nowMs);

  bool connected() const { return WiFi.status() == WL_CONNECTED; }
  bool apActive() const { return apActive_; }
  void requireSetup(bool on) { setupRequired_ = on; }
  // Opens the setup page for a while (button in Home Assistant).
  void openSetup(uint32_t nowMs, uint32_t forMs) {
    manualSetup_ = true;
    manualSetupUntilMs_ = nowMs + forMs;
  }
  // True once after every new connection (the IP is ready).
  bool takeConnectedEvent();
  IPAddress ip() const { return WiFi.localIP(); }
  IPAddress apIp() const { return WiFi.softAPIP(); }
  int8_t rssi() const { return connected() ? WiFi.RSSI() : 0; }
  const char* stateName() const;

 private:
  void startStation();
  void startAccessPoint(uint32_t nowMs);
  void stopAccessPoint();
  void startServices();

  const AppConfig* cfg_ = nullptr;
  DNSServer dns_;
  bool hasSsid_ = false;
  bool setupRequired_ = false;
  bool manualSetup_ = false;
  uint32_t manualSetupUntilMs_ = 0;
  bool apActive_ = false;
  bool wasConnected_ = false;
  bool connectedEvent_ = false;
  bool servicesStarted_ = false;
  uint32_t staStartMs_ = 0;
  uint32_t lastRetryMs_ = 0;
  uint32_t apIdleSinceMs_ = 0;
  std::atomic<uint8_t> disconnectReason_{0};
};

}  // namespace sc
