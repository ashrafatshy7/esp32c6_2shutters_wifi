#include "LocalApi.h"

#include <esp_random.h>
#include <string.h>

#include "../config/ConfigStore.h"
#include "../core/Log.h"
#include "../core/Sha256.h"
#include "../core/System.h"
#include "../core/Version.h"
#include "../identity/ClientRegistry.h"
#include "../identity/DeviceIdentity.h"
#include "../shutter/ShutterController.h"
#include "../ui/StatusLed.h"
#include "LocalProtocol.h"
#include "LocalServer.h"
#include "MqttService.h"
#include "WifiService.h"

namespace sc {
namespace {
constexpr const char* kTag = "api";
constexpr uint32_t kClaimNonceTtlMs = 60000;
constexpr uint32_t kHandshakeTimeoutMs = 10000;
// A signed-in app that sends nothing for this long is gone (phone asleep, out of
// Wi-Fi, app killed) without having closed its socket. The app pings every 15 s.
constexpr uint32_t kIdleTimeoutMs = 45000;
constexpr uint8_t kMaxAuthFailures = 5;
constexpr uint32_t kAuthWindowMs = 60000;
constexpr uint32_t kLockMs = 120000;
constexpr uint32_t kMinEventGapMs = 250;
constexpr uint32_t kIdentifyMs = 5000;

String toJson(JsonDocument& doc) {
  String s;
  serializeJson(doc, s);
  return s;
}

String error(const char* code) { return String("{\"error\":\"") + code + "\"}"; }

const char* motionName(Shutter::Motion m) {
  return m == Shutter::Motion::Opening ? "opening" : m == Shutter::Motion::Closing ? "closing" : "idle";
}

// The settings the app may read and change (everything else stays with Home
// Assistant / the serial console). Mirrors app/src/lib/protocol/settings.ts.
struct Allowed {
  const char* section;
  const char* keys[6];
};
constexpr Allowed kAllowed[] = {
    {"device", {"name", nullptr}},
    {"buttons", {"long_press_all", nullptr}},
    {"led", {"brightness", nullptr}},
    {"mqtt", {"host", "port", "user", "password", "base_topic", nullptr}},
    {"provisioning", {"smartconfig_timeout_s", "softap_timeout_s", "smartconfig_fallback_softap", "pairing_window_s", nullptr}},
};
constexpr const char* kShutterKeys[] = {"name", "travel_up_s", "travel_down_s", "end_overrun_s"};

bool keyIn(const char* key, const char* const* list, size_t n) {
  for (size_t i = 0; i < n && list[i]; ++i)
    if (!strcmp(key, list[i])) return true;
  return false;
}

// Copies the allowed part of `in` to `out`. strict: anything else is an error.
bool filterSettings(JsonObjectConst in, JsonObject out, bool strict, String& err) {
  for (JsonPairConst kv : in) {
    const char* section = kv.key().c_str();
    if (!strcmp(section, "shutters")) {
      JsonArrayConst arr = kv.value().as<JsonArrayConst>();
      if (arr.isNull() || arr.size() > kShutterCount) {
        if (strict) return err = "shutters", false;
        continue;
      }
      JsonArray o = out["shutters"].to<JsonArray>();
      for (JsonVariantConst v : arr) {
        JsonObject so = o.add<JsonObject>();
        for (JsonPairConst s : v.as<JsonObjectConst>()) {
          if (keyIn(s.key().c_str(), kShutterKeys, 4)) so[s.key()] = s.value();
          else if (strict) return err = String("shutters.") + s.key().c_str(), false;
        }
      }
      continue;
    }
    const Allowed* a = nullptr;
    for (const Allowed& x : kAllowed)
      if (!strcmp(section, x.section)) a = &x;
    if (!a || !kv.value().is<JsonObjectConst>()) {
      if (strict) return err = section, false;
      continue;
    }
    JsonObject so = out[section].to<JsonObject>();
    for (JsonPairConst s : kv.value().as<JsonObjectConst>()) {
      if (keyIn(s.key().c_str(), a->keys, 6)) so[s.key()] = s.value();
      else if (strict) return err = String(section) + "." + s.key().c_str(), false;
    }
  }
  return true;
}

}  // namespace

void LocalApi::begin(const Context& ctx, LocalServer& server) {
  ctx_ = ctx;
  server_ = &server;
}

void LocalApi::randomHex(char* out, size_t bytes) {
  uint8_t buf[32];
  esp_fill_random(buf, bytes);
  bytesToHex(buf, bytes, out);
}

bool LocalApi::claimAllowed() const {
  // A device nobody owns yet can be claimed at any time (the setup code is still
  // required); an owned one only while its pairing window is open.
  return ctx_.clients->count() == 0 || ctx_.wifi->pairingOpen();
}

bool LocalApi::authLocked(uint32_t nowMs) const { return lockedUntilMs_ && !timeReached(nowMs, lockedUntilMs_); }

void LocalApi::noteAuthFailure(uint32_t nowMs) {
  if (elapsedMs(nowMs, authWindowMs_) > kAuthWindowMs) {
    authWindowMs_ = nowMs;
    authFailures_ = 0;
  }
  if (++authFailures_ >= kMaxAuthFailures) {
    lockedUntilMs_ = (nowMs + kLockMs) | 1u;
    authFailures_ = 0;
    SC_LOGW(kTag, "Too many failed authentications: refusing new ones for %lu s",
            static_cast<unsigned long>(kLockMs / 1000));
  }
}

uint8_t LocalApi::sessionCount() const {
  uint8_t n = 0;
  for (const Session& s : sessions_) n += s.phase == Phase::Authed;
  return n;
}

// ------------------------------------------------------------ public info

void LocalApi::info(BridgeJob& j) {
  JsonDocument doc;
  doc["protocol"] = proto::kVersion;
  doc["deviceId"] = ctx_.identity->deviceId();
  doc["deviceType"] = kDeviceType;
  doc["name"] = ctx_.cfg->device.name;
  doc["model"] = "ESP32-C6 dual roller shutter controller";
  doc["firmwareVersion"] = kFirmwareVersion;
  doc["channels"] = kShutterCount;
  JsonArray caps = doc["capabilities"].to<JsonArray>();
  for (const char* c : {"open", "close", "stop", "position", "calibrate"}) caps.add(c);
  doc["positionEstimated"] = true;  // computed from the travel times, no sensor
  doc["claimed"] = ctx_.clients->count() > 0;
  doc["pairing"] = claimAllowed();
  const char* ps = ctx_.wifi->provisioningSession();
  if (ps[0]) doc["provSession"] = ps;
  j.out = toJson(doc);
  j.status = 200;
}

// ------------------------------------------------------------ claim

void LocalApi::claimChallenge(BridgeJob& j) {
  const uint32_t now = millis();
  if (authLocked(now)) {
    j.status = 429;
    j.out = error("too_many_attempts");
    return;
  }
  if (!claimAllowed()) {
    j.status = 403;
    j.out = error("pairing_closed");
    return;
  }
  randomHex(claimNonce_, 16);
  claimNonceUntilMs_ = now + kClaimNonceTtlMs;
  JsonDocument doc;
  doc["nonce"] = claimNonce_;
  doc["deviceId"] = ctx_.identity->deviceId();
  doc["ttlS"] = kClaimNonceTtlMs / 1000;
  j.out = toJson(doc);
  j.status = 200;
}

void LocalApi::claim(BridgeJob& j) {
  const uint32_t now = millis();
  if (authLocked(now)) {
    j.status = 429;
    j.out = error("too_many_attempts");
    return;
  }
  if (!claimAllowed()) {
    j.status = 403;
    j.out = error("pairing_closed");
    return;
  }
  JsonDocument req;
  if (deserializeJson(req, j.in) || !req.is<JsonObject>()) {
    j.status = 400;
    j.out = error("bad_request");
    return;
  }
  const char* clientId = req["clientId"] | "";
  const char* clientName = req["clientName"] | "";
  const char* nonce = req["nonce"] | "";
  const char* cnonce = req["clientNonce"] | "";
  const char* proof = req["proof"] | "";
  if (!proto::isHexToken(clientId, 16, ClientRegistry::kIdLen) || !proto::isHexToken(cnonce, 32, 32) ||
      !proto::isHexToken(proof, 64, 64) || (clientName[0] && !proto::isCleanText(clientName, ClientRegistry::kNameLen))) {
    j.status = 400;
    j.out = error("bad_request");
    return;
  }
  // One use per challenge, whatever the result.
  const bool nonceOk = claimNonce_[0] && !strcmp(nonce, claimNonce_) && !timeReached(now, claimNonceUntilMs_);
  memset(claimNonce_, 0, sizeof(claimNonce_));
  if (!nonceOk) {
    j.status = 409;
    j.out = error("nonce_expired");
    return;
  }
  const char* deviceId = ctx_.identity->deviceId();
  const uint8_t* claimKey = ctx_.identity->secrets().claimKey;
  char expected[proto::kMacHex + 1];
  proto::claimProof(claimKey, deviceId, clientId, nonce, cnonce, expected);
  if (!proto::macEquals(expected, proof)) {
    noteAuthFailure(now);
    SC_LOGW(kTag, "Claim refused: wrong setup code");
    j.status = 401;
    j.out = error("bad_proof");
    return;
  }
  uint8_t key[32];
  proto::clientKeyFor(claimKey, deviceId, clientId, nonce, cnonce, key);
  const bool saved = ctx_.clients->put(clientId, clientName, key);
  char reply[proto::kMacHex + 1];
  proto::claimedProof(key, deviceId, cnonce, reply);
  memset(key, 0, sizeof(key));
  if (!saved) {
    j.status = 500;
    j.out = error("storage");
    return;
  }
  ctx_.wifi->onClaimed();
  SC_LOGI(kTag, "Paired with app \"%s\"", clientName);
  JsonDocument doc;
  doc["ok"] = true;
  doc["deviceId"] = deviceId;
  doc["name"] = ctx_.cfg->device.name;
  doc["proof"] = reply;
  j.out = toJson(doc);
  j.status = 200;
}

// ------------------------------------------------------------ WebSocket sessions

LocalApi::Session* LocalApi::sessionFor(int fd, bool create) {
  for (Session& s : sessions_)
    if (s.phase != Phase::Free && s.fd == fd) return &s;
  if (!create) return nullptr;
  for (Session& s : sessions_) {
    if (s.phase == Phase::Free) {
      memset(&s, 0, sizeof(s));
      s.phase = Phase::New;
      s.fd = fd;
      s.openedMs = millis();
      s.lastRxMs = s.openedMs;
      return &s;
    }
  }
  return nullptr;
}

void LocalApi::freeSession(Session& s) {
  memset(&s, 0, sizeof(s));
  s.phase = Phase::Free;
  s.fd = -1;
}

void LocalApi::closeSession(Session& s) {
  server_->closeSession(s.fd);
  freeSession(s);
}

void LocalApi::wsClosed(int fd) {
  if (Session* s = sessionFor(fd, false)) freeSession(*s);
}

void LocalApi::dropClient(const char* clientId) {
  for (Session& s : sessions_) {
    if (s.phase != Phase::Free && !strcasecmp(s.clientId, clientId)) closeSession(s);
  }
}

void LocalApi::wsMessage(BridgeJob& j) {
  j.status = 200;
  Session* s = sessionFor(j.fd, true);
  if (!s) {
    j.out = "{\"t\":\"error\",\"error\":\"too_many_clients\"}";
    j.status = 0;
    return;
  }
  s->lastRxMs = millis();
  if (s->phase == Phase::Authed) return command(*s, j.in.c_str(), j);

  JsonDocument msg;
  if (deserializeJson(msg, j.in) || !msg.is<JsonObject>()) {
    j.out = "{\"t\":\"error\",\"error\":\"bad_request\"}";
    j.status = 0;
    freeSession(*s);
    return;
  }
  handshake(*s, msg.as<JsonObjectConst>(), j);
}

void LocalApi::handshake(Session& s, JsonObjectConst msg, BridgeJob& j) {
  const uint32_t now = millis();
  const char* t = msg["t"] | "";
  auto refuse = [&](const char* code) {
    j.out = String("{\"t\":\"error\",\"error\":\"") + code + "\"}";
    j.status = 0;
    freeSession(s);
  };

  if (s.phase == Phase::New && !strcmp(t, "hello")) {
    const char* clientId = msg["clientId"] | "";
    const char* cnonce = msg["cnonce"] | "";
    if ((msg["v"] | 0) != proto::kVersion) return refuse("unsupported_version");
    if (!proto::isHexToken(clientId, 16, ClientRegistry::kIdLen) || !proto::isHexToken(cnonce, 32, 32))
      return refuse("bad_request");
    if (authLocked(now)) return refuse("too_many_attempts");
    if (!ctx_.clients->find(clientId)) {
      noteAuthFailure(now);
      return refuse("unknown_client");
    }
    strlcpy(s.clientId, clientId, sizeof(s.clientId));
    strlcpy(s.cnonce, cnonce, sizeof(s.cnonce));
    randomHex(s.nonce, 16);
    s.phase = Phase::Challenged;
    JsonDocument r;
    r["t"] = "challenge";
    r["nonce"] = s.nonce;
    r["deviceId"] = ctx_.identity->deviceId();
    j.out = toJson(r);
    return;
  }

  if (s.phase == Phase::Challenged && !strcmp(t, "auth")) {
    const ClientRegistry::Client* c = ctx_.clients->find(s.clientId);
    const char* mac = msg["mac"] | "";
    if (!c) return refuse("unknown_client");
    const char* deviceId = ctx_.identity->deviceId();
    char expected[proto::kMacHex + 1];
    proto::authMac(c->key, deviceId, s.clientId, s.nonce, s.cnonce, expected);
    if (!proto::macEquals(expected, mac)) {
      noteAuthFailure(now);
      SC_LOGW(kTag, "App authentication failed");
      return refuse("bad_auth");
    }
    char proof[proto::kMacHex + 1];
    proto::deviceProof(c->key, deviceId, s.clientId, s.cnonce, s.nonce, proof);
    // The same app signing in again: its older sessions are dead connections
    // (the phone lost Wi-Fi or slept before closing them). Replace them.
    uint8_t others = 0;
    for (Session& o : sessions_) {
      if (&o == &s || o.phase != Phase::Authed) continue;
      if (!strcasecmp(o.clientId, s.clientId)) closeSession(o);
      else ++others;
    }
    if (others >= kMaxSessions) return refuse("too_many_clients");
    proto::sessionKey(c->key, s.nonce, s.cnonce, s.key);
    s.phase = Phase::Authed;
    s.rxSeq = 0;
    s.txSeq = 0;
    s.needState = true;
    JsonDocument r;
    r["t"] = "welcome";
    r["proof"] = proof;
    j.out = toJson(r);
    SC_LOGI(kTag, "App \"%s\" connected", c->name);
    return;
  }
  refuse("bad_request");
}

String LocalApi::signedFrame(Session& s, JsonDocument& doc) {
  doc["seq"] = ++s.txSeq;
  const String json = toJson(doc);
  String out;
  char* buf = static_cast<char*>(malloc(json.length() + proto::kMacHex + 2));
  if (!buf) return out;
  if (proto::signFrame(s.key, 's', json.c_str(), buf, json.length() + proto::kMacHex + 2)) out = buf;
  free(buf);
  return out;
}

void LocalApi::command(Session& s, const char* frame, BridgeJob& j) {
  const char* json = proto::verifyFrame(s.key, 'c', frame, strlen(frame));
  if (!json) {
    SC_LOGW(kTag, "Dropped a client: frame signature not valid");
    j.status = 0;
    freeSession(s);
    return;
  }
  JsonDocument req;
  if (deserializeJson(req, json) || !req.is<JsonObject>() || !req["seq"].is<uint32_t>()) {
    j.status = 0;
    freeSession(s);
    return;
  }
  const uint32_t seq = req["seq"].as<uint32_t>();
  JsonDocument reply;
  reply["re"] = seq;
  if (seq <= s.rxSeq) {  // replayed or duplicated: never executed twice
    reply["ok"] = false;
    reply["error"] = "replay";
    j.out = signedFrame(s, reply);
    return;
  }
  s.rxSeq = seq;
  execute(s, req.as<JsonObjectConst>(), reply.to<JsonObject>());
  reply["re"] = seq;
  j.out = signedFrame(s, reply);
}

bool LocalApi::shutterCommand(JsonObjectConst req, JsonObject reply) {
  uint8_t index;
  JsonVariantConst ch = req["ch"];
  if (ch.is<const char*>() && !strcmp(ch.as<const char*>(), "all")) index = kAllShutters;
  else if (ch.is<int>() && ch.as<int>() >= 1 && ch.as<int>() <= kShutterCount) index = static_cast<uint8_t>(ch.as<int>() - 1);
  else return reply["error"] = "bad_channel", false;

  const char* a = req["action"] | "";
  float position = 0;
  ShutterAction action;
  if (!strcmp(a, "position")) {
    if (!req["position"].is<float>()) return reply["error"] = "bad_position", false;
    position = req["position"].as<float>();
    if (!(position >= 0.0f && position <= 100.0f)) return reply["error"] = "bad_position", false;
    action = ShutterAction::SetPosition;
  } else if (!parseAction(a, action)) {
    return reply["error"] = "bad_action", false;
  }
  if (!ctx_.shutters->command(index, action, position, CommandSource::App))
    return reply["error"] = "not_ready", false;
  return true;
}

void LocalApi::execute(Session& s, JsonObjectConst req, JsonObject reply) {
  const char* op = req["op"] | "";
  bool ok = true;
  if (!strcmp(op, "ping")) {
  } else if (!strcmp(op, "state")) {
    buildState(reply["state"].to<JsonObject>());
  } else if (!strcmp(op, "shutter")) {
    ok = shutterCommand(req, reply);
  } else if (!strcmp(op, "calibrate")) {
    const int ch = req["ch"] | 0;
    const float p = req["position"] | -1.0f;
    if (ch < 1 || ch > kShutterCount || !(p >= 0.0f && p <= 100.0f)) {
      ok = false;
      reply["error"] = "bad_request";
    } else {
      ctx_.shutters->calibrate(static_cast<uint8_t>(ch - 1), p);
    }
  } else if (!strcmp(op, "rename")) {
    JsonDocument patch;
    const char* name = req["name"] | "";
    if (name[0]) patch["device"]["name"] = name;
    JsonArrayConst chans = req["channels"].as<JsonArrayConst>();
    for (JsonVariantConst c : chans) {
      const int ch = c["ch"] | 0;
      const char* n = c["name"] | "";
      if (ch < 1 || ch > kShutterCount || !proto::isCleanText(n, sizeof(ShutterConfig::name) - 1)) {
        ok = false;
        break;
      }
      for (int k = patch["shutters"].size(); k < ch; ++k) patch["shutters"].add<JsonObject>();
      patch["shutters"][ch - 1]["name"] = n;
    }
    if (name[0] && !proto::isCleanText(name, sizeof(DeviceConfig::name) - 1)) ok = false;
    String errors;
    bool restarting = false;
    if (!ok || patch.isNull()) {
      ok = false;
      reply["error"] = "bad_name";
    } else if (!ctx_.applyPatch(patch.as<JsonVariantConst>(), errors, restarting)) {
      ok = false;
      reply["error"] = "rejected";
      reply["detail"] = errors;
    }
  } else if (!strcmp(op, "get_settings")) {
    buildSettings(reply["settings"].to<JsonObject>());
  } else if (!strcmp(op, "set_settings")) {
    JsonDocument filtered;
    String err;
    if (!req["patch"].is<JsonObjectConst>() ||
        !filterSettings(req["patch"].as<JsonObjectConst>(), filtered.to<JsonObject>(), true, err)) {
      ok = false;
      reply["error"] = "not_allowed";
      reply["detail"] = err;
    } else {
      String errors;
      bool restarting = false;
      if (!ctx_.applyPatch(filtered.as<JsonVariantConst>(), errors, restarting)) {
        ok = false;
        reply["error"] = "rejected";
        reply["detail"] = errors;
      } else {
        reply["restarting"] = restarting;
        buildSettings(reply["settings"].to<JsonObject>());
      }
    }
  } else if (!strcmp(op, "identify")) {
    ctx_.led->identify(millis(), kIdentifyMs);
  } else if (!strcmp(op, "pairing_open")) {
    ctx_.wifi->openPairingWindow();
    reply["pairingWindowS"] = ctx_.cfg->prov.pairingWindowS;
  } else if (!strcmp(op, "clients")) {
    JsonArray list = reply["clients"].to<JsonArray>();
    for (uint8_t i = 0; i < ctx_.clients->count(); ++i) {
      const ClientRegistry::Client& c = ctx_.clients->at(i);
      JsonObject o = list.add<JsonObject>();
      o["clientId"] = c.id;
      o["name"] = c.name;
      o["self"] = !strcasecmp(c.id, s.clientId);
    }
  } else if (!strcmp(op, "client_remove")) {
    char id[ClientRegistry::kIdLen + 1];
    strlcpy(id, req["clientId"] | "", sizeof(id));
    if (!ctx_.clients->remove(id)) {
      ok = false;
      reply["error"] = "unknown_client";
    } else if (strcasecmp(id, s.clientId) != 0) {
      dropClient(id);
    }
  } else if (!strcmp(op, "provision")) {
    const char* mode = req["mode"] | "";
    if (strcmp(mode, "softap") && strcmp(mode, "smartconfig")) {
      ok = false;
      reply["error"] = "bad_mode";
    } else {
      // Answer first: the Wi-Fi connection goes away when the mode starts.
      provisionPending_ = true;
      provisionSoftAp_ = !strcmp(mode, "softap");
      provisionAtMs_ = millis() + 1000;
    }
  } else if (!strcmp(op, "restart")) {
    System::scheduleRestart(1000, "app");
  } else {
    ok = false;
    reply["error"] = "unknown_op";
  }
  reply["ok"] = ok;
}

// ------------------------------------------------------------ state

void LocalApi::buildState(JsonObject out) {
  const uint32_t now = millis();
  out["deviceId"] = ctx_.identity->deviceId();
  out["name"] = ctx_.cfg->device.name;
  out["type"] = kDeviceType;
  out["fw"] = kFirmwareVersion;
  out["uptimeS"] = now / 1000;
  JsonObject net = out["net"].to<JsonObject>();
  net["state"] = toString(ctx_.wifi->fsm().state());
  net["ssid"] = ctx_.cfg->wifi.ssid;
  net["rssi"] = ctx_.wifi->rssi();
  net["ip"] = ctx_.wifi->ip().toString();
  net["mqtt"] = !ctx_.mqtt->configured() ? "off" : ctx_.mqtt->connected() ? "connected" : "disconnected";
  net["pairing"] = claimAllowed();
  JsonArray chans = out["channels"].to<JsonArray>();
  for (uint8_t i = 0; i < kShutterCount; ++i) {
    const Shutter& sh = ctx_.shutters->shutter(i);
    JsonObject c = chans.add<JsonObject>();
    c["ch"] = i + 1;
    c["name"] = sh.config().name;
    c["state"] = sh.stateName();
    c["motion"] = motionName(sh.motion());
    c["position"] = sh.positionPercent();
    c["estimated"] = true;
    if (sh.hasTarget()) c["target"] = static_cast<int>(sh.target() + 0.5f);
  }
}

void LocalApi::buildSettings(JsonObject out) {
  JsonDocument all;
  ConfigStore::toJson(*ctx_.cfg, all.to<JsonObject>(), true);
  String unused;
  filterSettings(all.as<JsonObjectConst>(), out, false, unused);
}

uint32_t LocalApi::stateSignature() const {
  uint32_t sig = ctx_.wifi->fsm().revision() * 2654435761u;
  for (uint8_t i = 0; i < kShutterCount; ++i) sig = sig * 31 + ctx_.shutters->shutter(i).revision();
  sig = sig * 31 + ctx_.store->revision();
  sig = sig * 31 + (ctx_.mqtt->connected() ? 1 : 0);
  return sig;
}

void LocalApi::loop(uint32_t nowMs) {
  for (Session& s : sessions_) {
    // Unauthenticated connections get a short time to finish the handshake.
    const bool stale = (s.phase == Phase::New || s.phase == Phase::Challenged) &&
                       elapsedMs(nowMs, s.openedMs) > kHandshakeTimeoutMs;
    // An app that was removed (app, serial console, factory reset) loses its session.
    const bool revoked = s.phase == Phase::Authed && !ctx_.clients->find(s.clientId);
    const bool idle = s.phase == Phase::Authed && elapsedMs(nowMs, s.lastRxMs) > kIdleTimeoutMs;
    if (idle) SC_LOGI(kTag, "Closed an app session: nothing received for %lu s",
                      static_cast<unsigned long>(kIdleTimeoutMs / 1000));
    if (stale || revoked || idle) closeSession(s);
  }

  if (provisionPending_ && timeReached(nowMs, provisionAtMs_)) {
    provisionPending_ = false;
    ctx_.wifi->requestProvisioning(provisionSoftAp_ ? ProvMode::SoftAp : ProvMode::SmartConfig);
  }

  // Live state: physical buttons, the remote, Home Assistant and the app all
  // move the same shutters, so every change goes to every connected app.
  const uint32_t sig = stateSignature();
  bool anyNeeds = false;
  for (Session& s : sessions_) anyNeeds |= s.phase == Phase::Authed && s.needState;
  if ((sig == lastSignature_ && !anyNeeds) || elapsedMs(nowMs, lastEventMs_) < kMinEventGapMs) return;
  const bool changed = sig != lastSignature_;
  lastSignature_ = sig;
  lastEventMs_ = nowMs;
  for (Session& s : sessions_) {
    if (s.phase != Phase::Authed || (!changed && !s.needState)) continue;
    s.needState = false;
    JsonDocument ev;
    ev["ev"] = "state";
    buildState(ev["state"].to<JsonObject>());
    const String frame = signedFrame(s, ev);
    if (frame.length()) server_->sendWs(s.fd, frame);
  }
}

}  // namespace sc
