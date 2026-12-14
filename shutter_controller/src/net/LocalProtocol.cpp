#include "LocalProtocol.h"

#include <stdio.h>
#include <string.h>

#include "../core/Sha256.h"

namespace sc {
namespace proto {
namespace {

// Builds "a|b|c..." into a stack buffer and MACs it.
void macOf(const uint8_t* key, size_t keyLen, const char* const* parts, size_t n, uint8_t out[32]) {
  HmacSha256 h(key, keyLen);
  for (size_t i = 0; i < n; ++i) {
    if (i) h.update("|");
    h.update(parts[i]);
  }
  h.finish(out);
}

void macHexOf(const uint8_t* key, size_t keyLen, const char* const* parts, size_t n, char out[kMacHex + 1]) {
  uint8_t mac[32];
  macOf(key, keyLen, parts, n, mac);
  bytesToHex(mac, sizeof(mac), out);
}

}  // namespace

void hmacHex(const uint8_t* key, size_t keyLen, const char* msg, char out[kMacHex + 1]) {
  uint8_t mac[32];
  HmacSha256::mac(key, keyLen, msg, strlen(msg), mac);
  bytesToHex(mac, sizeof(mac), out);
}

void claimProof(const uint8_t k[32], const char* deviceId, const char* clientId, const char* nonce, const char* cnonce,
                char out[kMacHex + 1]) {
  const char* parts[] = {"claim", "v1", deviceId, clientId, nonce, cnonce};
  macHexOf(k, 32, parts, 6, out);
}

void clientKeyFor(const uint8_t k[32], const char* deviceId, const char* clientId, const char* nonce,
                  const char* cnonce, uint8_t out[32]) {
  const char* parts[] = {"client-key", "v1", deviceId, clientId, nonce, cnonce};
  macOf(k, 32, parts, 6, out);
}

void claimedProof(const uint8_t k[32], const char* deviceId, const char* cnonce, char out[kMacHex + 1]) {
  const char* parts[] = {"claimed", "v1", deviceId, cnonce};
  macHexOf(k, 32, parts, 4, out);
}

void authMac(const uint8_t k[32], const char* deviceId, const char* clientId, const char* nonce, const char* cnonce,
             char out[kMacHex + 1]) {
  const char* parts[] = {"auth", "v1", deviceId, clientId, nonce, cnonce};
  macHexOf(k, 32, parts, 6, out);
}

void deviceProof(const uint8_t k[32], const char* deviceId, const char* clientId, const char* cnonce,
                 const char* nonce, char out[kMacHex + 1]) {
  const char* parts[] = {"device", "v1", deviceId, clientId, cnonce, nonce};
  macHexOf(k, 32, parts, 6, out);
}

void sessionKey(const uint8_t k[32], const char* nonce, const char* cnonce, uint8_t out[32]) {
  const char* parts[] = {"session", "v1", nonce, cnonce};
  macOf(k, 32, parts, 4, out);
}

bool macEquals(const char* expectedHex, const char* receivedHex) {
  uint8_t a[32], b[32];
  if (!hexToBytes(expectedHex, a, 32) || !hexToBytes(receivedHex, b, 32)) return false;
  return constantTimeEqual(a, b, 32);
}

bool signFrame(const uint8_t session[32], char dir, const char* json, char* out, size_t cap) {
  const size_t len = strlen(json);
  if (kMacHex + 1 + len + 1 > cap) return false;
  HmacSha256 h(session, 32);
  const char prefix[2] = {dir, '.'};
  h.update(prefix, 2);
  h.update(json, len);
  uint8_t mac[32];
  h.finish(mac);
  bytesToHex(mac, sizeof(mac), out);
  out[kMacHex] = '.';
  memcpy(out + kMacHex + 1, json, len + 1);
  return true;
}

const char* verifyFrame(const uint8_t session[32], char dir, const char* frame, size_t len) {
  if (!frame || len < kMacHex + 3 || len > kMaxFrame || frame[kMacHex] != '.') return nullptr;
  uint8_t received[32];
  char hex[kMacHex + 1];
  memcpy(hex, frame, kMacHex);
  hex[kMacHex] = '\0';
  if (!hexToBytes(hex, received, 32)) return nullptr;
  HmacSha256 h(session, 32);
  const char prefix[2] = {dir, '.'};
  h.update(prefix, 2);
  h.update(frame + kMacHex + 1, len - kMacHex - 1);
  uint8_t expected[32];
  h.finish(expected);
  if (!constantTimeEqual(expected, received, 32)) return nullptr;
  return frame + kMacHex + 1;
}

bool isHexToken(const char* s, size_t minLen, size_t maxLen) {
  if (!s) return false;
  const size_t n = strlen(s);
  if (n < minLen || n > maxLen) return false;
  for (size_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}

bool isCleanText(const char* s, size_t maxLen) {
  if (!s) return false;
  const size_t n = strlen(s);
  if (n == 0 || n > maxLen) return false;
  for (size_t i = 0; i < n; ++i)
    if (static_cast<unsigned char>(s[i]) < 0x20 || s[i] == 0x7f) return false;
  return true;
}

}  // namespace proto
}  // namespace sc
