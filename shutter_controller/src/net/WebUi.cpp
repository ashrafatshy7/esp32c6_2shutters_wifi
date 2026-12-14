#include "WebUi.h"

#include <ArduinoJson.h>
#include <WiFi.h>


#include "../config/ConfigStore.h"
#include "../core/Log.h"
#include "../core/System.h"
#include "MqttService.h"
#include "ProvisioningFsm.h"
#include "WifiService.h"

namespace sc {
namespace {

constexpr const char* kTag = "web";
constexpr uint32_t kRescanMs = 20000;
constexpr const char* kTail = "</main></body></html>";

const char kHead[] = R"HTML(<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Shutter controller setup</title><style>
:root{color-scheme:light dark;--bg:#f4f5f7;--card:#fff;--fg:#1d1f23;--mute:#6b7280;--line:#d6d9de;--acc:#2563eb;--bad:#dc2626;--ok:#16a34a}
@media(prefers-color-scheme:dark){:root{--bg:#111317;--card:#1b1e24;--fg:#e8eaed;--mute:#9aa1ab;--line:#30343c;--acc:#5b8def}}
*{box-sizing:border-box}body{margin:0;font:16px/1.45 system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--fg)}
main{max-width:440px;margin:0 auto;padding:24px 16px 40px}h1{font-size:22px;margin:0 0 4px}p{margin:0 0 16px;color:var(--mute)}
form,.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:18px;margin-bottom:16px}
h2{font-size:15px;margin:0 0 12px}label{display:block;font-size:14px;color:var(--mute);margin:12px 0 4px}h2+label{margin-top:0}
input{width:100%;font:inherit;padding:10px 12px;border:1px solid var(--line);border-radius:8px;background:transparent;color:var(--fg)}
input:focus{outline:2px solid var(--acc);border-color:transparent}.row{display:flex;gap:10px}.row>div:first-child{flex:1}.row>div:last-child{width:96px}
button{width:100%;font:inherit;font-weight:600;padding:12px;border:0;border-radius:8px;background:var(--acc);color:#fff;margin-top:18px}
.st{display:flex;justify-content:space-between;gap:12px;font-size:14px;padding:4px 0}.st b{font-weight:500;text-align:right}
.bad{color:var(--bad)}.ok{color:var(--ok)}ul{margin:0;padding-left:18px}.hint{font-size:13px;color:var(--mute);margin:6px 0 0}
</style></head><body><main>)HTML";


String esc(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); ++i) {
    const char c = s[i];
    if (c == '&') o += F("&amp;");
    else if (c == '<') o += F("&lt;");
    else if (c == '>') o += F("&gt;");
    else if (c == '"') o += F("&quot;");
    else o += c;
  }
  return o;
}

String statusRow(const char* label, const String& value, const char* cls) {
  return String(F("<div class=st><span>")) + label + F("</span><b class=") + cls + ">" + esc(value) + F("</b></div>");
}

void addLines(String& html, const String& lines) {
  int start = 0;
  while (start < static_cast<int>(lines.length())) {
    int end = lines.indexOf('\n', start);
    if (end < 0) end = lines.length();
    if (end > start) html += String(F("<li>")) + esc(lines.substring(start, end)) + F("</li>");
    start = end + 1;
  }
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

String formValue(const String& body, const char* key) {
  const size_t keyLen = strlen(key);
  size_t pos = 0;
  while (pos <= body.length()) {
    int end = body.indexOf('&', pos);
    if (end < 0) end = body.length();
    if (static_cast<size_t>(end) - pos > keyLen && body[pos + keyLen] == '=' &&
        !strncmp(body.c_str() + pos, key, keyLen)) {
      String out;
      for (size_t i = pos + keyLen + 1; i < static_cast<size_t>(end); ++i) {
        const char c = body[i];
        if (c == '+') {
          out += ' ';
        } else if (c == '%' && i + 2 < static_cast<size_t>(end) && hexVal(body[i + 1]) >= 0 &&
                   hexVal(body[i + 2]) >= 0) {
          out += static_cast<char>(hexVal(body[i + 1]) * 16 + hexVal(body[i + 2]));
          i += 2;
        } else {
          out += c;
        }
      }
      return out;
    }
    pos = end + 1;
  }
  return String();
}

void WebUi::begin(const Context& ctx) { ctx_ = ctx; }

void WebUi::loop(uint32_t nowMs) {
  // MQTT settings saved on the page apply after a restart, once AP mode is over
  // (so the Wi-Fi attempt is not cut short).
  if (restartAfterConnect_ && !ctx_.wifi->fsm().provisioning()) {
    restartAfterConnect_ = false;
    System::scheduleRestart(3000, "MQTT settings changed on the setup page");
  }
  if (!ctx_.wifi->apActive()) {
    hadScan_ = false;
    return;
  }
  if (scanning_) collectScan();
  else if (!hadScan_) startScan(nowMs);  // have the list ready when the page opens
}

void WebUi::startScan(uint32_t nowMs) {
  if (scanning_) return;
  scanning_ = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
  lastScanMs_ = nowMs;
  hadScan_ = true;
}

void WebUi::collectScan() {
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  scanning_ = false;
  if (n < 0) return;
  // Strongest first, each name once.
  constexpr int kMaxResults = 64;
  networkCount_ = 0;
  bool used[kMaxResults] = {};
  while (networkCount_ < kMaxNetworks) {
    int best = -1;
    for (int i = 0; i < n && i < kMaxResults; ++i)
      if (!used[i] && (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best))) best = i;
    if (best < 0) break;
    used[best] = true;
    const String ssid = WiFi.SSID(best);
    bool dup = ssid.length() == 0;  // hidden network
    for (uint8_t j = 0; j < networkCount_ && !dup; ++j) dup = networks_[j] == ssid;
    if (!dup) networks_[networkCount_++] = ssid;
  }
  WiFi.scanDelete();
}

String WebUi::page(const String& body) const {
  String out;
  out.reserve(strlen(kHead) + body.length() + 32);
  out += kHead;
  out += body;
  out += kTail;
  return out;
}

void WebUi::renderIndex(BridgeJob& j) {
  const AppConfig& c = *ctx_.cfg;
  if (!ctx_.wifi->apActive()) {
    j.status = 404;
    j.out = "This controller is set up with the Smart Home app (or Home Assistant).\n"
            "The setup page is only open in AP mode: hold both STOP buttons for 10 seconds.\n";
    return;
  }
  if (millis() - lastScanMs_ > kRescanMs) startScan(millis());

  String b;
  b.reserve(3800);
  b += F("<h1>Shutter controller</h1><p>Connect it to your home Wi-Fi (2.4 GHz). "
         "Easier: use the Smart Home app, which does this for you.</p>");

  b += F("<div class=card><h2>Status</h2>");
  const ProvisioningFsm& fsm = ctx_.wifi->fsm();
  const bool wifiOk = ctx_.wifi->connected();
  String wifiText = c.wifi.ssid[0] ? String(toString(fsm.state())) : String("not set");
  if (fsm.phase() == ProvisioningFsm::Phase::Verifying) wifiText = "connecting...";
  else if (fsm.phase() == ProvisioningFsm::Phase::Succeeded) wifiText = String("connected to ") + WiFi.SSID();
  else if (wifiOk) wifiText = String("connected to ") + c.wifi.ssid;
  b += statusRow("Wi-Fi", wifiText, wifiOk ? "ok" : "bad");
  if (fsm.lastError()[0] && !wifiOk) b += statusRow("Last error", fsm.lastError(), "bad");
  const bool haOk = ctx_.mqtt->connected();
  b += statusRow("Home Assistant", c.mqtt.host[0] ? ctx_.mqtt->stateName() : "not used", haOk ? "ok" : "");
  b += statusRow("AP mode closes in", String(fsm.remainingS(millis())) + " s", "");
  b += F("</div>");

  b += F("<form method=post action=/save><h2>Home Wi-Fi</h2><label for=ssid>Network name</label>"
         "<input id=ssid name=ssid list=nets required maxlength=32 autocapitalize=off autocorrect=off value=\"");
  b += esc(c.wifi.ssid);
  b += F("\"><datalist id=nets>");
  for (uint8_t i = 0; i < networkCount_; ++i) b += String(F("<option value=\"")) + esc(networks_[i]) + F("\">");
  b += F("</datalist>");
  if (scanning_ && networkCount_ == 0) b += F("<div class=hint>Looking for networks... reload in a few seconds.</div>");
  b += F("<label for=wp>Password</label><input id=wp name=wifi_pass type=password maxlength=64 placeholder=\"");
  if (c.wifi.password[0]) b += F("unchanged");
  b += F("\"><div class=hint>2.4 GHz networks only. The network is saved only after the controller joined it.</div>");

  b += F("<h2 style=margin-top:22px>Home Assistant (optional)</h2><div class=row><div><label for=mh>MQTT broker address</label>"
         "<input id=mh name=mqtt_host maxlength=63 autocapitalize=off autocorrect=off placeholder=\"leave empty if not used\" value=\"");
  b += esc(c.mqtt.host);
  b += F("\"></div><div><label for=mp>Port</label><input id=mp name=mqtt_port type=number min=1 max=65535 value=\"");
  b += c.mqtt.port;
  b += F("\"></div></div><label for=mu>Username</label><input id=mu name=mqtt_user maxlength=63 autocapitalize=off "
         "autocorrect=off value=\"");
  b += esc(c.mqtt.user);
  b += F("\"><label for=mw>Password</label><input id=mw name=mqtt_pass type=password maxlength=63 placeholder=\"");
  if (c.mqtt.password[0]) b += F("unchanged");
  b += F("\"><button type=submit>Save and connect</button></form>");
  j.out = page(b);
  j.status = 200;
}

void WebUi::save(BridgeJob& j) {
  if (!ctx_.wifi->apActive()) {
    j.status = 403;
    j.out = "The setup page is closed.";
    return;
  }
  const AppConfig& c = *ctx_.cfg;
  const String ssid = formValue(j.in, "ssid");
  String wifiPass = formValue(j.in, "wifi_pass");
  String host = formValue(j.in, "mqtt_host");
  host.trim();
  const String user = formValue(j.in, "mqtt_user");
  const String mqttPass = formValue(j.in, "mqtt_pass");
  const long port = formValue(j.in, "mqtt_port").toInt();
  j.in = "";  // holds passwords

  String errors, warnings;
  if (!ssid.length()) errors += "Enter the name of your Wi-Fi network.\n";
  // An empty password field keeps the saved password of the same network.
  if (!wifiPass.length() && ssid == c.wifi.ssid) wifiPass = c.wifi.password;

  // MQTT is saved at once (it needs a restart to apply).
  bool mqttChanged = false;
  if (!errors.length()) {
    JsonDocument patch;
    patch["mqtt"]["host"] = host;
    if (port > 0) patch["mqtt"]["port"] = port;
    patch["mqtt"]["user"] = user;
    if (mqttPass.length()) patch["mqtt"]["password"] = mqttPass;
    else if (user != c.mqtt.user) patch["mqtt"]["password"] = "";
    mqttChanged = host != c.mqtt.host || (port > 0 && port != c.mqtt.port) || user != c.mqtt.user ||
                  mqttPass.length() > 0;
    if (mqttChanged && !ctx_.store->applyPatch(*ctx_.cfg, patch.as<JsonVariantConst>(), errors, warnings))
      mqttChanged = false;
    patch.clear();
  }

  bool trying = false;
  if (!errors.length()) {
    trying = ctx_.wifi->tryCredentials(ssid.c_str(), wifiPass.c_str());
    if (!trying) errors += "Check the network name and password (8 to 64 characters, or empty for an open network).\n";
  }
  wifiPass = "";

  String b;
  if (trying) {
    SC_LOGI(kTag, "Setup page: trying Wi-Fi \"%s\"", ssid.c_str());
    restartAfterConnect_ = mqttChanged;
    b += F("<h1>Connecting...</h1><div class=card><p style=margin:0>The controller is joining <b>");
    b += esc(ssid);
    b += F("</b>. When it is connected the LED shows green for 3 seconds and this network closes; switch your "
           "phone back to your home Wi-Fi. If the password was wrong, this page shows the error: "
           "<a href=/>reload it</a> in a few seconds.</p></div>");
  } else {
    b += F("<h1>Not saved</h1><div class=card><ul class=bad>");
    addLines(b, errors);
    b += F("</ul></div><a href=/><button type=button>Back</button></a>");
  }
  j.out = page(b);
  j.status = 200;
}

}  // namespace sc
