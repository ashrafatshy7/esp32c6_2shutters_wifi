#pragma once
// Home Assistant over MQTT: the two covers, all settings (see HaEntities.h),
// remote learning and diagnostics.
//
// Topics (<base> = mqtt.base_topic, N = 1 or 2):
//   <base>/status                 online / offline (retained, last will)
//   <base>/shutterN/state         opening / closing / open / closed / stopped (retained)
//   <base>/shutterN/position      0..100, 100 = open (retained)
//   <base>/shutterN/set           OPEN / CLOSE / STOP              (command)
//   <base>/shutterN/set_position  0..100                           (command)
//   <base>/settings               all settings as JSON, passwords masked (retained)
//   <base>/settings/set           JSON merge patch                 (command)
//   <base>/learn                  remote learning progress (retained)
//   <base>/diag                   {"rssi":..,"uptime_s":..,"ip":..} (retained)
//   <base>/rf/last                last remote code heard (JSON)
//   <base>/cmd                    restart | setup | learn N up|stop|down | learn cancel | calibrate N 0..100

#include <Arduino.h>
#include <ArduinoJson.h>

#include <functional>

#include "../config/Config.h"
#include "HaEntities.h"
#include "MqttService.h"

namespace sc {

class ConfigStore;
class ShutterController;
class WifiService;
class RfReceiver;

class HaBridge {
 public:
  // Receives settings patches from Home Assistant. When a patch is not applied,
  // call settingsRejected() so Home Assistant shows the stored values again.
  using PatchHandler = std::function<void(JsonVariantConst patch)>;

  void begin(const AppConfig& cfg, const ConfigStore& store, MqttService& mqtt, ShutterController& shutters,
             WifiService& wifi, RfReceiver& rx, PatchHandler onPatch);
  void loop(uint32_t nowMs);
  void settingsRejected() { settingsDirty_ = true; }

 private:
  void announce(uint32_t nowMs);
  bool publishDiscoveryItem(uint16_t n);  // false when n is past the last item
  void clearDiscovery(const char* component, const char* id);
  void publishCover(uint8_t i);
  void publishSetting(const ha::Entity& e, int shutter);
  void publishFixed(uint8_t which);
  void publishShutter(uint8_t i);
  void publishSettings();
  void publishLearn();
  void publishDiag(uint32_t nowMs);
  void publishLastRf();
  void handle(const MqttService::Message& m);
  void handleCommand(const char* payload);

  void topic(char* out, size_t cap, const char* suffix) const;
  void startEntity(JsonDocument& doc, const char* id, const char* name) const;
  void sendDiscovery(const char* component, const char* id, const JsonDocument& doc);

  const AppConfig* cfg_ = nullptr;
  const ConfigStore* store_ = nullptr;
  MqttService* mqtt_ = nullptr;
  ShutterController* shutters_ = nullptr;
  WifiService* wifi_ = nullptr;
  RfReceiver* rx_ = nullptr;
  PatchHandler onPatch_;
  char uid_[16] = {};

  uint16_t discoveryNext_ = 0;
  bool discoveryPending_ = false;
  uint32_t published_[kShutterCount] = {};
  uint32_t lastPublishMs_[kShutterCount] = {};
  bool lastMoving_[kShutterCount] = {};
  uint32_t settingsRevision_ = 0;
  bool settingsDirty_ = false;
  uint32_t learnRevision_ = 0;
  uint32_t lastDiagMs_ = 0;
  uint32_t rfRevision_ = 0;
};

}  // namespace sc
