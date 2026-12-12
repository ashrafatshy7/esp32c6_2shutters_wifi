#pragma once
// Thin wrapper around the ESP-IDF MQTT client (built into the Arduino core, so no
// extra library). The client runs in its own task and reconnects by itself;
// received messages are queued and handled in the main loop, so all application
// state is only touched from one task.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <mqtt_client.h>

#include <atomic>

#include "../config/Config.h"

namespace sc {

class MqttService {
 public:
  struct Message {
    char topic[128];
    char payload[256];  // commands and settings patches from Home Assistant
  };

  // willTopic receives "offline" (retained) when the connection drops.
  bool begin(const MqttConfig& cfg, const char* clientId, const char* willTopic);
  void start();  // call when the network is up; safe to call again
  bool configured() const { return client_ != nullptr; }
  bool connected() const { return connected_.load(); }
  bool takeConnectedEvent() { return connectedEvent_.exchange(false); }
  bool receive(Message& out);

  bool publish(const char* topic, const char* payload, bool retain, int qos = 0);
  bool subscribe(const char* topic, int qos = 0);
  // Bytes waiting to be sent (used to pace the discovery messages).
  int outboxBytes() const;
  const char* stateName() const;

 private:
  static void onEvent(void* arg, esp_event_base_t base, int32_t id, void* data);
  void handle(esp_mqtt_event_handle_t e);

  esp_mqtt_client_handle_t client_ = nullptr;
  QueueHandle_t inbox_ = nullptr;
  bool started_ = false;
  std::atomic<bool> connected_{false};
  std::atomic<bool> connectedEvent_{false};
  std::atomic<bool> refused_{false};
  std::atomic<uint32_t> dropped_{0};
};

}  // namespace sc
