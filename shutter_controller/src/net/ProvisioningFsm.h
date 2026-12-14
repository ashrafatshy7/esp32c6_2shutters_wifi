#pragma once
// Wi-Fi provisioning and connectivity state machine. Pure C++ (host-tested):
// it decides, the Port carries the decisions out (WifiService on the device, a
// recorder in the tests). It never blocks; every call returns at once and time
// only comes from the nowMs arguments (millis(), wrap-safe).
//
//   IDLE               before begin()
//   UNCONFIGURED       no saved Wi-Fi network, nothing running: waits for the STOP gesture
//   SMARTCONFIG_MODE   ESPTouch V2 listening, then verifying the received network
//   SOFTAP_MODE        protected access point + Espressif provisioning (Security 2)
//   WIFI_CONNECTING    joining the saved network (first attempt after boot / restore)
//   WIFI_CONNECTED     got an IP (transient)
//   DEVICE_REGISTERING newly provisioned: the pairing window is open for the app to claim it
//   READY              connected and in normal operation
//   RECONNECTING       lost / failed: retries with exponential backoff, never re-provisions
//   ERROR              a provisioning service could not start: back to the previous setup
//
// Rules:
//  * New credentials are only saved (commitPending) once the station got an IP
//    with them; until then the previous working network stays saved.
//  * SmartConfig failure falls back to SoftAP (when enabled) exactly once; a
//    SoftAP timeout restores the previous network. Nothing loops back into
//    provisioning by itself.
//  * A valid saved configuration never enters provisioning automatically.

#include <stdint.h>

namespace sc {

enum class ProvState : uint8_t {
  Idle,
  Unconfigured,
  SmartConfig,
  SoftAp,
  WifiConnecting,
  WifiConnected,
  DeviceRegistering,
  Ready,
  Reconnecting,
  Error,
};

enum class ProvMode : uint8_t { SmartConfig, SoftAp };

// Why the station could not join a network (from the Wi-Fi disconnect reason).
enum class LinkFailure : uint8_t { None, WrongPassword, NetworkNotFound, Other };

const char* toString(ProvState s);

class ProvisioningPort {
 public:
  virtual ~ProvisioningPort() = default;
  virtual bool hasSavedCredentials() const = 0;
  virtual void connectSaved() = 0;       // (re)start the station with the saved network
  virtual void disconnectStation() = 0;  // stop trying
  virtual bool startSmartConfig() = 0;
  virtual void stopSmartConfig() = 0;
  virtual bool startSoftAp() = 0;
  virtual void stopSoftAp() = 0;
  virtual bool commitPending() = 0;      // save the verified new network
  virtual void discardPending() = 0;     // forget a received, unverified network
  virtual uint32_t random32() = 0;       // backoff jitter
};

class ProvisioningFsm {
 public:
  struct Settings {
    uint32_t smartConfigTimeoutMs = 60000;
    uint32_t softApTimeoutMs = 300000;
    uint32_t connectTimeoutMs = 30000;   // one connection attempt
    uint32_t verifyTimeoutMs = 30000;    // joining a network received during provisioning
    uint32_t backoffMinMs = 2000;
    uint32_t backoffMaxMs = 120000;
    uint32_t pairingWindowMs = 600000;
    uint32_t ackWaitMs = 4000;           // SmartConfig: wait this long for the ESPTouch ack
    uint32_t softApLingerMs = 5000;      // SoftAP: keep the AP up so the app reads the result
    uint32_t errorRecoveryMs = 10000;
    bool fallbackToSoftAp = true;
    bool softApWhenUnconfigured = true;
  };

  enum class Phase : uint8_t { None, Listening, Verifying, Succeeded };

  void begin(ProvisioningPort& port, const Settings& s, uint32_t nowMs);
  void setSettings(const Settings& s) { s_ = s; }

  // Requests (STOP gesture, the app, Home Assistant, the serial console).
  void request(ProvMode mode, uint32_t nowMs);
  void cancelProvisioning(uint32_t nowMs);
  void openPairingWindow(uint32_t nowMs);
  void closePairingWindow() { pairingUntilMs_ = 0; pairingOpen_ = false; }
  void onClaimed(uint32_t nowMs);

  // Events from the Wi-Fi driver / provisioning services (main loop only).
  void onStaConnected(uint32_t nowMs);
  void onStaDisconnected(LinkFailure why, uint32_t nowMs);
  void onSmartConfigCredentials(bool valid, uint32_t nowMs);
  void onSmartConfigAckSent(uint32_t nowMs);
  void onSoftApCredentials(uint32_t nowMs);
  void onSoftApSuccess(uint32_t nowMs);
  void onSoftApFailure(LinkFailure why, uint32_t nowMs);

  void tick(uint32_t nowMs);

  ProvState state() const { return state_; }
  Phase phase() const { return phase_; }
  bool provisioning() const { return state_ == ProvState::SmartConfig || state_ == ProvState::SoftAp; }
  bool pairingOpen() const { return pairingOpen_; }
  LinkFailure lastFailure() const { return lastFailure_; }
  const char* lastError() const { return lastError_; }
  uint8_t attempt() const { return attempt_; }
  // Seconds left in the current provisioning mode or pairing window (0 = none).
  uint32_t remainingS(uint32_t nowMs) const;
  // Changes on every state / phase change (the app and the LED follow it).
  uint32_t revision() const { return revision_; }
  // True once after every new connection (LED "success" flash).
  bool takeConnectedEvent() {
    const bool e = connectedEvent_;
    connectedEvent_ = false;
    return e;
  }
  // True while a reconnect attempt is running (LED: connecting, otherwise error).
  bool attemptRunning() const { return attemptRunning_; }

 private:
  void setState(ProvState s, uint32_t nowMs);
  void setPhase(Phase p);
  void enterSmartConfig(uint32_t nowMs);
  void enterSoftAp(uint32_t nowMs);
  void stopProvisioningServices();
  void failSmartConfig(const char* why, uint32_t nowMs);
  void restorePrevious(uint32_t nowMs);
  void connected(uint32_t nowMs);
  void scheduleReconnect(uint32_t nowMs);
  void fail(const char* why);

  ProvisioningPort* port_ = nullptr;
  Settings s_{};
  ProvState state_ = ProvState::Idle;
  Phase phase_ = Phase::None;
  uint32_t sinceMs_ = 0;
  uint32_t deadlineMs_ = 0;
  uint32_t phaseDeadlineMs_ = 0;
  bool extended_ = false;
  bool smartConfigRunning_ = false;
  bool softApRunning_ = false;
  bool newlyProvisioned_ = false;

  uint8_t attempt_ = 0;
  bool attemptRunning_ = false;
  uint32_t nextAttemptMs_ = 0;
  uint32_t attemptStartMs_ = 0;

  bool pairingOpen_ = false;
  uint32_t pairingUntilMs_ = 0;

  bool connectedEvent_ = false;
  LinkFailure lastFailure_ = LinkFailure::None;
  const char* lastError_ = "";
  uint32_t revision_ = 0;
};

// Exponential backoff with up to +10 % jitter: min, 2*min, 4*min ... capped at max.
uint32_t backoffDelayMs(uint8_t attempt, uint32_t minMs, uint32_t maxMs, uint32_t random);

}  // namespace sc
