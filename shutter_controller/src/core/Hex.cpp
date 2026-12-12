#include "Hex.h"

namespace sc {

bool parseHex(const char* s, uint64_t& out, uint8_t maxDigits) {
  if (!s) return false;
  while (*s == ' ') ++s;
  if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
  uint64_t v = 0;
  uint8_t digits = 0;
  for (; *s; ++s) {
    const char c = *s;
    uint8_t d;
    if (c >= '0' && c <= '9') d = static_cast<uint8_t>(c - '0');
    else if (c >= 'a' && c <= 'f') d = static_cast<uint8_t>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') d = static_cast<uint8_t>(c - 'A' + 10);
    else if (c == ' ') continue;
    else return false;
    if (++digits > maxDigits) return false;
    v = (v << 4) | d;
  }
  if (digits == 0) return false;
  out = v;
  return true;
}

void toHex(uint64_t value, uint8_t digits, char* out) {
  static const char kDigits[] = "0123456789ABCDEF";
  for (int i = digits - 1; i >= 0; --i) {
    out[i] = kDigits[value & 0xF];
    value >>= 4;
  }
  out[digits] = '\0';
}

}  // namespace sc
