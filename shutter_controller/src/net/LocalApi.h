#pragma once
// The local control API (docs/PROTOCOL.md), answered in the main loop:
// device info, claiming (ownership), WebSocket sessions with mutual
// authentication and signed frames, commands, and live state events (also when
// a physical button or the remote moves a shutter).
// Works without internet and without Home Assistant.

#include <Arduino.h>
#include <ArduinoJson.h>

#include <functional>

#include "../config/Config.h"
#include "../core/MainBridge.h"

namespace sc {

class ConfigStore;
class ShutterController;
class WifiService;
class MqttService;
class DeviceIdentity;
class ClientRegistry;
class StatusLed;
class LocalServer;

class LocalApi {
 public:
  // Applies a settings patch (App::applySettings). Returns false with errors.
  using PatchFn = std::function<bool(JsonVariantConst patch, String& errors, bool& restarting)>;

  struct Context {
    AppConfig* cfg;
    ConfigStore* store;
    ShutterController* shutters;
    WifiService* wifi;
    MqttService* mqtt;
    DeviceIdentity* identity;
    ClientRegistry* clients;
    StatusLed* led;
    PatchFn applyPatch;
  };

  void begin(const Context& ctx, LocalServer& server);
  void loop(uint32_t nowMs);

  // MainBridge jobs (main loop).
  void info(BridgeJob& j);
  void claimChallenge(BridgeJob& j);
  void claim(BridgeJob& j);
  void wsMessage(BridgeJob& j);
  void wsClosed(int fd);

  // Drops every session of a client (it was removed).
  void dropClient(const char* clientId);
  uint8_t sessionCount() const;

 private:
  // At most kMaxSessions signed-in apps; two more slots let a phone sign in
  // again (and replace its own stale session) while the table is full.
  static constexpr uint8_t kMaxSessions = 4;
  static constexpr uint8_t kSlots = kMaxSessions + 2;
  enum class Phase : uint8_t { Free, New, Challenged, Authed };
  struct Session {
    Phase phase;
    int fd;
    char clientId[33];
    char cnonce[33];
    char nonce[33];
    uint8_t key[32];
    uint32_t rxSeq;
    uint32_t txSeq;
    uint32_t openedMs;
    uint32_t lastRxMs;  // last frame from the app (it pings while open)
    bool needState;
  };

  Session* sessionFor(int fd, bool create);
  void freeSession(Session& s);
  void closeSession(Session& s);
  void handshake(Session& s, JsonObjectConst msg, BridgeJob& j);
  void command(Session& s, const char* json, BridgeJob& j);
  void execute(Session& s, JsonObjectConst req, JsonObject reply);
  bool shutterCommand(JsonObjectConst req, JsonObject reply);
  void buildState(JsonObject out);
  void buildSettings(JsonObject out);
  String signedFrame(Session& s, JsonDocument& doc);
  void randomHex(char* out, size_t bytes);
  bool claimAllowed() const;
  bool authLocked(uint32_t nowMs) const;
  void noteAuthFailure(uint32_t nowMs);
  uint32_t stateSignature() const;

  Context ctx_{};
  LocalServer* server_ = nullptr;
  Session sessions_[kSlots] = {};

  char claimNonce_[33] = {};
  uint32_t claimNonceUntilMs_ = 0;
  uint8_t authFailures_ = 0;
  uint32_t authWindowMs_ = 0;
  uint32_t lockedUntilMs_ = 0;

  uint32_t lastSignature_ = 0;
  uint32_t lastEventMs_ = 0;
  bool provisionPending_ = false;
  bool provisionSoftAp_ = false;
  uint32_t provisionAtMs_ = 0;
};

}  // namespace sc
