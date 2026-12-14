#include "SerialConsole.h"

#include <ArduinoJson.h>
#include <strings.h>

#include "../config/ConfigStore.h"
#include "../core/Hex.h"
#include "../core/Log.h"
#include "../core/System.h"
#include "../core/Version.h"
#include "../identity/ClientRegistry.h"
#include "../identity/DeviceIdentity.h"
#include "../net/MqttService.h"
#include "../net/WifiService.h"
#include "../rf/RfReceiver.h"
#include "../shutter/ShutterController.h"

namespace sc {
void SerialConsole::begin(Stream& io, const Context& ctx) {
  io_ = &io;
  ctx_ = ctx;
}

void SerialConsole::loop() {
  while (io_->available()) {
    const int c = io_->read();
    if (c == '\r') continue;
    if (c == '\n') {
      line_[len_] = '\0';
      if (overflow_) io_->println("Line too long, ignored");
      else if (len_) execute(line_);
      len_ = 0;
      overflow_ = false;
    } else if (len_ < sizeof(line_) - 1) {
      line_[len_++] = static_cast<char>(c);
    } else {
      overflow_ = true;
    }
  }
}

void SerialConsole::help() {
  io_->print(
      "Commands (shutter n = 1.., or 'all'):\n"
      "  open <n> | close <n> | stop <n>   move a shutter\n"
      "  pos <n> <0-100>                   go to a position\n"
      "  calibrate <n> <0-100>             set the estimated position\n"
      "  learn <n> <up|stop|down>          learn a remote button; 'learn cancel'\n"
      "  status | rf | log                 show state, the receiver and its codes, recent log\n"
      "  pins                              relay / button / receiver pins: set level vs. real level\n"
      "  config                            print the configuration (JSON)\n"
      "  set <json>                        merge JSON into the configuration, then restart\n"
      "                                    e.g. set {\"shutters\":[{\"travel_up_s\":24.5}]}\n"
      "  wifi <ssid> [password]            set the Wi-Fi network, then restart\n"
      "  mqtt <host> [port] [user] [pass]  set the MQTT broker, then restart\n"
      "  loglevel <debug|info|warn|error>  change the log level now (not saved)\n"
      "  pairing                           device ID, setup code and AP password (keep private)\n"
      "  provision <ez|ap|stop>            start EZ mode / AP mode, or stop and restore the saved network\n"
      "  clients [forget]                  apps paired with this controller; 'forget' removes them all\n"
      "  restart | factory-reset\n");
}

bool SerialConsole::parseShutter(const char* arg, uint8_t& index) {
  if (!arg) return false;
  if (!strcasecmp(arg, "all")) {
    index = kAllShutters;
    return true;
  }
  const int n = atoi(arg);
  if (n < 1 || n > ctx_.shutters->count()) {
    io_->printf("No shutter %s (1..%u)\n", arg, ctx_.shutters->count());
    return false;
  }
  index = static_cast<uint8_t>(n - 1);
  return true;
}

void SerialConsole::status() {
  io_->printf("%s %s, uptime %lu s, free heap %lu\n", kFirmwareName, kFirmwareVersion,
              static_cast<unsigned long>(millis() / 1000), static_cast<unsigned long>(ESP.getFreeHeap()));
  io_->printf("Wi-Fi: %s, IP %s, AP %s, RSSI %d | MQTT: %s\n", ctx_.wifi->stateName(), ctx_.wifi->ip().toString().c_str(),
              ctx_.wifi->apActive() ? ctx_.wifi->apIp().toString().c_str() : "off", ctx_.wifi->rssi(),
              ctx_.mqtt->configured() ? ctx_.mqtt->stateName() : "not used");
  const ProvisioningFsm& fsm = ctx_.wifi->fsm();
  io_->printf("Device %s | paired apps %u | pairing %s", ctx_.identity->deviceId(), ctx_.clients->count(),
              fsm.pairingOpen() ? "open" : "closed");
  if (const uint32_t left = fsm.remainingS(millis())) io_->printf(" | %lu s left", static_cast<unsigned long>(left));
  if (fsm.lastError()[0]) io_->printf(" | last error: %s", fsm.lastError());
  io_->println();
  for (uint8_t i = 0; i < ctx_.shutters->count(); ++i) {
    const Shutter& s = ctx_.shutters->shutter(i);
    io_->printf("  %u %-20s %-8s %5.1f %%  (up %.1f s, down %.1f s)\n", i + 1, s.config().name, s.stateName(),
                s.position(), s.config().travelUpMs / 1000.0f, s.config().travelDownMs / 1000.0f);
  }
  const ShutterController::LearnStatus& l = ctx_.shutters->learnStatus();
  if (l.message[0]) io_->printf("Learn: %s\n", l.message);
}

// What the firmware sets on every pin next to what the pin really reads, to tell a
// wiring or relay-module fault from a firmware one. An output pin reads its own pad
// level (Arduino's OUTPUT mode keeps the input enabled).
void SerialConsole::pins() {
  auto level = [](int8_t pin) { return digitalRead(pin) == HIGH ? "HIGH" : "LOW "; };
  for (uint8_t i = 0; i < ctx_.shutters->count(); ++i) {
    const ShutterConfig& sc = ctx_.cfg->shutters[i];
    const Direction on = ctx_.shutters->relays(i).activeDirection();
    const struct {
      const char* name;
      int8_t pin;
      bool on;
      bool activeHigh;
    } relays[] = {{"up", sc.relay.upPin, on == Direction::Up, sc.relay.upActiveHigh},
                  {"down", sc.relay.downPin, on == Direction::Down, sc.relay.downActiveHigh}};
    for (const auto& r : relays) {
      if (r.pin == kNoPin) continue;
      const bool wantHigh = r.on == r.activeHigh;
      const bool isHigh = digitalRead(r.pin) == HIGH;
      io_->printf("  %s %-4s relay  GPIO %2d  set %-3s -> should be %s, reads %s%s\n", sc.name, r.name, r.pin,
                  r.on ? "ON" : "OFF", wantHigh ? "HIGH" : "LOW ", isHigh ? "HIGH" : "LOW ",
                  wantHigh == isHigh ? "" : "  <-- MISMATCH: pin held from outside (wiring / short)");
    }
    const struct {
      const char* name;
      int8_t pin;
    } buttons[] = {{"up", sc.buttons.up}, {"stop", sc.buttons.stop}, {"down", sc.buttons.down}};
    for (const auto& b : buttons) {
      if (b.pin == kNoPin) continue;
      io_->printf("  %s %-4s button GPIO %2d  reads %s (%s)\n", sc.name, b.name, b.pin, level(b.pin),
                  digitalRead(b.pin) == LOW ? "pressed" : "released");
    }
  }
  if (ctx_.cfg->rf.rxPin != kNoPin)
    io_->printf("  RF receiver DATA      GPIO %2d  reads %s\n", ctx_.cfg->rf.rxPin, level(ctx_.cfg->rf.rxPin));
}

void SerialConsole::rf() {
  if (!ctx_.rx->enabled()) {
    io_->println("Receiver: not configured (rf.rx_pin)");
  } else {
    const RfReceiver::Stats st = ctx_.rx->stats();
    io_->printf("Receiver GPIO %d: %lu edges/s, %lu frames, %lu valid, %lu codes, %lu overflows\n", st.pin,
                static_cast<unsigned long>(st.edgesPerSec), static_cast<unsigned long>(st.decoder.frames),
                static_cast<unsigned long>(st.decoder.verified), static_cast<unsigned long>(st.decoder.codes),
                static_cast<unsigned long>(st.overflows));
  }
  const uint32_t now = millis();
  for (uint8_t i = 0; i < ctx_.rx->recentCount(); ++i) {
    const RfEvent& e = ctx_.rx->recent(i);
    char hex[17];
    toHex(e.code, 16, hex);
    uint8_t shutter;
    MotorCommand button;
    bool release;
    io_->printf("  %5lus ago  %s", static_cast<unsigned long>((now - e.atMs) / 1000), hex);
    if (ctx_.shutters->identify(e.code, shutter, button, release))
      io_->printf("  %s %s%s", ctx_.cfg->shutters[shutter].name, toString(button), release ? " (release)" : "");
    io_->println();
  }
}

// The setup code is printed only on request, straight to the console and never
// to the log buffer.
void SerialConsole::pairing() {
  const DeviceIdentity& id = *ctx_.identity;
  char code[kSetupCodeLen + 4];
  formatSetupCode(id.setupCode(), code);
  // Same rule as WifiService::startSoftAp: an override of 8+ characters wins.
  const char* apPass = strlen(ctx_.cfg->wifi.apPassword) >= 8 ? ctx_.cfg->wifi.apPassword : id.secrets().apPassword;
  io_->printf("Device ID:   %s\nType:        %s\nSetup code:  %s\nAP network:  %s\nAP password: %s\n",
              id.deviceId(), kDeviceType, code, id.apSsid(), apPass);
  io_->println("Keep the setup code and AP password private: they prove ownership. Type the device ID and setup code in the app.");
  memset(code, 0, sizeof(code));
}

void SerialConsole::provision(const char* arg) {
  if (arg && !strcasecmp(arg, "ez")) ctx_.wifi->requestProvisioning(ProvMode::SmartConfig);
  else if (arg && !strcasecmp(arg, "ap")) ctx_.wifi->requestProvisioning(ProvMode::SoftAp);
  else if (arg && !strcasecmp(arg, "stop")) ctx_.wifi->cancelProvisioning();
  else io_->println("Usage: provision <ez|ap|stop>");
}

void SerialConsole::clients(const char* arg) {
  if (arg && !strcasecmp(arg, "forget")) {
    ctx_.clients->clear();
    io_->println("All paired apps removed. Pair again with the setup code.");
    return;
  }
  io_->printf("%u paired app(s):\n", ctx_.clients->count());
  for (uint8_t i = 0; i < ctx_.clients->count(); ++i) {
    const ClientRegistry::Client& c = ctx_.clients->at(i);
    io_->printf("  %s  %s\n", c.id, c.name);
  }
}

void SerialConsole::printConfig() {
  JsonDocument doc;
  ConfigStore::toJson(*ctx_.cfg, doc.to<JsonObject>(), true);
  serializeJsonPretty(doc, *io_);
  io_->println();
}

void SerialConsole::applyPatch(const char* json) {
  JsonDocument patch;
  const DeserializationError err = deserializeJson(patch, json);
  if (err) {
    io_->printf("Invalid JSON: %s\n", err.c_str());
    return;
  }
  String errors, warnings;
  const bool ok = ctx_.store->applyPatch(*ctx_.cfg, patch.as<JsonVariantConst>(), errors, warnings);
  if (warnings.length()) io_->printf("Warnings:\n%s\n", warnings.c_str());
  if (!ok) {
    io_->printf("Not saved:\n%s\n", errors.c_str());
    return;
  }
  io_->println("Saved.");
  System::scheduleRestart(500, "configuration changed (serial)");
}

void SerialConsole::execute(char* line) {
  char* rest = nullptr;
  char* cmd = strtok_r(line, " ", &rest);
  if (!cmd) return;
  auto next = [&rest]() { return strtok_r(nullptr, " ", &rest); };

  ShutterAction action;
  uint8_t index;
  if (!strcasecmp(cmd, "help") || !strcmp(cmd, "?")) {
    help();
  } else if ((!strcasecmp(cmd, "open") || !strcasecmp(cmd, "close") || !strcasecmp(cmd, "stop")) &&
             parseAction(cmd, action)) {
    if (parseShutter(next(), index)) ctx_.shutters->command(index, action, 0, CommandSource::Serial);
  } else if (!strcasecmp(cmd, "pos") || !strcasecmp(cmd, "calibrate")) {
    const bool calibrate = !strcasecmp(cmd, "calibrate");
    if (!parseShutter(next(), index)) return;
    const char* p = next();
    const float pos = p ? atof(p) : -1.0f;
    if (!p || pos < 0.0f || pos > 100.0f) {
      io_->println("Position must be 0..100");
    } else if (calibrate) {
      if (index == kAllShutters) {
        for (uint8_t i = 0; i < ctx_.shutters->count(); ++i) ctx_.shutters->calibrate(i, pos);
      } else {
        ctx_.shutters->calibrate(index, pos);
      }
    } else {
      ctx_.shutters->command(index, ShutterAction::SetPosition, pos, CommandSource::Serial);
    }
  } else if (!strcasecmp(cmd, "learn")) {
    const char* a = next();
    if (a && !strcasecmp(a, "cancel")) {
      ctx_.shutters->cancelLearn();
      return;
    }
    MotorCommand button;
    if (!parseShutter(a, index) || index == kAllShutters || !parseMotorCommand(next(), button)) {
      io_->println("Usage: learn <n> <up|stop|down>");
      return;
    }
    ctx_.shutters->startLearn(index, button, millis());
  } else if (!strcasecmp(cmd, "pairing")) {
    pairing();
  } else if (!strcasecmp(cmd, "provision")) {
    provision(next());
  } else if (!strcasecmp(cmd, "clients")) {
    clients(next());
  } else if (!strcasecmp(cmd, "pins")) {
    pins();
  } else if (!strcasecmp(cmd, "status")) {
    status();
  } else if (!strcasecmp(cmd, "rf")) {
    rf();
  } else if (!strcasecmp(cmd, "log")) {
    String text;
    Log::history(text);
    io_->print(text);
  } else if (!strcasecmp(cmd, "config")) {
    printConfig();
  } else if (!strcasecmp(cmd, "set")) {
    applyPatch(rest ? rest : "");
  } else if (!strcasecmp(cmd, "wifi")) {
    const char* ssid = next();
    const char* pass = next();
    if (!ssid) {
      io_->println("Usage: wifi <ssid> [password]   (SSIDs with spaces: use set {\"wifi\":{...}})");
      return;
    }
    JsonDocument p;
    p["wifi"]["ssid"] = ssid;
    p["wifi"]["password"] = pass ? pass : "";
    String json;
    serializeJson(p, json);
    applyPatch(json.c_str());
  } else if (!strcasecmp(cmd, "mqtt")) {
    const char* host = next();
    if (!host) {
      io_->println("Usage: mqtt <host> [port] [user] [password]");
      return;
    }
    const char* port = next();
    const char* user = next();
    const char* pass = next();
    JsonDocument p;
    p["mqtt"]["host"] = host;
    if (port) p["mqtt"]["port"] = atoi(port);
    if (user) p["mqtt"]["user"] = user;
    if (pass) p["mqtt"]["password"] = pass;
    String json;
    serializeJson(p, json);
    applyPatch(json.c_str());
  } else if (!strcasecmp(cmd, "loglevel")) {
    LogLevel l;
    if (parseLogLevel(next(), l)) Log::setLevel(l);
    else io_->println("Usage: loglevel <debug|info|warn|error>");
  } else if (!strcasecmp(cmd, "restart")) {
    System::scheduleRestart(200, "serial command");
  } else if (!strcasecmp(cmd, "factory-reset")) {
    System::scheduleFactoryReset("serial command");
  } else {
    io_->printf("Unknown command \"%s\", type help\n", cmd);
  }
}

}  // namespace sc
