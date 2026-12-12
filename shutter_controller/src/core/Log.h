#pragma once
// Thread-safe logger: writes to Serial and keeps the latest lines in a RAM ring
// buffer so the serial "log" command can show what happened before.

#include <Arduino.h>

namespace sc {

enum class LogLevel : uint8_t { Debug, Info, Warn, Error };

const char* toString(LogLevel l);
bool parseLogLevel(const char* s, LogLevel& out);

class Log {
 public:
  static void begin(Print& out);
  static void setLevel(LogLevel level);
  static LogLevel level();
  static void write(LogLevel level, const char* tag, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
  // Copies the buffered history, oldest line first.
  static void history(String& out);
};

}  // namespace sc

#define SC_LOGD(tag, ...) ::sc::Log::write(::sc::LogLevel::Debug, tag, __VA_ARGS__)
#define SC_LOGI(tag, ...) ::sc::Log::write(::sc::LogLevel::Info, tag, __VA_ARGS__)
#define SC_LOGW(tag, ...) ::sc::Log::write(::sc::LogLevel::Warn, tag, __VA_ARGS__)
#define SC_LOGE(tag, ...) ::sc::Log::write(::sc::LogLevel::Error, tag, __VA_ARGS__)
