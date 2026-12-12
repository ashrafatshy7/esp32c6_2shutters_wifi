#include "WifiService.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>

#include "../core/Log.h"

namespace sc {
namespace {
constexpr const char* kTag = "wifi";
constexpr uint16_t kDnsPort = 53;
constexpr uint32_t kApCloseAfterMs = 60000;  // connected and no AP clients for this long
}  // namespace

void WifiService::begin(const AppConfig& cfg) {
  cfg_ = &cfg;
  hasSsid_ = cfg.wifi.ssid[0] != '\0';

  WiFi.persistent(false);  // credentials live in our config, not in the Wi-Fi driver's flash
  WiFi.setHostname(cfg.device.hostname);
  WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t info) {
    disconnectReason_.store(info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  if (hasSsid_) {
    startStation();
  } else {
    SC_LOGW(kTag, "No Wi-Fi network configured");
    startAccessPoint(millis());
  }
}

void WifiService::startStation() {
  WiFi.mode(apActive_ ? WIFI_AP_STA : WIFI_STA);
  WiFi.setSleep(false);  // lower latency for MQTT
  WiFi.setAutoReconnect(!apActive_);
  WiFi.begin(cfg_->wifi.ssid, cfg_->wifi.password);
  staStartMs_ = lastRetryMs_ = millis();
  SC_LOGI(kTag, "Connecting to \"%s\"", cfg_->wifi.ssid);
}

void WifiService::startAccessPoint(uint32_t nowMs) {
  if (apActive_) return;
  WiFi.mode(hasSsid_ ? WIFI_AP_STA : WIFI_AP);
  // While the access point is used, the station must not hop channels on its own.
  WiFi.setAutoReconnect(false);
  const char* pass = cfg_->wifi.apPassword[0] ? cfg_->wifi.apPassword : nullptr;
  if (!WiFi.softAP(cfg_->device.hostname, pass)) {
    SC_LOGE(kTag, "Cannot start the setup access point");
    return;
  }
  apActive_ = true;
  apIdleSinceMs_ = nowMs;
  dns_.setErrorReplyCode(DNSReplyCode::NoError);
  dns_.start(kDnsPort, "*", WiFi.softAPIP());
  SC_LOGW(kTag, "Setup access point \"%s\" (%s) open: http://%s/", cfg_->device.hostname, pass ? "password" : "open",
          WiFi.softAPIP().toString().c_str());
}

void WifiService::stopAccessPoint() {
  if (!apActive_) return;
  dns_.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  apActive_ = false;
  SC_LOGI(kTag, "Setup access point closed");
}

void WifiService::startServices() {
  if (servicesStarted_) return;
  servicesStarted_ = true;
  if (MDNS.begin(cfg_->device.hostname)) SC_LOGI(kTag, "mDNS: %s.local", cfg_->device.hostname);
  ArduinoOTA.setHostname(cfg_->device.hostname);
  ArduinoOTA.setMdnsEnabled(false);  // mDNS is already running
  if (cfg_->device.otaPassword[0]) ArduinoOTA.setPassword(cfg_->device.otaPassword);
  ArduinoOTA.onStart([]() { SC_LOGW(kTag, "OTA update started"); });
  ArduinoOTA.onEnd([]() { SC_LOGW(kTag, "OTA update finished, restarting"); });
  ArduinoOTA.onError([](ota_error_t e) { SC_LOGE(kTag, "OTA update failed (%u)", static_cast<unsigned>(e)); });
  ArduinoOTA.begin();
  MDNS.enableArduino(3232, cfg_->device.otaPassword[0] != '\0');
}

void WifiService::loop(uint32_t nowMs) {
  const bool isConnected = connected();
  if (isConnected && !wasConnected_) {
    SC_LOGI(kTag, "Connected to \"%s\", IP %s, signal %d dBm", cfg_->wifi.ssid, WiFi.localIP().toString().c_str(),
            WiFi.RSSI());
    connectedEvent_ = true;
    startServices();
  } else if (!isConnected && wasConnected_) {
    SC_LOGW(kTag, "Disconnected (reason %u)", disconnectReason_.load());
    staStartMs_ = lastRetryMs_ = nowMs;
  }
  wasConnected_ = isConnected;

  if (hasSsid_ && !isConnected) {
    if (!apActive_ && elapsedMs(nowMs, staStartMs_) >= cfg_->wifi.connectTimeoutS * 1000UL) {
      SC_LOGW(kTag, "Not connected after %u s (last reason %u)", cfg_->wifi.connectTimeoutS, disconnectReason_.load());
      startAccessPoint(nowMs);
    }
    // Retry the network only while nobody uses the setup access point.
    if (apActive_ && WiFi.softAPgetStationNum() == 0 && elapsedMs(nowMs, lastRetryMs_) >= cfg_->wifi.apRetryS * 1000UL) {
      lastRetryMs_ = nowMs;
      SC_LOGI(kTag, "Retrying \"%s\"", cfg_->wifi.ssid);
      WiFi.disconnect(false);
      WiFi.begin(cfg_->wifi.ssid, cfg_->wifi.password);
    }
  }

  if (manualSetup_ && timeReached(nowMs, manualSetupUntilMs_)) manualSetup_ = false;
  const bool keepOpen = setupRequired_ || manualSetup_;
  if (keepOpen && !apActive_) {
    SC_LOGW(kTag, "Opening the setup page (%s)", manualSetup_ ? "requested" : "Home Assistant is not reachable");
    startAccessPoint(nowMs);
  }
  if (apActive_) {
    dns_.processNextRequest();
    if (WiFi.softAPgetStationNum() > 0 || keepOpen) apIdleSinceMs_ = nowMs;
    if (isConnected && elapsedMs(nowMs, apIdleSinceMs_) >= kApCloseAfterMs) stopAccessPoint();
  }
  if (servicesStarted_) ArduinoOTA.handle();
}

bool WifiService::takeConnectedEvent() {
  const bool e = connectedEvent_;
  connectedEvent_ = false;
  return e;
}

const char* WifiService::stateName() const {
  if (connected()) return apActive_ ? "connected (setup AP open)" : "connected";
  if (!hasSsid_) return "setup access point";
  return apActive_ ? "not connected (setup AP open)" : "connecting";
}

}  // namespace sc
