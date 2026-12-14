#include "DeviceIdentity.h"

#include <Preferences.h>
#include <bootloader_random.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_srp.h>
#include <stdlib.h>
#include <string.h>

#include "../core/Log.h"
#include "../core/Sha256.h"

namespace sc {
namespace {
constexpr const char* kTag = "identity";
constexpr const char* kNamespace = "sc_id";
constexpr int kSaltLen = 16;

// Marks which PoP the stored verifier belongs to, without storing the PoP.
void popTag(const char* pop, char out[17]) {
  uint8_t h[32];
  Sha256::hash(pop, strlen(pop), h);
  bytesToHex(h, 8, out);
}
}  // namespace

bool DeviceIdentity::begin() {
  uint8_t mac[6] = {};
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
    SC_LOGE(kTag, "Cannot read the MAC address");
    return false;
  }
  deviceIdFromMac(mac, deviceId_);
  apSsidFor(deviceId_, apSsid_, sizeof(apSsid_));

  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    SC_LOGE(kTag, "Cannot open NVS");
    return false;
  }
  char stored[kSetupCodeLen + 4] = {};
  prefs.getString("code", stored, sizeof(stored));
  if (!normalizeSetupCode(stored, code_)) {
    // First start: a new random setup code. The hardware RNG is fed by the
    // radio (Wi-Fi is already started); bootloader_random adds the ADC noise source.
    uint8_t rnd[8];
    bootloader_random_enable();
    esp_fill_random(rnd, sizeof(rnd));
    bootloader_random_disable();
    setupCodeFromRandom(rnd, code_);
    memset(rnd, 0, sizeof(rnd));
    if (prefs.putString("code", code_) == 0) {
      SC_LOGE(kTag, "Cannot store the setup code");
      prefs.end();
      return false;
    }
    SC_LOGW(kTag, "New device identity created (serial command \"pairing\" shows the setup code)");
  }
  prefs.end();
  derivePairingSecrets(code_, deviceId_, secrets_);
  SC_LOGI(kTag, "Device %s, setup network %s", deviceId_, apSsid_);
  if (!loadSrp()) makeSrp();
  return true;
}


bool DeviceIdentity::loadSrp() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  char tag[17] = {}, expected[17];
  prefs.getString("srp_tag", tag, sizeof(tag));
  popTag(secrets_.pop, expected);
  const size_t sl = prefs.getBytesLength("srp_salt");
  const size_t vl = prefs.getBytesLength("srp_ver");
  bool ok = strcmp(tag, expected) == 0 && sl > 0 && sl < 64 && vl > 0 && vl <= 512;
  if (ok) {
    salt_ = static_cast<char*>(malloc(sl));
    verifier_ = static_cast<char*>(malloc(vl));
    ok = salt_ && verifier_ && prefs.getBytes("srp_salt", salt_, sl) == sl && prefs.getBytes("srp_ver", verifier_, vl) == vl;
    saltLen_ = static_cast<uint16_t>(sl);
    verifierLen_ = static_cast<uint16_t>(vl);
  }
  prefs.end();
  if (!ok) {
    free(salt_);
    free(verifier_);
    salt_ = verifier_ = nullptr;
  }
  return ok;
}

bool DeviceIdentity::makeSrp() {
  SC_LOGI(kTag, "Creating the AP-mode security parameters (first start only)");
  char* salt = nullptr;
  char* verifier = nullptr;
  int verifierLen = 0;
  const esp_err_t err = esp_srp_gen_salt_verifier(kSec2Username, strlen(kSec2Username), secrets_.pop,
                                                  strlen(secrets_.pop), &salt, kSaltLen, &verifier, &verifierLen);
  if (err != ESP_OK || !salt || !verifier) {
    SC_LOGE(kTag, "SRP6a verifier generation failed (%d)", static_cast<int>(err));
    free(salt);
    free(verifier);
    return false;
  }
  salt_ = salt;
  saltLen_ = kSaltLen;
  verifier_ = verifier;
  verifierLen_ = static_cast<uint16_t>(verifierLen);
  Preferences prefs;
  if (prefs.begin(kNamespace, false)) {
    char tag[17];
    popTag(secrets_.pop, tag);
    prefs.putBytes("srp_salt", salt_, saltLen_);
    prefs.putBytes("srp_ver", verifier_, verifierLen_);
    prefs.putString("srp_tag", tag);
    prefs.end();
  }
  return true;
}

bool DeviceIdentity::sec2Params(const char** salt, uint16_t* saltLen, const char** verifier, uint16_t* verifierLen) {
  if (!salt_ && !makeSrp()) return false;
  *salt = salt_;
  *saltLen = saltLen_;
  *verifier = verifier_;
  *verifierLen = verifierLen_;
  return true;
}

}  // namespace sc
