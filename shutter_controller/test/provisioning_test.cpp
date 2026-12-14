// Host test: the Wi-Fi provisioning / connectivity state machine with a
// recording fake of the Wi-Fi driver. Covers EZ success / timeout / fallback,
// AP mode with a wrong password and retry, timeouts restoring the previous
// network, reconnection backoff (router restart), no provisioning loops, and
// the millis() wrap.

#include <stdio.h>

#include <string>
#include <vector>

#include "../src/net/ProvisioningFsm.h"

using namespace sc;

static int gFailures = 0;
#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++gFailures;                                             \
    }                                                          \
  } while (0)

class FakePort : public ProvisioningPort {
 public:
  bool saved = true;          // a network is saved
  std::string savedSsid = "home";
  std::string pendingSsid;    // received, not verified
  bool failSmartConfigStart = false;
  bool failSoftApStart = false;
  bool scRunning = false, apRunning = false;
  int connects = 0, scStarts = 0, apStarts = 0, commits = 0;
  std::vector<std::string> log;

  bool hasSavedCredentials() const override { return saved; }
  void connectSaved() override {
    ++connects;
    log.push_back("connect");
  }
  void disconnectStation() override { log.push_back("disconnect"); }
  bool startSmartConfig() override {
    if (failSmartConfigStart) return false;
    ++scStarts;
    scRunning = true;
    return true;
  }
  void stopSmartConfig() override { scRunning = false; }
  bool startSoftAp() override {
    if (failSoftApStart) return false;
    ++apStarts;
    apRunning = true;
    return true;
  }
  void stopSoftAp() override { apRunning = false; }
  bool commitPending() override {
    if (pendingSsid.empty()) return false;
    savedSsid = pendingSsid;
    saved = true;
    pendingSsid.clear();
    ++commits;
    return true;
  }
  void discardPending() override { pendingSsid.clear(); }
  uint32_t random32() override { return 0; }
};

struct Rig {
  FakePort port;
  ProvisioningFsm fsm;
  ProvisioningFsm::Settings s;
  uint32_t now;
  explicit Rig(bool saved = true, uint32_t start = 1000) : now(start) {
    port.saved = saved;
    if (!saved) port.savedSsid.clear();
  }
  void begin() { fsm.begin(port, s, now); }
  void advance(uint32_t ms, uint32_t step = 100) {
    for (uint32_t t = 0; t < ms; t += step) {
      now += step;
      fsm.tick(now);
    }
  }
  ProvState state() const { return fsm.state(); }
};

static void testBoot() {
  printf("Boot\n");
  {
    Rig r(true);
    r.begin();
    CHECK(r.state() == ProvState::WifiConnecting);
    CHECK(r.port.connects == 1 && r.port.apStarts == 0 && r.port.scStarts == 0);
    r.fsm.onStaConnected(r.now);
    CHECK(r.state() == ProvState::Ready);
    CHECK(r.fsm.takeConnectedEvent() && !r.fsm.takeConnectedEvent());
    CHECK(!r.fsm.pairingOpen());  // no pairing window without new provisioning
  }
  {
    Rig r(false);  // nothing saved: AP mode opens for the first setup (configurable)
    r.begin();
    CHECK(r.state() == ProvState::SoftAp && r.port.apRunning);
  }
  {
    Rig r(false);
    r.s.softApWhenUnconfigured = false;
    r.begin();
    CHECK(r.state() == ProvState::Unconfigured && !r.port.apRunning && r.port.connects == 0);
  }
  {
    Rig r(true);  // saved network unreachable for a long time: never enters provisioning
    r.begin();
    for (int i = 0; i < 40; ++i) {
      r.advance(r.s.connectTimeoutMs + r.s.backoffMaxMs + 1000, 500);
      r.fsm.onStaDisconnected(LinkFailure::NetworkNotFound, r.now);
    }
    CHECK(!r.fsm.provisioning() && r.port.apStarts == 0 && r.port.scStarts == 0);
    CHECK(r.state() == ProvState::Reconnecting || r.state() == ProvState::WifiConnecting);
  }
}

static void testSmartConfigSuccess() {
  printf("EZ mode success\n");
  Rig r(true);
  r.begin();
  r.fsm.onStaConnected(r.now);
  r.fsm.request(ProvMode::SmartConfig, r.now);
  CHECK(r.state() == ProvState::SmartConfig && r.port.scRunning);
  CHECK(r.fsm.phase() == ProvisioningFsm::Phase::Listening);
  r.advance(10000);
  r.port.pendingSsid = "new";
  r.fsm.onSmartConfigCredentials(true, r.now);
  CHECK(r.fsm.phase() == ProvisioningFsm::Phase::Verifying);
  CHECK(r.port.savedSsid == "home");  // credentials alone are not success
  r.advance(3000);
  r.fsm.onStaConnected(r.now);  // got an IP with the new network
  CHECK(r.fsm.phase() == ProvisioningFsm::Phase::Succeeded);
  CHECK(r.port.savedSsid == "home");  // still waiting for the ack to the phone
  r.fsm.onSmartConfigAckSent(r.now);
  CHECK(r.port.savedSsid == "new" && r.port.commits == 1);
  CHECK(!r.port.scRunning);  // stopped and freed
  CHECK(r.state() == ProvState::DeviceRegistering && r.fsm.pairingOpen());
  r.fsm.onClaimed(r.now);
  CHECK(r.state() == ProvState::Ready && !r.fsm.pairingOpen());
}

static void testSmartConfigAckLost() {
  printf("EZ mode: ack never confirmed still completes\n");
  Rig r(true);
  r.begin();
  r.fsm.request(ProvMode::SmartConfig, r.now);
  r.port.pendingSsid = "new";
  r.fsm.onSmartConfigCredentials(true, r.now);
  r.fsm.onStaConnected(r.now);
  r.advance(r.s.ackWaitMs + 200);
  CHECK(r.port.savedSsid == "new" && r.state() == ProvState::DeviceRegistering);
  r.advance(r.s.pairingWindowMs + 1000);
  CHECK(r.state() == ProvState::Ready && !r.fsm.pairingOpen());  // window closes by itself
}

static void testSmartConfigTimeoutFallback() {
  printf("EZ mode timeout -> AP mode fallback -> AP timeout -> previous network\n");
  Rig r(true);
  r.begin();
  r.fsm.onStaConnected(r.now);
  r.fsm.request(ProvMode::SmartConfig, r.now);
  r.advance(r.s.smartConfigTimeoutMs - 200);
  CHECK(r.state() == ProvState::SmartConfig);
  r.advance(400);
  CHECK(r.state() == ProvState::SoftAp && !r.port.scRunning && r.port.apRunning);
  CHECK(r.port.apStarts == 1);
  CHECK(std::string(r.fsm.lastError()) == "EZ mode timed out");
  const int connects = r.port.connects;
  r.advance(r.s.softApTimeoutMs + 200, 1000);
  CHECK(r.state() == ProvState::WifiConnecting && !r.port.apRunning);
  CHECK(r.port.connects == connects + 1 && r.port.savedSsid == "home");  // previous config restored
  r.advance(600000, 1000);  // no loop back into provisioning
  CHECK(r.port.apStarts == 1 && r.port.scStarts == 1);
}

static void testSmartConfigNoFallback() {
  printf("EZ mode timeout without fallback\n");
  Rig r(true);
  r.s.fallbackToSoftAp = false;
  r.begin();
  r.fsm.request(ProvMode::SmartConfig, r.now);
  r.advance(r.s.smartConfigTimeoutMs + 200);
  CHECK(r.state() == ProvState::WifiConnecting && r.port.apStarts == 0);
}

static void testSmartConfigWrongPassword() {
  printf("EZ mode wrong password -> AP mode (credentials kept by the app)\n");
  Rig r(true);
  r.begin();
  r.fsm.request(ProvMode::SmartConfig, r.now);
  r.port.pendingSsid = "new";
  r.fsm.onSmartConfigCredentials(true, r.now);
  r.fsm.onStaDisconnected(LinkFailure::WrongPassword, r.now);
  CHECK(r.state() == ProvState::SoftAp);
  CHECK(r.port.savedSsid == "home" && r.port.pendingSsid.empty());
  CHECK(std::string(r.fsm.lastError()) == "wrong Wi-Fi password");
  CHECK(r.fsm.lastFailure() == LinkFailure::WrongPassword);
}

static void testSmartConfigInvalidAndVerifyTimeout() {
  printf("EZ mode invalid data / joining timeout\n");
  {
    Rig r(true);
    r.s.fallbackToSoftAp = false;
    r.begin();
    r.fsm.request(ProvMode::SmartConfig, r.now);
    r.fsm.onSmartConfigCredentials(false, r.now);
    CHECK(r.state() == ProvState::WifiConnecting);
  }
  {
    Rig r(true);
    r.begin();
    r.fsm.request(ProvMode::SmartConfig, r.now);
    r.port.pendingSsid = "new";
    r.fsm.onSmartConfigCredentials(true, r.now);
    r.advance(r.s.verifyTimeoutMs + 200);
    CHECK(r.state() == ProvState::SoftAp && r.port.savedSsid == "home");
  }
}

static void testSoftAp() {
  printf("AP mode: wrong password, retry, success\n");
  Rig r(true);
  r.begin();
  r.fsm.onStaConnected(r.now);
  r.fsm.request(ProvMode::SoftAp, r.now);
  CHECK(r.state() == ProvState::SoftAp && r.port.apRunning);
  r.port.pendingSsid = "new";
  r.fsm.onSoftApCredentials(r.now);
  CHECK(r.fsm.phase() == ProvisioningFsm::Phase::Verifying);
  r.fsm.onSoftApFailure(LinkFailure::WrongPassword, r.now);
  CHECK(r.state() == ProvState::SoftAp && r.fsm.phase() == ProvisioningFsm::Phase::Listening);
  CHECK(r.port.apRunning && r.port.savedSsid == "home");
  CHECK(std::string(r.fsm.lastError()) == "wrong Wi-Fi password");
  r.port.pendingSsid = "new";
  r.fsm.onSoftApCredentials(r.now);
  r.fsm.onSoftApSuccess(r.now);
  CHECK(r.port.savedSsid == "new");  // saved once verified
  CHECK(r.port.apRunning);           // lingers so the app reads the result
  r.advance(r.s.softApLingerMs + 200);
  CHECK(!r.port.apRunning);
  CHECK(r.state() == ProvState::DeviceRegistering && r.fsm.pairingOpen());
}

static void testSoftApTimeoutDuringVerify() {
  printf("AP mode deadline while joining: extended once\n");
  Rig r(true);
  r.begin();
  r.fsm.request(ProvMode::SoftAp, r.now);
  r.advance(r.s.softApTimeoutMs - 1000, 1000);
  r.port.pendingSsid = "new";
  r.fsm.onSoftApCredentials(r.now);
  r.advance(2000);
  CHECK(r.state() == ProvState::SoftAp);  // the running attempt may finish
  r.fsm.onSoftApSuccess(r.now);
  r.advance(r.s.softApLingerMs + 200);
  CHECK(r.state() == ProvState::DeviceRegistering && r.port.savedSsid == "new");
}

static void testManualCancelAndModeSwitch() {
  printf("Cancel, switching modes, start failures\n");
  {
    Rig r(true);
    r.begin();
    r.fsm.request(ProvMode::SmartConfig, r.now);
    r.fsm.request(ProvMode::SoftAp, r.now);  // manual AP mode while in EZ mode
    CHECK(r.state() == ProvState::SoftAp && !r.port.scRunning && r.port.apRunning);
    r.fsm.cancelProvisioning(r.now);
    CHECK(r.state() == ProvState::WifiConnecting && !r.port.apRunning);
  }
  {
    Rig r(true);
    r.begin();
    r.port.failSoftApStart = true;
    r.fsm.request(ProvMode::SoftAp, r.now);
    CHECK(r.state() == ProvState::Error);
    r.advance(r.s.errorRecoveryMs + 200);
    CHECK(r.state() == ProvState::WifiConnecting);
  }
  {
    Rig r(false);
    r.s.softApWhenUnconfigured = false;
    r.begin();
    r.fsm.request(ProvMode::SmartConfig, r.now);
    r.advance(r.s.smartConfigTimeoutMs + 200);
    CHECK(r.state() == ProvState::SoftAp);
    r.advance(r.s.softApTimeoutMs + 200, 1000);
    CHECK(r.state() == ProvState::Unconfigured);  // nothing to restore
  }
}

static void testReconnect() {
  printf("Router restart: reconnect with backoff\n");
  Rig r(true);
  r.begin();
  r.fsm.onStaConnected(r.now);
  CHECK(r.state() == ProvState::Ready);
  r.fsm.takeConnectedEvent();
  r.fsm.onStaDisconnected(LinkFailure::Other, r.now);  // router went down
  CHECK(r.state() == ProvState::Reconnecting);
  const int base = r.port.connects;
  r.advance(100);
  CHECK(r.port.connects == base + 1);  // first retry at once
  // Each failed attempt waits longer: 2, 4, 8 ... s, capped at backoffMaxMs.
  std::vector<uint32_t> gaps;
  for (int i = 0; i < 9; ++i) {
    r.fsm.onStaDisconnected(LinkFailure::NetworkNotFound, r.now);
    const uint32_t failedAt = r.now;
    const int before = r.port.connects;
    while (r.port.connects == before) r.advance(100);
    gaps.push_back(r.now - failedAt);
  }
  CHECK(gaps[0] >= 2000 && gaps[0] < 2300);
  CHECK(gaps[1] >= 4000 && gaps[1] < 4300);
  CHECK(gaps[2] >= 8000 && gaps[2] < 8300);
  CHECK(gaps[8] >= r.s.backoffMaxMs && gaps[8] < r.s.backoffMaxMs + 300);
  CHECK(std::string(r.fsm.lastError()) == "Wi-Fi network not found");
  r.fsm.onStaConnected(r.now);  // router back
  CHECK(r.state() == ProvState::Ready && r.fsm.attempt() == 0 && r.fsm.takeConnectedEvent());
  CHECK(r.port.apStarts == 0 && r.port.scStarts == 0);

  // An attempt that never answers times out by itself.
  r.fsm.onStaDisconnected(LinkFailure::Other, r.now);
  r.advance(100);
  r.advance(r.s.connectTimeoutMs + 200);
  CHECK(r.state() == ProvState::Reconnecting && !r.fsm.attemptRunning());
  // A disconnect we caused ourselves does not count as a failure.
  r.advance(3000);
  CHECK(r.fsm.attemptRunning());
  r.fsm.onStaDisconnected(LinkFailure::None, r.now);
  CHECK(r.fsm.attemptRunning());
}

static void testBackoffFunction() {
  printf("Backoff\n");
  CHECK(backoffDelayMs(1, 2000, 120000, 0) == 2000);
  CHECK(backoffDelayMs(2, 2000, 120000, 0) == 4000);
  CHECK(backoffDelayMs(7, 2000, 120000, 0) == 120000);
  CHECK(backoffDelayMs(250, 2000, 120000, 0) == 120000);
  CHECK(backoffDelayMs(1, 2000, 120000, 0xFFFFFFFFu) <= 2200);  // jitter at most 10 %
  CHECK(backoffDelayMs(0, 2000, 120000, 0) == 2000);
}

static void testWrap() {
  printf("millis() overflow\n");
  Rig r(true, 0xFFFFFFFFu - 20000);
  r.begin();
  r.fsm.request(ProvMode::SmartConfig, r.now);
  r.advance(r.s.smartConfigTimeoutMs - 500);  // crosses the wrap
  CHECK(r.state() == ProvState::SmartConfig);
  r.advance(700);
  CHECK(r.state() == ProvState::SoftAp);
  CHECK(r.fsm.remainingS(r.now) > 290 && r.fsm.remainingS(r.now) <= 300);
}

int main() {
  testBoot();
  testSmartConfigSuccess();
  testSmartConfigAckLost();
  testSmartConfigTimeoutFallback();
  testSmartConfigNoFallback();
  testSmartConfigWrongPassword();
  testSmartConfigInvalidAndVerifyTimeout();
  testSoftAp();
  testSoftApTimeoutDuringVerify();
  testManualCancelAndModeSwitch();
  testReconnect();
  testBackoffFunction();
  testWrap();
  if (gFailures) {
    printf("%d check(s) failed\n", gFailures);
    return 1;
  }
  printf("All provisioning tests passed\n");
  return 0;
}
