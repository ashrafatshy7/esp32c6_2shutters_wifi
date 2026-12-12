// Host test for the configuration: defaults, JSON round trip, patches, secrets,
// validation and storage. Uses the Arduino shim in test/shim.

#include <ArduinoJson.h>
#include <Preferences.h>
#include <stdarg.h>
#include <stdio.h>

#include "../src/config/ConfigStore.h"
#include "../src/config/Defaults.h"
#include "../src/core/Log.h"
#include "../src/net/HaEntities.h"

using namespace sc;

// ---- host implementation of the logger (the firmware one needs FreeRTOS)
namespace sc {
static bool gQuiet = true;
void Log::begin(Print&) {}
void Log::setLevel(LogLevel) {}
LogLevel Log::level() { return LogLevel::Debug; }
void Log::write(LogLevel, const char* tag, const char* fmt, ...) {
  if (gQuiet) return;
  va_list a;
  va_start(a, fmt);
  printf("    [%s] ", tag);
  vprintf(fmt, a);
  printf("\n");
  va_end(a);
}
void Log::history(String& out) { out = ""; }
}  // namespace sc

static int gFailures = 0;
#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++gFailures;                                             \
    }                                                          \
  } while (0)

static bool patch(ConfigStore& store, AppConfig& cfg, const char* json, String& errors, String& warnings) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) {
    printf("  bad test JSON: %s\n", json);
    return false;
  }
  errors = warnings = "";
  return store.applyPatch(cfg, doc.as<JsonVariantConst>(), errors, warnings);
}

static void testDefaults() {
  printf("Factory defaults are valid\n");
  AppConfig cfg;
  makeDefaultConfig(cfg);
  String e, w;
  CHECK(ConfigStore::validate(cfg, e, w));
  if (e.length()) printf("  errors:\n%s\n", e.c_str());
  printf("  (expected warnings:)\n%s\n", w.c_str());
  CHECK(cfg.rf.rxPin == 2);
  CHECK(cfg.shutters[0].rf.remoteId == 0xA31000);
  CHECK(cfg.shutters[1].rf.up == 0x0B);  // remote 2: 0B is UP
  CHECK(strcmp(cfg.device.hostname, "shutters-123456") == 0);
}

static void testRoundTrip() {
  printf("toJson -> fromJson round trip\n");
  AppConfig a;
  makeDefaultConfig(a);
  a.shutters[0].travelUpMs = 23300;
  a.shutters[1].rf.downRelease = kNoCode;
  strcpy(a.wifi.password, "pw");
  JsonDocument doc;
  ConfigStore::toJson(a, doc.to<JsonObject>(), false);
  AppConfig b;
  makeDefaultConfig(b);
  b.shutters[0].travelUpMs = 1;
  String e;
  ConfigStore::fromJson(doc.as<JsonObjectConst>(), b, e);
  CHECK(e.length() == 0);
  CHECK(memcmp(&a, &b, sizeof(a)) == 0);

  String text;
  serializeJson(doc["shutters"][0]["travel_up_s"], text);
  CHECK(text == "23.3");
}

static void testPatchSeconds() {
  printf("Patch travel times in seconds, saved and loaded again\n");
  Preferences::store().clear();
  ConfigStore store;
  AppConfig cfg;
  store.load(cfg);
  String e, w;
  CHECK(patch(store, cfg, R"({"shutters":[{"travel_up_s":24.5},{"travel_down_s":"18.2"}]})", e, w));
  CHECK(cfg.shutters[0].travelUpMs == 24500);
  CHECK(cfg.shutters[0].travelDownMs == 25000);  // untouched
  CHECK(cfg.shutters[1].travelDownMs == 18200);

  AppConfig again;
  CHECK(store.load(again));
  CHECK(memcmp(&cfg, &again, sizeof(cfg)) == 0);
}

static void testSecrets() {
  printf("Secrets are masked and kept when the mask is sent back\n");
  Preferences::store().clear();
  ConfigStore store;
  AppConfig cfg;
  store.load(cfg);
  String e, w;
  CHECK(patch(store, cfg, R"({"wifi":{"ssid":"home","password":"secret123"}})", e, w));
  JsonDocument masked;
  ConfigStore::toJson(cfg, masked.to<JsonObject>(), true);
  CHECK(strcmp(masked["wifi"]["password"] | "", ConfigStore::kSecretMask) == 0);
  CHECK(strcmp(masked["mqtt"]["password"] | "", "") == 0);  // empty stays empty
  String text;
  serializeJson(masked, text);
  CHECK(patch(store, cfg, text.c_str(), e, w));
  CHECK(strcmp(cfg.wifi.password, "secret123") == 0);
}

static void testRejected() {
  printf("Invalid patches are rejected and change nothing\n");
  Preferences::store().clear();
  ConfigStore store;
  AppConfig cfg;
  store.load(cfg);
  AppConfig before = cfg;
  String e, w;
  CHECK(!patch(store, cfg, R"({"shutters":[{},{"relay":{"up_pin":18}}]})", e, w));  // button pin of shutter 1
  CHECK(strstr(e.c_str(), "already used by shutters[1].buttons.up") != nullptr);
  CHECK(!patch(store, cfg, R"({"shutters":[{"travel_up_s":0.5}]})", e, w));
  CHECK(strstr(e.c_str(), "travel_up_s must be between") != nullptr);
  CHECK(!patch(store, cfg, R"({"shutters":[{"relay":{"down_pin":-1}}]})", e, w));
  CHECK(strstr(e.c_str(), "up_pin and down_pin are required") != nullptr);
  CHECK(!patch(store, cfg, R"({"shutters":[{"relay":{"up_pin":12}}]})", e, w));
  CHECK(strstr(e.c_str(), "native USB") != nullptr);
  CHECK(!patch(store, cfg, R"({"device":{"hostname":"Bad Name"}})", e, w));
  CHECK(!patch(store, cfg, R"({"mqtt":{"port":70000}})", e, w));
  CHECK(!patch(store, cfg, R"({"shutters":[{"remote":{"up":"XYZ"}}]})", e, w));
  CHECK(memcmp(&before, &cfg, sizeof(cfg)) == 0);
}

static void testFixedShutters() {
  printf("Exactly two shutters; older stored formats are still read\n");
  Preferences::store().clear();
  ConfigStore store;
  AppConfig cfg;
  store.load(cfg);
  String e, w;
  CHECK(!patch(store, cfg, R"({"shutters":[{},{},{"name":"Garage"}]})", e, w));
  CHECK(strstr(e.c_str(), "exactly 2 shutters") != nullptr);
  // A shorter list changes only the shutters it names, the others stay.
  CHECK(patch(store, cfg, R"({"shutters":[{"name":"Kitchen"}]})", e, w));
  CHECK(strcmp(cfg.shutters[0].name, "Kitchen") == 0);
  CHECK(strcmp(cfg.shutters[1].name, "Shutter 2") == 0);
  // What Home Assistant sends for a shutter 2 switch.
  CHECK(patch(store, cfg, R"({"shutters":[{},{"relay":{"up_active_high":false}}]})", e, w));
  CHECK(!cfg.shutters[1].relay.upActiveHigh && cfg.shutters[1].relay.downActiveHigh);
  CHECK(cfg.shutters[0].relay.upActiveHigh && cfg.shutters[0].relay.downActiveHigh);
  CHECK(patch(store, cfg, R"({"rf":{"rx_pin":-1}})", e, w));
  CHECK(cfg.rf.rxPin == kNoPin);

  // Version 1 kept the receivers as a list and the OTA password as admin_password.
  AppConfig old;
  makeDefaultConfig(old);
  JsonDocument v1;
  deserializeJson(v1, R"({"device":{"admin_password":"otapass1"},"rf":{"rx_pins":[3,2],"tx_pin":4},"mqtt":{"enabled":true}})");
  ConfigStore::fromJson(v1.as<JsonObjectConst>(), old, e);
  CHECK(e.length() == 0);
  CHECK(strcmp(old.device.otaPassword, "otapass1") == 0);
  CHECK(old.rf.rxPin == 3);

  // Version 2 had two receivers, a transmitter and a motor driver per shutter: the
  // first receiver is kept, the rest is ignored.
  AppConfig v2cfg;
  makeDefaultConfig(v2cfg);
  JsonDocument v2;
  deserializeJson(v2, R"({"version":2,"rf":{"tx_pin":4,"rx_pin_1":7,"rx_pin_2":3,"tx_repeats":8,"tx_mute_ms":300},)"
                      R"("shutters":[{"driver":"relay","travel_up_s":30},{"driver":"rf"}]})");
  ConfigStore::fromJson(v2.as<JsonObjectConst>(), v2cfg, e);
  CHECK(e.length() == 0);
  CHECK(v2cfg.rf.rxPin == 7);
  CHECK(v2cfg.shutters[0].travelUpMs == 30000);

  // Version 3 had one active_high for both relays of a shutter.
  AppConfig v3cfg;
  makeDefaultConfig(v3cfg);
  JsonDocument v3;
  deserializeJson(v3, R"({"version":3,"shutters":[{"relay":{"active_high":false}},{"relay":{"active_high":true}}]})");
  ConfigStore::fromJson(v3.as<JsonObjectConst>(), v3cfg, e);
  CHECK(e.length() == 0);
  CHECK(!v3cfg.shutters[0].relay.upActiveHigh && !v3cfg.shutters[0].relay.downActiveHigh);
  CHECK(v3cfg.shutters[1].relay.upActiveHigh && v3cfg.shutters[1].relay.downActiveHigh);
}

static void testRestartNeeded() {
  printf("Which changes need a restart\n");
  AppConfig a;
  makeDefaultConfig(a);
  auto after = [&](void (*change)(AppConfig&)) {
    AppConfig b = a;
    change(b);
    return ConfigStore::restartNeeded(a, b);
  };
  CHECK(!after([](AppConfig& c) { c.shutters[1].travelUpMs = 12300; }));
  CHECK(!after([](AppConfig& c) { c.shutters[0].endOverrunMs = 0; }));
  CHECK(!after([](AppConfig& c) { c.shutters[0].relay.deadTimeMs = 900; }));
  CHECK(!after([](AppConfig& c) { c.shutters[0].rf.up = 0x11; }));
  CHECK(!after([](AppConfig& c) { c.buttons.longPressAll = true; }));
  CHECK(!after([](AppConfig& c) { c.led.brightness = 3; }));
  CHECK(!after([](AppConfig& c) { c.device.logLevel = 0; }));
  CHECK(after([](AppConfig& c) { c.shutters[0].relay.upPin = 5; }));
  CHECK(after([](AppConfig& c) { c.shutters[0].relay.upActiveHigh = false; }));
  CHECK(after([](AppConfig& c) { c.shutters[1].relay.downActiveHigh = false; }));
  CHECK(after([](AppConfig& c) { strcpy(c.mqtt.host, "10.0.0.2"); }));
  CHECK(after([](AppConfig& c) { c.rf.rxPin = kNoPin; }));
}

// Every Home Assistant setting must point at a field that fromJson reads: sending
// a value of the wrong type has to produce an error that names that field.
static void testHaEntities() {
  printf("Home Assistant entities match the settings\n");
  Preferences::store().clear();
  ConfigStore store;
  AppConfig cfg;
  store.load(cfg);
  JsonDocument current;
  ConfigStore::toJson(cfg, current.to<JsonObject>(), true);

  auto check = [&](const ha::Entity& e, int shutter) {
    if (e.kind == ha::Kind::Button) return;
    // Build {"shutters":[{},{"relay":{"up_pin":BAD}}]} like the command templates do.
    JsonDocument p;
    JsonVariant node = shutter < 0 ? p.as<JsonVariant>() : p["shutters"].to<JsonArray>().add<JsonVariant>();
    if (shutter == 1) node = p["shutters"].as<JsonArray>().add<JsonVariant>();
    JsonVariantConst value = current.as<JsonVariantConst>();
    if (shutter >= 0) value = value["shutters"][shutter];
    String path = e.path, full = shutter < 0 ? String() : String("shutters[") + (shutter + 1) + "].";
    full += path;
    int start = 0;
    while (true) {
      int dot = path.indexOf('.', start);
      String key = path.substring(start, dot < 0 ? path.length() : dot);
      value = value[key.c_str()];
      if (dot < 0) {
        if (e.kind == ha::Kind::Text) node[key.c_str()] = 5;
        else if (e.kind == ha::Kind::Switch) node[key.c_str()] = "maybe";
        else node[key.c_str()] = "x";
        break;
      }
      node = node[key.c_str()].to<JsonObject>();
      start = dot + 1;
    }
    if (value.isNull()) printf("  %s is not in the settings JSON\n", full.c_str());
    CHECK(!value.isNull());
    String errors, warnings;
    AppConfig copy = cfg;
    const bool ok = store.applyPatch(copy, p.as<JsonVariantConst>(), errors, warnings);
    const bool named = strstr(errors.c_str(), full.c_str()) != nullptr;
    if (ok || !named) printf("  %s is not read from the settings JSON\n", full.c_str());
    CHECK(!ok && named);
  };
  size_t n;
  const ha::Entity* se = ha::shutterEntities(n);
  for (size_t i = 0; i < n; ++i)
    for (int s = 0; s < kShutterCount; ++s) check(se[i], s);
  const ha::Entity* de = ha::deviceEntities(n);
  for (size_t i = 0; i < n; ++i) check(de[i], -1);

  // A retired entity id must never be one that is still published.
  size_t retired, shutterCount;
  const ha::Retired* re = ha::retiredEntities(retired);
  se = ha::shutterEntities(shutterCount);
  for (size_t r = 0; r < retired; ++r) {
    const ha::Entity* list = re[r].perShutter ? se : de;
    const size_t count = re[r].perShutter ? shutterCount : n;
    for (size_t i = 0; i < count; ++i) CHECK(strcmp(list[i].id, re[r].id) != 0);
  }
}

static void testCorruptStorage() {
  printf("Corrupt stored data falls back to the defaults\n");
  Preferences::store().clear();
  Preferences p;
  p.begin("sc_cfg");
  p.putBytes("json", "{not json", 9);
  ConfigStore store;
  AppConfig cfg;
  CHECK(!store.load(cfg));
  AppConfig def;
  makeDefaultConfig(def);
  CHECK(memcmp(&cfg, &def, sizeof(cfg)) == 0);
}

int main() {
  testDefaults();
  testRoundTrip();
  testPatchSeconds();
  testSecrets();
  testRejected();
  testFixedShutters();
  testRestartNeeded();
  testHaEntities();
  testCorruptStorage();
  if (gFailures) {
    printf("\n%d check(s) FAILED\n", gFailures);
    return 1;
  }
  printf("\nAll tests passed\n");
  return 0;
}
