#pragma once
// The device's stable identity and pairing secrets.
//
//  * deviceId      "C6-XXXXXXXX" from the station MAC (stable, public; not a secret)
//  * setup code    12 random base32 characters, created on the first start and
//                  kept in NVS ("sc_id"). It is written on the device label and
//                  never logged; the serial command "pairing" shows it on request.
//  * derived       SoftAP SSID + WPA2 password, Security 2 PoP (as SRP6a salt +
//                  verifier), ESPTouch V2 AES key and the claim key (SetupCode.h).
//
// Neither a Wi-Fi reset nor a factory reset changes the identity: the printed
// label stays valid for the life of the device.

#include <stddef.h>
#include <stdint.h>

#include "SetupCode.h"

namespace sc {

class DeviceIdentity {
 public:
  // Loads or creates the identity. Call after Wi-Fi is started (true random numbers).
  bool begin();

  const char* deviceId() const { return deviceId_; }
  const char* apSsid() const { return apSsid_; }
  const PairingSecrets& secrets() const { return secrets_; }
  const char* setupCode() const { return code_; }  // normalized, no dashes

  // SRP6a salt and verifier for Security 2 (username "wifiprov", password = PoP).
  // Generated once and kept in NVS. False if they could not be made.
  bool sec2Params(const char** salt, uint16_t* saltLen, const char** verifier, uint16_t* verifierLen);

 private:
  bool loadSrp();
  bool makeSrp();

  char deviceId_[kDeviceIdLen + 1] = {};
  char apSsid_[33] = {};
  char code_[kSetupCodeLen + 1] = {};
  PairingSecrets secrets_{};
  char* salt_ = nullptr;
  uint16_t saltLen_ = 0;
  char* verifier_ = nullptr;
  uint16_t verifierLen_ = 0;
};

}  // namespace sc
