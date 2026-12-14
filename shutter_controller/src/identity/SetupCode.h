#pragma once
// Per-device pairing secrets, derived from the device's random setup code.
// Pure C++ (host-tested). The mobile app implements the same derivation
// (app/src/lib/crypto/pairing.ts); docs/PROTOCOL.md is the specification.
//
// Every device gets a random 60-bit setup code on its first start (12 Crockford
// base32 characters, shown as XXXX-XXXX-XXXX on the label / console). From it:
//   SoftAP WPA2 password  = B32(HMAC(code, "softap-psk|"   + deviceId))[0..16]
//   Security 2 PoP        = B32(HMAC(code, "softap-pop|"   + deviceId))[0..16]
//   ESPTouch V2 AES key   = B32(HMAC(code, "esptouch-key|" + deviceId))[0..16]
//   claim key (32 bytes)  =      HMAC(code, "claim-key|"    + deviceId)
// with HMAC = HMAC-SHA256 keyed by the normalized code (ASCII). No secret is
// shared between devices, and none is compiled into the firmware or the app.

#include <stddef.h>
#include <stdint.h>

namespace sc {

constexpr size_t kSetupCodeLen = 12;        // characters, without dashes
constexpr size_t kDeviceIdLen = 11;         // "C6-A3F2B891"
constexpr size_t kDerivedTextLen = 16;      // AP password, PoP, ESPTouch key
constexpr const char* kApSsidPrefix = "SmartHome-C6-";
constexpr const char* kSec2Username = "wifiprov";  // Espressif default for Security 2
constexpr const char* kDeviceType = "dual_shutter";

struct PairingSecrets {
  char apPassword[kDerivedTextLen + 1];
  char pop[kDerivedTextLen + 1];
  char esptouchKey[kDerivedTextLen + 1];
  uint8_t claimKey[32];
};

// Crockford base32 of a bit stream (MSB first), exactly `chars` characters.
void base32Encode(const uint8_t* in, size_t inLen, char* out, size_t chars);
// Upper-cases, drops '-' and spaces, maps O->0 and I/L->1. False unless exactly
// 12 valid characters remain. out needs 13 chars.
bool normalizeSetupCode(const char* in, char* out);
// "ABCDEFGHJKMN" -> "ABCD-EFGH-JKMN"; out needs 15 chars.
void formatSetupCode(const char* normalized, char* out);
// 8 random bytes -> a new 12-character code (the first 60 bits are used).
void setupCodeFromRandom(const uint8_t rnd[8], char* out);

// "C6-" + bytes 2..5 of the station MAC in upper-case hex. out needs 12 chars.
void deviceIdFromMac(const uint8_t mac[6], char* out);
// "SmartHome-C6-" + the last 4 characters of the device ID. out needs 33 chars.
void apSsidFor(const char* deviceId, char* out, size_t cap);

void derive(const char* normalizedCode, const char* deviceId, const char* label, uint8_t out[32]);
void derivePairingSecrets(const char* normalizedCode, const char* deviceId, PairingSecrets& out);

}  // namespace sc
