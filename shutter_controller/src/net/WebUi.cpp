#include "WebUi.h"

#include <ArduinoJson.h>
#include <WiFi.h>

#include "../config/ConfigStore.h"
#include "../core/Log.h"
#include "../core/System.h"
#include "MqttService.h"
#include "WifiService.h"

namespace sc {
namespace {

constexpr const char* kTag = "web";
constexpr uint32_t kRescanMs = 20000;

const char kHead[] PROGMEM = R"HTML(<!DOCTYPE html><html><head><meta charset="utf-8">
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

}  // namespace

void WebUi::begin(const Context& ctx) {
  ctx_ = ctx;
  server_.on("/", HTTP_GET, [this] { handleIndex(); });
  server_.on("/save", HTTP_POST, [this] { handleSave(); });
  server_.onNotFound([this] { handleNotFound(); });
  server_.begin();
}

void WebUi::loop(uint32_t nowMs) {
  server_.handleClient();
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

void WebUi::sendPage(const String& body) {
  server_.sendHeader("Cache-Control", "no-store");
  server_.setContentLength(strlen_P(kHead) + body.length() + 14);
  server_.send(200, "text/html; charset=utf-8", "");
  server_.sendContent_P(kHead);
  server_.sendContent(body);
  server_.sendContent("</main></body>");
}

void WebUi::handleIndex() {
  const AppConfig& c = *ctx_.cfg;
  if (!ctx_.wifi->apActive()) {
    server_.send(200, "text/plain; charset=utf-8",
                 "This shutter controller is set up from Home Assistant.\n"
                 "The setup page opens when the Wi-Fi or Home Assistant cannot be reached,\n"
                 "or when \"Open setup page\" is pressed in Home Assistant.\n");
    return;
  }
  if (millis() - lastScanMs_ > kRescanMs) startScan(millis());

  String b;
  b.reserve(3500);
  b += F("<h1>Shutter controller</h1><p>Connect it to your home Wi-Fi and to Home Assistant. "
         "All other settings are in Home Assistant once it is connected.</p>");

  b += F("<div class=card><h2>Status</h2>");
  const bool wifiOk = ctx_.wifi->connected();
  String wifiText = c.wifi.ssid[0] ? String(ctx_.wifi->stateName()) : String("not set");
  if (wifiOk) wifiText = String("connected to ") + c.wifi.ssid;
  b += statusRow("Wi-Fi", wifiText, wifiOk ? "ok" : "bad");
  const bool haOk = ctx_.mqtt->connected();
  b += statusRow("Home Assistant", c.mqtt.host[0] ? ctx_.mqtt->stateName() : "not set", haOk ? "ok" : "bad");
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
  b += F("\">");

  b += F("<h2 style=margin-top:22px>Home Assistant</h2><div class=row><div><label for=mh>MQTT broker address</label>"
         "<input id=mh name=mqtt_host required maxlength=63 autocapitalize=off autocorrect=off placeholder=192.168.1.2 value=\"");
  b += esc(c.mqtt.host);
  b += F("\"></div><div><label for=mp>Port</label><input id=mp name=mqtt_port type=number min=1 max=65535 value=\"");
  b += c.mqtt.port;
  b += F("\"></div></div><label for=mu>Username</label><input id=mu name=mqtt_user maxlength=63 autocapitalize=off "
         "autocorrect=off value=\"");
  b += esc(c.mqtt.user);
  b += F("\"><label for=mw>Password</label><input id=mw name=mqtt_pass type=password maxlength=63 placeholder=\"");
  if (c.mqtt.password[0]) b += F("unchanged");
  b += F("\"><div class=hint>The Mosquitto broker app: its login, or a Home Assistant user.</div>"
         "<button type=submit>Save and connect</button></form>");
  sendPage(b);
}

void WebUi::handleSave() {
  if (!ctx_.wifi->apActive()) {
    server_.send(403, "text/plain", "The setup page is closed.");
    return;
  }
  const AppConfig& c = *ctx_.cfg;
  const String ssid = server_.arg("ssid");
  const String wifiPass = server_.arg("wifi_pass");
  String host = server_.arg("mqtt_host");
  host.trim();
  const String user = server_.arg("mqtt_user");
  const String mqttPass = server_.arg("mqtt_pass");
  const long port = server_.arg("mqtt_port").toInt();

  String errors, warnings;
  if (!ssid.length()) errors += "Enter the name of your Wi-Fi network.\n";
  if (!host.length()) errors += "Enter the address of the MQTT broker (Home Assistant).\n";

  JsonDocument patch;
  patch["wifi"]["ssid"] = ssid;
  // An empty password field keeps the saved password, unless the network changed.
  if (wifiPass.length()) patch["wifi"]["password"] = wifiPass;
  else if (ssid != c.wifi.ssid) patch["wifi"]["password"] = "";
  patch["mqtt"]["host"] = host;
  patch["mqtt"]["port"] = port;
  patch["mqtt"]["user"] = user;
  if (mqttPass.length()) patch["mqtt"]["password"] = mqttPass;
  else if (user != c.mqtt.user) patch["mqtt"]["password"] = "";

  bool ok = false;
  if (!errors.length()) ok = ctx_.store->applyPatch(*ctx_.cfg, patch.as<JsonVariantConst>(), errors, warnings);

  String b;
  if (ok) {
    SC_LOGI(kTag, "Connection settings saved: Wi-Fi \"%s\", MQTT %s:%ld", ssid.c_str(), host.c_str(), port);
    b += F("<h1>Saved</h1><div class=card><p style=margin:0>The controller restarts and connects to <b>");
    b += esc(ssid);
    b += F("</b>. Switch your phone back to your home Wi-Fi.<br><br>When the LED stops blinking it is connected, "
           "and it appears in Home Assistant under <b>Settings &rarr; Devices &amp; services &rarr; MQTT</b>. "
           "If something is wrong, this setup network comes back by itself.</p></div>");
    System::scheduleRestart(2000, "connection settings saved");
  } else {
    b += F("<h1>Not saved</h1><div class=card><ul class=bad>");
    addLines(b, errors);
    b += F("</ul></div><a href=/><button type=button>Back</button></a>");
  }
  sendPage(b);
}

void WebUi::handleNotFound() {
  // Captive portal: any other address (phone connectivity checks) goes to the setup page.
  if (ctx_.wifi->apActive()) {
    server_.sendHeader("Location", String("http://") + ctx_.wifi->apIp().toString() + "/", true);
    server_.send(302, "text/plain", "");
    return;
  }
  server_.send(404, "text/plain", "Not found");
}

}  // namespace sc
