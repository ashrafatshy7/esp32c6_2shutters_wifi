#include "WifiService.h"

#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <esp_random.h>
#include <esp_smartconfig.h>
#include <esp_wifi.h>
#include <network_provisioning/manager.h>
#include <network_provisioning/scheme_softap.h>
#include <string.h>

#include "../config/ConfigStore.h"
#include "../core/Log.h"
#include "../core/Sha256.h"
#include "../core/Version.h"
#include "../identity/DeviceIdentity.h"

namespace sc {
namespace {
constexpr const char* kTag = "wifi";
constexpr UBaseType_t kEventDepth = 12;
constexpr uint32_t kStopWaitMs = 3000;
constexpr uint32_t kProvConnAttempts = 3;

network_prov_security2_params_t gSec2{};
}  // namespace

// ------------------------------------------------------------ setup

void WifiService::startRadio(const char* hostname) {
  WiFi.persistent(false);  // credentials live in our configuration, not in the Wi-Fi driver's flash
  WiFi.setHostname(hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);  // ProvisioningFsm schedules the retries (backoff)
}

void WifiService::begin(AppConfig& cfg, ConfigStore& store, DeviceIdentity& identity, void* httpdHandlePtr) {
  cfg_ = &cfg;
  store_ = &store;
  identity_ = &identity;
  httpd_ = httpdHandlePtr;
  strlcpy(esptouchKey_, identity.secrets().esptouchKey, sizeof(esptouchKey_));
  events_ = xQueueCreate(kEventDepth, sizeof(Event));

  WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t info) {
    Event e{};
    e.type = Ev::Disconnected;
    e.reason = info.wifi_sta_disconnected.reason;
    push(e);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t) {
    Event e{};
    e.type = Ev::GotIp;
    push(e);
  }, ARDUINO_EVENT_WIFI_STA_GOT_IP);
  // The Arduino core joins the received network by itself (WiFi.begin) and stops
  // SmartConfig after the ack; we keep a copy to save it once it is verified.
  WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t info) {
    Event e{};
    e.type = Ev::ScCredentials;
    memcpy(e.ssid, info.sc_got_ssid_pswd.ssid, sizeof(info.sc_got_ssid_pswd.ssid));
    memcpy(e.password, info.sc_got_ssid_pswd.password, sizeof(info.sc_got_ssid_pswd.password));
    e.ssid[32] = e.password[64] = '\0';
    uint8_t rvd[64] = {};
    if (info.sc_got_ssid_pswd.type == SC_TYPE_ESPTOUCH_V2 && esp_smartconfig_get_rvd_data(rvd, sizeof(rvd)) == ESP_OK) {
      bool any = false;
      for (int i = 0; i < 16; ++i) any |= rvd[i] != 0;
      if (any) bytesToHex(rvd, 16, e.session);
    }
    push(e);
    memset(&e, 0, sizeof(e));
  }, ARDUINO_EVENT_SC_GOT_SSID_PSWD);
  WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t) {
    Event e{};
    e.type = Ev::ScAckDone;
    push(e);
  }, ARDUINO_EVENT_SC_SEND_ACK_DONE);
  esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, &WifiService::onProvEvent, this);

  if (!hasSavedCredentials()) SC_LOGW(kTag, "No Wi-Fi network saved");
  fsm_.begin(*this, fsmSettings(), millis());
  SC_LOGI(kTag, "State %s", toString(fsm_.state()));
}

ProvisioningFsm::Settings WifiService::fsmSettings() const {
  ProvisioningFsm::Settings s;
  s.smartConfigTimeoutMs = cfg_->prov.smartConfigTimeoutS * 1000UL;
  s.softApTimeoutMs = cfg_->prov.softApTimeoutS * 1000UL;
  s.connectTimeoutMs = cfg_->wifi.connectTimeoutS * 1000UL;
  s.backoffMaxMs = cfg_->wifi.apRetryS * 1000UL;
  s.pairingWindowMs = cfg_->prov.pairingWindowS * 1000UL;
  s.fallbackToSoftAp = cfg_->prov.fallbackToSoftAp;
  s.softApWhenUnconfigured = cfg_->prov.softApWhenUnconfigured;
  return s;
}

void WifiService::applySettings() { fsm_.setSettings(fsmSettings()); }

// ------------------------------------------------------------ events (other tasks)

void WifiService::push(const Event& e) {
  if (events_) xQueueSend(events_, &e, 0);
}

void WifiService::onProvEvent(void* arg, esp_event_base_t, int32_t id, void* data) {
  auto* self = static_cast<WifiService*>(arg);
  Event e{};
  switch (id) {
    case NETWORK_PROV_WIFI_CRED_RECV: {
      const wifi_sta_config_t* c = static_cast<const wifi_sta_config_t*>(data);
      e.type = Ev::ProvCredRecv;
      memcpy(e.ssid, c->ssid, 32);
      memcpy(e.password, c->password, 64);
      e.ssid[32] = e.password[64] = '\0';
      break;
    }
    case NETWORK_PROV_WIFI_CRED_FAIL:
      e.type = Ev::ProvCredFail;
      e.reason = *static_cast<const network_prov_wifi_sta_fail_reason_t*>(data) == NETWORK_PROV_WIFI_STA_AUTH_ERROR ? 1 : 2;
      break;
    case NETWORK_PROV_WIFI_CRED_SUCCESS:
      e.type = Ev::ProvCredSuccess;
      break;
    default:
      return;
  }
  self->push(e);
  memset(&e, 0, sizeof(e));
}

void WifiService::stopTask(void* arg) {
  auto* self = static_cast<WifiService*>(arg);
  // Stops the service (protocomm endpoints, AP) and frees it; may take a moment,
  // which is why it runs here and not in the main loop.
  network_prov_mgr_deinit();
  Event e{};
  e.type = Ev::ProvStopped;
  self->push(e);
  self->stopping_ = false;
  vTaskDelete(nullptr);
}

void WifiService::waitForStop() {
  const uint32_t start = millis();
  while (stopping_ && millis() - start < kStopWaitMs) delay(10);  // only when switching modes
}

// ------------------------------------------------------------ main loop

LinkFailure WifiService::classify(uint8_t reason) {
  switch (reason) {
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
      return LinkFailure::WrongPassword;
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
      return LinkFailure::NetworkNotFound;
    case WIFI_REASON_ASSOC_LEAVE:  // we left on purpose (new attempt, mode change)
      return LinkFailure::None;
    default:
      return LinkFailure::Other;
  }
}

bool WifiService::validCredentials(const char* ssid, const char* password) {
  const size_t s = strlen(ssid);
  const size_t p = strlen(password);
  if (s == 0 || s > 32) return false;
  if (p != 0 && (p < 8 || p > 64)) return false;  // open network, or WPA/WPA2/WPA3 passphrase
  for (size_t i = 0; i < p; ++i)
    if (static_cast<unsigned char>(password[i]) < 0x20) return false;
  return true;
}

void WifiService::handle(const Event& e, uint32_t nowMs) {
  switch (e.type) {
    case Ev::GotIp:
      if (manualTry_ && fsm_.state() == ProvState::SoftAp) {
        manualTry_ = false;
        SC_LOGI(kTag, "AP mode: joined \"%s\"", pendingSsid_);
        fsm_.onSoftApSuccess(nowMs);
      }
      fsm_.onStaConnected(nowMs);
      break;
    case Ev::Disconnected: {
      SC_LOGD(kTag, "Station disconnected (reason %u)", e.reason);
      const LinkFailure why = classify(e.reason);
      if (manualTry_ && fsm_.state() == ProvState::SoftAp && why != LinkFailure::None) {
        manualTry_ = false;
        WiFi.disconnect();
        SC_LOGW(kTag, "AP mode: could not join the network (%s)",
                why == LinkFailure::WrongPassword ? "wrong password" : "network not found or refused");
        fsm_.onSoftApFailure(why, nowMs);
      }
      fsm_.onStaDisconnected(why, nowMs);
      break;
    }
    case Ev::ScCredentials: {
      const bool ok = validCredentials(e.ssid, e.password);
      SC_LOGI(kTag, "EZ mode: received network \"%s\"%s", e.ssid, ok ? ", joining it" : " (not valid)");
      if (ok) {
        strlcpy(pendingSsid_, e.ssid, sizeof(pendingSsid_));
        strlcpy(pendingPassword_, e.password, sizeof(pendingPassword_));
        pendingValid_ = true;
        strlcpy(provSession_, e.session, sizeof(provSession_));
      } else {
        WiFi.disconnect();
      }
      fsm_.onSmartConfigCredentials(ok, nowMs);
      break;
    }
    case Ev::ScAckDone:
      SC_LOGI(kTag, "EZ mode: result sent to the phone");
      fsm_.onSmartConfigAckSent(nowMs);
      break;
    case Ev::ProvCredRecv:
      SC_LOGI(kTag, "AP mode: received network \"%s\", joining it", e.ssid);
      pendingValid_ = validCredentials(e.ssid, e.password);
      strlcpy(pendingSsid_, e.ssid, sizeof(pendingSsid_));
      strlcpy(pendingPassword_, e.password, sizeof(pendingPassword_));
      fsm_.onSoftApCredentials(nowMs);
      break;
    case Ev::ProvCredFail:
      SC_LOGW(kTag, "AP mode: could not join the network (%s); the app may retry",
              e.reason == 1 ? "wrong password" : "network not found");
      network_prov_mgr_reset_wifi_sm_state_on_failure();
      fsm_.onSoftApFailure(e.reason == 1 ? LinkFailure::WrongPassword : LinkFailure::NetworkNotFound, nowMs);
      break;
    case Ev::ProvCredSuccess:
      SC_LOGI(kTag, "AP mode: joined \"%s\"", pendingSsid_);
      fsm_.onSoftApSuccess(nowMs);
      break;
    case Ev::ProvStopped:
      // The provisioning manager may switch the driver to flash storage; our
      // configuration is the only saved copy of the network (WiFi.persistent(false)).
      esp_wifi_set_storage(WIFI_STORAGE_RAM);
      if (!softApActive_) {
        WiFi.softAPdisconnect(true);  // back to station only; the station link stays up
        if (!smartConfigActive_) WiFi.mode(WIFI_STA);
      }
      SC_LOGI(kTag, "AP mode closed");
      if (connectAfterStop_) connectSaved();
      break;
  }
}

void WifiService::loop(uint32_t nowMs) {
  Event e;
  while (events_ && xQueueReceive(events_, &e, 0) == pdTRUE) {
    const uint32_t rev = fsm_.revision();
    handle(e, nowMs);
    memset(&e, 0, sizeof(e));
    if (fsm_.revision() != rev) SC_LOGI(kTag, "State %s", toString(fsm_.state()));
  }
  const uint32_t rev = fsm_.revision();
  const ProvState before = fsm_.state();
  fsm_.tick(nowMs);
  if (fsm_.revision() != rev && fsm_.state() != before) {
    if (fsm_.lastError()[0] && (fsm_.state() == ProvState::Reconnecting || fsm_.state() == ProvState::SoftAp ||
                                fsm_.state() == ProvState::WifiConnecting || fsm_.state() == ProvState::Unconfigured))
      SC_LOGW(kTag, "State %s (%s)", toString(fsm_.state()), fsm_.lastError());
    else
      SC_LOGI(kTag, "State %s", toString(fsm_.state()));
  }

  const bool isConnected = connected();
  if (isConnected && !wasConnected_) {
    SC_LOGI(kTag, "Connected to \"%s\", IP %s, signal %d dBm", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
            WiFi.RSSI());
    connectedEvent_ = true;
    startServices();
  }
  wasConnected_ = isConnected;
  if (servicesStarted_) ArduinoOTA.handle();
}

bool WifiService::takeConnectedEvent() {
  const bool e = connectedEvent_;
  connectedEvent_ = false;
  return e;
}

const char* WifiService::stateName() const { return toString(fsm_.state()); }

void WifiService::startServices() {
  if (servicesStarted_) return;
  servicesStarted_ = true;
  if (MDNS.begin(cfg_->device.hostname)) {
    MDNS.addService("smarthome", "tcp", 80);
    MDNS.addServiceTxt("smarthome", "tcp", "id", identity_->deviceId());
    MDNS.addServiceTxt("smarthome", "tcp", "type", kDeviceType);
    MDNS.addServiceTxt("smarthome", "tcp", "fw", kFirmwareVersion);
    MDNS.addServiceTxt("smarthome", "tcp", "proto", "1");
    MDNS.addService("http", "tcp", 80);
    SC_LOGI(kTag, "mDNS: %s.local, _smarthome._tcp", cfg_->device.hostname);
  }
  ArduinoOTA.setHostname(cfg_->device.hostname);
  ArduinoOTA.setMdnsEnabled(false);  // mDNS is already running
  if (cfg_->device.otaPassword[0]) ArduinoOTA.setPassword(cfg_->device.otaPassword);
  ArduinoOTA.onStart([]() { SC_LOGW(kTag, "OTA update started"); });
  ArduinoOTA.onEnd([]() { SC_LOGW(kTag, "OTA update finished, restarting"); });
  ArduinoOTA.onError([](ota_error_t e) { SC_LOGE(kTag, "OTA update failed (%u)", static_cast<unsigned>(e)); });
  ArduinoOTA.begin();
  MDNS.enableArduino(3232, cfg_->device.otaPassword[0] != '\0');
}

bool WifiService::tryCredentials(const char* ssid, const char* password) {
  if (fsm_.state() != ProvState::SoftAp || fsm_.phase() == ProvisioningFsm::Phase::Succeeded) return false;
  if (!validCredentials(ssid, password)) return false;
  strlcpy(pendingSsid_, ssid, sizeof(pendingSsid_));
  strlcpy(pendingPassword_, password, sizeof(pendingPassword_));
  pendingValid_ = true;
  manualTry_ = true;
  WiFi.disconnect();
  WiFi.begin(pendingSsid_, pendingPassword_);  // the AP stays up (AP+STA)
  fsm_.onSoftApCredentials(millis());
  return true;
}

// ------------------------------------------------------------ ProvisioningPort

void WifiService::connectSaved() {
  if (stopping_) {  // AP mode is still closing: connect when it is done, without waiting here
    connectAfterStop_ = true;
    return;
  }
  connectAfterStop_ = false;
  if (!softApActive_ && !smartConfigActive_) WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // lower latency for the app and MQTT
  WiFi.setAutoReconnect(false);
  WiFi.begin(cfg_->wifi.ssid, cfg_->wifi.password);
  SC_LOGI(kTag, "Connecting to \"%s\"", cfg_->wifi.ssid);
}

void WifiService::disconnectStation() {
  connectAfterStop_ = false;
  WiFi.disconnect();
}

bool WifiService::startSmartConfig() {
  waitForStop();
  if (!WiFi.mode(WIFI_STA)) return false;
  esp_wifi_disconnect();
  provSession_[0] = '\0';
  smartconfig_start_config_t conf = SMARTCONFIG_START_CONFIG_DEFAULT();
  conf.esp_touch_v2_enable_crypt = true;  // AES with this device's own key
  conf.esp_touch_v2_key = esptouchKey_;
  if (esp_smartconfig_set_type(SC_TYPE_ESPTOUCH_V2) != ESP_OK || esp_smartconfig_start(&conf) != ESP_OK) {
    SC_LOGE(kTag, "EZ mode (SmartConfig) could not start");
    esp_smartconfig_stop();
    return false;
  }
  smartConfigActive_ = true;
  SC_LOGW(kTag, "EZ mode on for %u s: send the Wi-Fi network from the app", cfg_->prov.smartConfigTimeoutS);
  return true;
}

void WifiService::stopSmartConfig() {
  if (!smartConfigActive_) return;
  esp_smartconfig_stop();  // frees its buffers; harmless if the core already stopped it
  smartConfigActive_ = false;
  SC_LOGI(kTag, "EZ mode stopped");
}

bool WifiService::startSoftAp() {
  waitForStop();
  WiFi.disconnect();
  if (!WiFi.mode(WIFI_AP_STA)) return false;  // creates the AP interface and its DHCP server

  const char* salt;
  const char* verifier;
  uint16_t saltLen, verifierLen;
  if (!identity_->sec2Params(&salt, &saltLen, &verifier, &verifierLen)) return false;
  gSec2.salt = salt;
  gSec2.salt_len = saltLen;
  gSec2.verifier = verifier;
  gSec2.verifier_len = verifierLen;

  network_prov_mgr_config_t config = {};
  config.scheme = network_prov_scheme_softap;
  config.scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE;
  config.app_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE;
  config.network_prov_wifi_conn_cfg.wifi_conn_attempts = kProvConnAttempts;
  if (network_prov_mgr_init(config) != ESP_OK) {
    SC_LOGE(kTag, "AP mode: provisioning manager init failed");
    return false;
  }
  network_prov_scheme_softap_set_httpd_handle(httpd_);  // share the local server on port 80
  network_prov_mgr_disable_auto_stop(1000);              // we close the AP after the app saw the result
  const char* pass = strlen(cfg_->wifi.apPassword) >= 8 ? cfg_->wifi.apPassword : identity_->secrets().apPassword;
  const esp_err_t err = network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_2, &gSec2, identity_->apSsid(), pass);
  if (err != ESP_OK) {
    SC_LOGE(kTag, "AP mode could not start (%d)", static_cast<int>(err));
    network_prov_mgr_deinit();
    WiFi.mode(WIFI_STA);
    return false;
  }
  softApActive_ = true;
  SC_LOGW(kTag, "AP mode on for %u s: network \"%s\" (WPA2, password on the label)", cfg_->prov.softApTimeoutS,
          identity_->apSsid());
  return true;
}

void WifiService::stopSoftAp() {
  if (!softApActive_) return;
  softApActive_ = false;
  stopping_ = true;
  if (xTaskCreate(&WifiService::stopTask, "prov_stop", 4096, this, 5, nullptr) != pdPASS) {
    network_prov_mgr_deinit();  // fallback: inline
    stopping_ = false;
    Event e{};
    e.type = Ev::ProvStopped;
    push(e);
  }
}

bool WifiService::commitPending() {
  if (!pendingValid_) return false;
  JsonDocument patch;
  patch["wifi"]["ssid"] = pendingSsid_;
  patch["wifi"]["password"] = pendingPassword_;
  String errors, warnings;
  const bool ok = store_->applyPatch(*cfg_, patch.as<JsonVariantConst>(), errors, warnings);
  patch.clear();
  if (ok) SC_LOGI(kTag, "Verified network \"%s\" saved", pendingSsid_);
  else SC_LOGE(kTag, "Saving the new network failed:\n%s", errors.c_str());
  discardPending();
  return ok;
}

void WifiService::discardPending() {
  manualTry_ = false;
  memset(pendingSsid_, 0, sizeof(pendingSsid_));
  memset(pendingPassword_, 0, sizeof(pendingPassword_));
  pendingValid_ = false;
}

uint32_t WifiService::random32() { return esp_random(); }

}  // namespace sc
