#pragma once
// Minimal stand-in for the Arduino core, just enough to compile the
// configuration code on a computer for the host tests.
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <string>

#define PIN_RGB_LED 8

class Print {};

class String {
 public:
  String() = default;
  String(const char* s) : s_(s ? s : "") {}
  String(const std::string& s) : s_(s) {}
  String(char c) : s_(1, c) {}
  String(int v) : s_(std::to_string(v)) {}
  String(unsigned v) : s_(std::to_string(v)) {}
  String(long v) : s_(std::to_string(v)) {}
  String(unsigned long v) : s_(std::to_string(v)) {}
  String(float v, unsigned decimals) {
    char b[32];
    snprintf(b, sizeof(b), "%.*f", static_cast<int>(decimals), static_cast<double>(v));
    s_ = b;
  }
  unsigned length() const { return static_cast<unsigned>(s_.size()); }
  const char* c_str() const { return s_.c_str(); }
  String& operator+=(const String& o) { s_ += o.s_; return *this; }
  String& operator+=(const char* o) { s_ += o; return *this; }
  String& operator+=(char c) { s_ += c; return *this; }
  bool concat(const char* p, unsigned n) { s_.append(p, n); return true; }
  bool operator==(const char* o) const { return s_ == o; }
  bool operator==(const String& o) const { return s_ == o.s_; }
  bool operator!=(const String& o) const { return s_ != o.s_; }
  int indexOf(char c, unsigned from = 0) const {
    const size_t p = s_.find(c, from);
    return p == std::string::npos ? -1 : static_cast<int>(p);
  }
  String substring(unsigned from, unsigned to) const { return String(s_.substr(from, to - from)); }
  // ArduinoJson custom writer interface.
  size_t write(uint8_t c) { s_ += static_cast<char>(c); return 1; }
  size_t write(const uint8_t* p, size_t n) { s_.append(reinterpret_cast<const char*>(p), n); return n; }

 private:
  std::string s_;
};

template <typename T>
inline String operator+(const String& a, const T& b) { String r(a); r += String(b); return r; }
inline String operator+(const String& a, const char* b) { String r(a); r += b; return r; }
inline String operator+(const String& a, const String& b) { String r(a); r += b; return r; }
inline String operator+(const String& a, size_t b) { return a + String(static_cast<unsigned long>(b)); }
inline String operator+(const String& a, char b) { String r(a); r += b; return r; }
