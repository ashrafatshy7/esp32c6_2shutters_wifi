#pragma once
// SHA-256 and HMAC-SHA256 (FIPS 180-4, RFC 2104), pure C++ so the device
// authentication code is covered by the host tests and matches the mobile app
// bit for bit. Also constant-time comparison for MACs.

#include <stddef.h>
#include <stdint.h>

namespace sc {

class Sha256 {
 public:
  static constexpr size_t kDigestLen = 32;
  static constexpr size_t kBlockLen = 64;

  Sha256() { reset(); }
  void reset();
  void update(const void* data, size_t len);
  void finish(uint8_t out[kDigestLen]);

  static void hash(const void* data, size_t len, uint8_t out[kDigestLen]);

 private:
  void block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buf_[kBlockLen];
  size_t bufLen_ = 0;
  uint64_t total_ = 0;
};

class HmacSha256 {
 public:
  HmacSha256(const void* key, size_t keyLen);
  void update(const void* data, size_t len);
  void update(const char* text);  // without the terminating zero
  void finish(uint8_t out[Sha256::kDigestLen]);

  static void mac(const void* key, size_t keyLen, const void* data, size_t len, uint8_t out[Sha256::kDigestLen]);

 private:
  Sha256 inner_;
  uint8_t opad_[Sha256::kBlockLen];
};

// Compares in time independent of where the first difference is.
bool constantTimeEqual(const void* a, const void* b, size_t len);

// Lower-case hex of `len` bytes; out needs 2*len+1 chars.
void bytesToHex(const uint8_t* in, size_t len, char* out);
// Parses exactly 2*len hex digits (either case). False on any other input.
bool hexToBytes(const char* in, uint8_t* out, size_t len);

}  // namespace sc
