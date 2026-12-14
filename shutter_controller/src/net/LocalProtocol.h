#pragma once
// Cryptographic helpers of the local control protocol (docs/PROTOCOL.md).
// Pure C++ (host-tested against the same vectors as the mobile app).
//
// Claim (pairing window open, proves knowledge of the setup code):
//   proof     = HMAC(claimKey, "claim|v1|<deviceId>|<clientId>|<nonce>|<cnonce>")
//   clientKey = HMAC(claimKey, "client-key|v1|<deviceId>|<clientId>|<nonce>|<cnonce>")
//   reply     = HMAC(clientKey, "claimed|v1|<deviceId>|<cnonce>")
// Session (every WebSocket connection, mutual authentication):
//   client    = HMAC(clientKey, "auth|v1|<deviceId>|<clientId>|<nonce>|<cnonce>")
//   device    = HMAC(clientKey, "device|v1|<deviceId>|<clientId>|<cnonce>|<nonce>")
//   session   = HMAC(clientKey, "session|v1|<nonce>|<cnonce>")
// Frames after authentication: "<mac>.<json>", mac = HMAC(session, "c.<json>")
// from the app and HMAC(session, "s.<json>") from the device; every JSON has a
// "seq" (replay and duplicate protection: the device checks the app's seq
// strictly; the app accepts each device seq once within a 32-frame window,
// because a reply can overtake an event that is still queued).
// All MACs are lower-case hex HMAC-SHA256; nonces are 32 hex characters.

#include <stddef.h>
#include <stdint.h>

namespace sc {
namespace proto {

constexpr int kVersion = 1;
constexpr size_t kMacHex = 64;
constexpr size_t kNonceHex = 32;
constexpr size_t kMaxFrame = 1024;

void hmacHex(const uint8_t* key, size_t keyLen, const char* msg, char out[kMacHex + 1]);

void claimProof(const uint8_t claimKey[32], const char* deviceId, const char* clientId, const char* nonce,
                const char* cnonce, char out[kMacHex + 1]);
void clientKeyFor(const uint8_t claimKey[32], const char* deviceId, const char* clientId, const char* nonce,
                  const char* cnonce, uint8_t out[32]);
void claimedProof(const uint8_t clientKey[32], const char* deviceId, const char* cnonce, char out[kMacHex + 1]);
void authMac(const uint8_t clientKey[32], const char* deviceId, const char* clientId, const char* nonce,
             const char* cnonce, char out[kMacHex + 1]);
void deviceProof(const uint8_t clientKey[32], const char* deviceId, const char* clientId, const char* cnonce,
                 const char* nonce, char out[kMacHex + 1]);
void sessionKey(const uint8_t clientKey[32], const char* nonce, const char* cnonce, uint8_t out[32]);

// Constant-time check of a received hex MAC against the expected one.
bool macEquals(const char* expectedHex, const char* receivedHex);

// Writes "<mac>.<json>" into out. False when it does not fit.
bool signFrame(const uint8_t session[32], char dir, const char* json, char* out, size_t cap);
// Checks a received frame. Returns the JSON part (inside `frame`) or nullptr.
const char* verifyFrame(const uint8_t session[32], char dir, const char* frame, size_t len);

// Lower-case / upper-case hex token of minLen..maxLen characters.
bool isHexToken(const char* s, size_t minLen, size_t maxLen);
// Printable text of 1..maxLen bytes without control characters (names).
bool isCleanText(const char* s, size_t maxLen);

}  // namespace proto
}  // namespace sc
