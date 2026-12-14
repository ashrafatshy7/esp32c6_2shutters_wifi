// Host test: SHA-256 / HMAC-SHA256 (FIPS 180-4 and RFC 4231 vectors), the
// pairing derivations and the local protocol MACs against the vectors of an
// independent Python implementation (tools/gen_vectors.py, test/vectors.h).

#include <stdio.h>
#include <string.h>

#include <string>

#include "../src/core/Sha256.h"
#include "../src/identity/SetupCode.h"
#include "../src/net/LocalProtocol.h"
#include "vectors.h"

using namespace sc;

static int gFailures = 0;
#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++gFailures;                                             \
    }                                                          \
  } while (0)
#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)

static std::string hexOf(const uint8_t* p, size_t n) {
  char buf[129];
  bytesToHex(p, n, buf);
  return buf;
}

static std::string sha(const std::string& s) {
  uint8_t d[32];
  Sha256::hash(s.data(), s.size(), d);
  return hexOf(d, 32);
}

static std::string hmac(const std::string& key, const std::string& msg) {
  uint8_t d[32];
  HmacSha256::mac(key.data(), key.size(), msg.data(), msg.size(), d);
  return hexOf(d, 32);
}

static void testSha256() {
  printf("SHA-256 (FIPS 180-4)\n");
  CHECK(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  // One million 'a', fed in odd-sized pieces (block boundary handling).
  Sha256 s;
  const std::string chunk(997, 'a');
  size_t left = 1000000;
  while (left) {
    const size_t n = left < chunk.size() ? left : chunk.size();
    s.update(chunk.data(), n);
    left -= n;
  }
  uint8_t d[32];
  s.finish(d);
  CHECK(hexOf(d, 32) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

static void testHmac() {
  printf("HMAC-SHA256 (RFC 4231)\n");
  CHECK(hmac(std::string(20, '\x0b'), "Hi There") ==
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
  CHECK(hmac("Jefe", "what do ya want for nothing?") ==
        "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  CHECK(hmac(std::string(20, '\xaa'), std::string(50, '\xdd')) ==
        "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe");
  // Key longer than the block size.
  CHECK(hmac(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First") ==
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
  // Incremental update == one-shot.
  HmacSha256 h("key", 3);
  h.update("The quick brown ");
  h.update("fox jumps over the lazy dog");
  uint8_t d[32];
  h.finish(d);
  CHECK(hexOf(d, 32) == "f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");

  const uint8_t a[4] = {1, 2, 3, 4}, b[4] = {1, 2, 3, 5};
  CHECK(constantTimeEqual(a, a, 4));
  CHECK(!constantTimeEqual(a, b, 4));
  uint8_t out[2];
  CHECK(hexToBytes("A0ff", out, 2) && out[0] == 0xa0 && out[1] == 0xff);
  CHECK(!hexToBytes("a0f", out, 2));
  CHECK(!hexToBytes("zz00", out, 2));
}

static void testSetupCode() {
  printf("Setup code and identity\n");
  uint8_t mac[6];
  CHECK(hexToBytes(vec::kMac, mac, 6));
  char id[kDeviceIdLen + 1];
  deviceIdFromMac(mac, id);
  CHECK_STR(id, vec::kDeviceId);
  char ssid[33];
  apSsidFor(id, ssid, sizeof(ssid));
  CHECK_STR(ssid, vec::kApSsid);

  uint8_t rnd[8];
  CHECK(hexToBytes(vec::kRandom8, rnd, 8));
  char code[kSetupCodeLen + 1];
  setupCodeFromRandom(rnd, code);
  CHECK_STR(code, vec::kCodeFromRandom);

  char norm[kSetupCodeLen + 1];
  CHECK(normalizeSetupCode(vec::kSetupCodeInput, norm));
  CHECK_STR(norm, vec::kSetupCode);
  CHECK(normalizeSetupCode("7KQ2 M9XD 4RTB", norm) && !strcmp(norm, vec::kSetupCode));
  CHECK(normalizeSetupCode("oooo-iiii-llll", norm) && !strcmp(norm, "000011111111"));  // look-alikes
  CHECK(!normalizeSetupCode("7KQ2-M9XD-4RT", norm));    // too short
  CHECK(!normalizeSetupCode("7KQ2-M9XD-4RTBX", norm));  // too long
  CHECK(!normalizeSetupCode("7KQ2-M9XD-4RTU", norm));   // U is not in the alphabet
  CHECK(!normalizeSetupCode(nullptr, norm));

  char formatted[15];
  formatSetupCode(vec::kSetupCode, formatted);
  CHECK_STR(formatted, vec::kSetupCodeFormatted);

  PairingSecrets s;
  derivePairingSecrets(vec::kSetupCode, vec::kDeviceId, s);
  CHECK_STR(s.apPassword, vec::kSecretsApPassword);
  CHECK_STR(s.pop, vec::kSecretsPop);
  CHECK_STR(s.esptouchKey, vec::kSecretsEsptouchKey);
  CHECK(hexOf(s.claimKey, 32) == vec::kSecretsClaimKeyHex);
  CHECK(strlen(s.apPassword) == 16 && strlen(s.esptouchKey) == 16);  // WPA2 >= 8, ESPTouch V2 key = 16

  // Another device with the same code gets different secrets.
  PairingSecrets other;
  derivePairingSecrets(vec::kSetupCode, "C6-00000001", other);
  CHECK(strcmp(other.apPassword, s.apPassword) != 0);
  CHECK(strcmp(other.esptouchKey, s.esptouchKey) != 0);
}

static void testProtocol() {
  printf("Local protocol\n");
  uint8_t claimKey[32], clientKey[32], session[32];
  CHECK(hexToBytes(vec::kSecretsClaimKeyHex, claimKey, 32));
  char out[proto::kMacHex + 1];
  proto::claimProof(claimKey, vec::kDeviceId, vec::kProtocolClientId, vec::kProtocolNonce, vec::kProtocolCnonce, out);
  CHECK_STR(out, vec::kProtocolClaimProof);
  proto::clientKeyFor(claimKey, vec::kDeviceId, vec::kProtocolClientId, vec::kProtocolNonce, vec::kProtocolCnonce,
                      clientKey);
  CHECK(hexOf(clientKey, 32) == vec::kProtocolClientKeyHex);
  proto::claimedProof(clientKey, vec::kDeviceId, vec::kProtocolCnonce, out);
  CHECK_STR(out, vec::kProtocolClaimedProof);
  proto::authMac(clientKey, vec::kDeviceId, vec::kProtocolClientId, vec::kProtocolNonce, vec::kProtocolCnonce, out);
  CHECK_STR(out, vec::kProtocolAuthMac);
  proto::deviceProof(clientKey, vec::kDeviceId, vec::kProtocolClientId, vec::kProtocolCnonce, vec::kProtocolNonce, out);
  CHECK_STR(out, vec::kProtocolDeviceProof);
  proto::sessionKey(clientKey, vec::kProtocolNonce, vec::kProtocolCnonce, session);
  CHECK(hexOf(session, 32) == vec::kProtocolSessionKeyHex);

  CHECK(proto::macEquals(vec::kProtocolAuthMac, vec::kProtocolAuthMac));
  std::string upper = vec::kProtocolAuthMac;
  for (char& c : upper) c = static_cast<char>(toupper(c));
  CHECK(proto::macEquals(vec::kProtocolAuthMac, upper.c_str()));  // hex case does not matter
  std::string wrong = vec::kProtocolAuthMac;
  wrong[10] = wrong[10] == '0' ? '1' : '0';
  CHECK(!proto::macEquals(vec::kProtocolAuthMac, wrong.c_str()));
  CHECK(!proto::macEquals(vec::kProtocolAuthMac, "abc"));
  CHECK(!proto::macEquals(vec::kProtocolAuthMac, ""));

  char frame[256];
  CHECK(proto::signFrame(session, 's', vec::kProtocolDeviceFrameJson, frame, sizeof(frame)));
  CHECK_STR(frame, vec::kProtocolDeviceFrame);
  CHECK(!proto::signFrame(session, 's', vec::kProtocolDeviceFrameJson, frame, 40));  // does not fit

  const char* json = proto::verifyFrame(session, 'c', vec::kProtocolClientFrame, strlen(vec::kProtocolClientFrame));
  CHECK(json && !strcmp(json, vec::kProtocolClientFrameJson));
  // Direction is bound: a device frame cannot be replayed as a client frame.
  CHECK(!proto::verifyFrame(session, 'c', vec::kProtocolDeviceFrame, strlen(vec::kProtocolDeviceFrame)));
  std::string tampered = vec::kProtocolClientFrame;
  tampered[tampered.size() - 2] = '2';  // "seq":2
  CHECK(!proto::verifyFrame(session, 'c', tampered.c_str(), tampered.size()));
  uint8_t otherSession[32] = {};
  CHECK(!proto::verifyFrame(otherSession, 'c', vec::kProtocolClientFrame, strlen(vec::kProtocolClientFrame)));
  CHECK(!proto::verifyFrame(session, 'c', "short", 5));
  CHECK(!proto::verifyFrame(session, 'c', nullptr, 0));
  std::string noDot = vec::kProtocolClientFrame;
  noDot[64] = ':';
  CHECK(!proto::verifyFrame(session, 'c', noDot.c_str(), noDot.size()));
  std::string huge(proto::kMaxFrame + 1, 'a');
  CHECK(!proto::verifyFrame(session, 'c', huge.c_str(), huge.size()));

  CHECK(proto::isHexToken("00ff", 4, 4));
  CHECK(!proto::isHexToken("00fg", 4, 4));
  CHECK(!proto::isHexToken("00f", 4, 8));
  CHECK(!proto::isHexToken(nullptr, 0, 4));
  CHECK(proto::isCleanText("Living room", 40));
  CHECK(proto::isCleanText("\xd7\xa1\xd7\x9c\xd7\x95\xd7\x9f", 40));  // Hebrew (UTF-8)
  CHECK(!proto::isCleanText("", 40));
  CHECK(!proto::isCleanText("a\nb", 40));
  CHECK(!proto::isCleanText("toolong", 3));
}

int main() {
  testSha256();
  testHmac();
  testSetupCode();
  testProtocol();
  if (gFailures) {
    printf("%d check(s) failed\n", gFailures);
    return 1;
  }
  printf("All crypto / identity / protocol tests passed\n");
  return 0;
}
