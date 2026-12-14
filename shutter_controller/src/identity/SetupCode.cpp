#include "SetupCode.h"

#include <stdio.h>
#include <string.h>

#include "../core/Sha256.h"

namespace sc {
namespace {
constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

int valueOf(char c) {
  if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  if (c == 'O') c = '0';
  if (c == 'I' || c == 'L') c = '1';
  const char* p = strchr(kAlphabet, c);
  return (p && c) ? static_cast<int>(p - kAlphabet) : -1;
}
}  // namespace

void base32Encode(const uint8_t* in, size_t inLen, char* out, size_t chars) {
  uint32_t acc = 0;
  int bits = 0;
  size_t pos = 0;
  size_t n = 0;
  while (n < chars) {
    if (bits < 5) {
      const uint8_t next = pos < inLen ? in[pos] : 0;
      ++pos;
      acc = (acc << 8) | next;
      bits += 8;
    }
    out[n++] = kAlphabet[(acc >> (bits - 5)) & 0x1f];
    bits -= 5;
  }
  out[chars] = '\0';
}

bool normalizeSetupCode(const char* in, char* out) {
  if (!in) return false;
  size_t n = 0;
  for (const char* p = in; *p; ++p) {
    if (*p == '-' || *p == ' ') continue;
    const int v = valueOf(*p);
    if (v < 0 || n >= kSetupCodeLen) return false;
    out[n++] = kAlphabet[v];
  }
  out[n] = '\0';
  return n == kSetupCodeLen;
}

void formatSetupCode(const char* c, char* out) {
  snprintf(out, 15, "%.4s-%.4s-%.4s", c, c + 4, c + 8);
}

void setupCodeFromRandom(const uint8_t rnd[8], char* out) { base32Encode(rnd, 8, out, kSetupCodeLen); }

void deviceIdFromMac(const uint8_t mac[6], char* out) {
  snprintf(out, kDeviceIdLen + 1, "C6-%02X%02X%02X%02X", mac[2], mac[3], mac[4], mac[5]);
}

void apSsidFor(const char* deviceId, char* out, size_t cap) {
  const size_t len = strlen(deviceId);
  snprintf(out, cap, "%s%s", kApSsidPrefix, len >= 4 ? deviceId + len - 4 : deviceId);
}

void derive(const char* code, const char* deviceId, const char* label, uint8_t out[32]) {
  HmacSha256 h(code, strlen(code));
  h.update(label);
  h.update("|");
  h.update(deviceId);
  h.finish(out);
}

void derivePairingSecrets(const char* code, const char* deviceId, PairingSecrets& s) {
  uint8_t d[32];
  derive(code, deviceId, "softap-psk", d);
  base32Encode(d, sizeof(d), s.apPassword, kDerivedTextLen);
  derive(code, deviceId, "softap-pop", d);
  base32Encode(d, sizeof(d), s.pop, kDerivedTextLen);
  derive(code, deviceId, "esptouch-key", d);
  base32Encode(d, sizeof(d), s.esptouchKey, kDerivedTextLen);
  derive(code, deviceId, "claim-key", s.claimKey);
  memset(d, 0, sizeof(d));
}

}  // namespace sc
