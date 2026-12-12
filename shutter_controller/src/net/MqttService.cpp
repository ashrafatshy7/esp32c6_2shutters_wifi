#include "MqttService.h"

#include <string.h>

#include "../core/Log.h"

namespace sc {
namespace {
constexpr const char* kTag = "mqtt";
constexpr UBaseType_t kInboxDepth = 16;
constexpr int kBufferSize = 4096;  // discovery messages are ~1 KB, the settings ~1.5 KB
constexpr int kReconnectMs = 5000;
}  // namespace

bool MqttService::begin(const MqttConfig& cfg, const char* clientId, const char* willTopic) {
  if (!cfg.host[0]) {
    SC_LOGW(kTag, "MQTT host is not set");
    return false;
  }
  inbox_ = xQueueCreate(kInboxDepth, sizeof(Message));
  if (!inbox_) return false;

  char uri[96];
  snprintf(uri, sizeof(uri), "mqtt://%s:%u", cfg.host, cfg.port);

  // esp_mqtt_client_init copies every string, so locals are fine here.
  esp_mqtt_client_config_t c = {};
  c.broker.address.uri = uri;
  c.credentials.client_id = clientId;
  if (cfg.user[0]) c.credentials.username = cfg.user;
  if (cfg.password[0]) c.credentials.authentication.password = cfg.password;
  c.session.keepalive = cfg.keepaliveS;
  c.session.last_will.topic = willTopic;
  c.session.last_will.msg = "offline";
  c.session.last_will.qos = 1;
  c.session.last_will.retain = 1;
  c.network.reconnect_timeout_ms = kReconnectMs;
  c.buffer.size = kBufferSize;
  c.buffer.out_size = kBufferSize;

  client_ = esp_mqtt_client_init(&c);
  if (!client_) {
    SC_LOGE(kTag, "Cannot create the MQTT client");
    return false;
  }
  esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY, onEvent, this);
  SC_LOGI(kTag, "Broker %s as \"%s\"", uri, clientId);
  return true;
}

void MqttService::start() {
  if (!client_ || started_) return;
  started_ = esp_mqtt_client_start(client_) == ESP_OK;
  if (!started_) SC_LOGE(kTag, "Cannot start the MQTT client");
}

void MqttService::onEvent(void* arg, esp_event_base_t, int32_t, void* data) {
  static_cast<MqttService*>(arg)->handle(static_cast<esp_mqtt_event_handle_t>(data));
}

// Runs in the MQTT client's task.
void MqttService::handle(esp_mqtt_event_handle_t e) {
  switch (e->event_id) {
    case MQTT_EVENT_CONNECTED:
      refused_.store(false);
      connected_.store(true);
      connectedEvent_.store(true);
      SC_LOGI(kTag, "Connected");
      break;
    case MQTT_EVENT_DISCONNECTED:
      if (connected_.exchange(false)) SC_LOGW(kTag, "Disconnected");
      break;
    case MQTT_EVENT_ERROR:
      if (e->error_handle && e->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
        refused_.store(true);
        SC_LOGE(kTag, "Connection refused (code %d): check user and password",
                static_cast<int>(e->error_handle->connect_return_code));
      }
      break;
    case MQTT_EVENT_DATA: {
      // Our commands are short: ignore fragmented (large) messages.
      if (e->current_data_offset != 0 || e->data_len != e->total_data_len) break;
      if (e->retain) break;  // never act on retained commands (e.g. after a broker restart)
      Message m;
      const size_t tl = static_cast<size_t>(e->topic_len) < sizeof(m.topic) - 1 ? e->topic_len : sizeof(m.topic) - 1;
      const size_t dl = static_cast<size_t>(e->data_len) < sizeof(m.payload) - 1 ? e->data_len : sizeof(m.payload) - 1;
      memcpy(m.topic, e->topic, tl);
      m.topic[tl] = '\0';
      memcpy(m.payload, e->data, dl);
      m.payload[dl] = '\0';
      if (xQueueSend(inbox_, &m, 0) != pdTRUE) dropped_.fetch_add(1);
      break;
    }
    default:
      break;
  }
}

bool MqttService::receive(Message& out) { return inbox_ && xQueueReceive(inbox_, &out, 0) == pdTRUE; }

bool MqttService::publish(const char* topic, const char* payload, bool retain, int qos) {
  if (!client_ || !connected()) return false;
  // enqueue: never blocks the caller; the MQTT task sends it.
  return esp_mqtt_client_enqueue(client_, topic, payload, 0, qos, retain ? 1 : 0, true) >= 0;
}

bool MqttService::subscribe(const char* topic, int qos) {
  if (!client_ || !connected()) return false;
  return esp_mqtt_client_subscribe_single(client_, topic, qos) >= 0;
}

int MqttService::outboxBytes() const { return client_ ? esp_mqtt_client_get_outbox_size(client_) : 0; }

const char* MqttService::stateName() const {
  if (!client_) return "not set up";
  if (connected()) return "connected";
  return refused_.load() ? "login refused (check user and password)" : "not connected";
}

}  // namespace sc
