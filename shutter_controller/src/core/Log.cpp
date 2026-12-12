#include "Log.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdarg.h>

namespace sc {
namespace {

constexpr size_t kHistorySize = 6144;
constexpr size_t kLineMax = 256;

Print* gOut = nullptr;
LogLevel gLevel = LogLevel::Info;
char gHistory[kHistorySize];
size_t gHead = 0;      // next write position
bool gWrapped = false;  // the buffer has been filled at least once

SemaphoreHandle_t mutex() {
  static StaticSemaphore_t storage;
  static SemaphoreHandle_t handle = xSemaphoreCreateMutexStatic(&storage);
  return handle;
}

void appendHistory(const char* s, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    gHistory[gHead++] = s[i];
    if (gHead == kHistorySize) {
      gHead = 0;
      gWrapped = true;
    }
  }
}

char levelChar(LogLevel l) {
  switch (l) {
    case LogLevel::Debug: return 'D';
    case LogLevel::Info: return 'I';
    case LogLevel::Warn: return 'W';
    case LogLevel::Error: return 'E';
  }
  return '?';
}

}  // namespace

void Log::begin(Print& out) {
  xSemaphoreTake(mutex(), portMAX_DELAY);
  gOut = &out;
  xSemaphoreGive(mutex());
}

void Log::setLevel(LogLevel level) { gLevel = level; }
LogLevel Log::level() { return gLevel; }

void Log::write(LogLevel level, const char* tag, const char* fmt, ...) {
  if (level < gLevel) return;

  char line[kLineMax];
  const uint32_t ms = millis();
  int n = snprintf(line, sizeof(line), "[%6lu.%03lu] %c %-6s ", static_cast<unsigned long>(ms / 1000),
                   static_cast<unsigned long>(ms % 1000), levelChar(level), tag);
  if (n < 0) return;
  size_t len = static_cast<size_t>(n);
  va_list args;
  va_start(args, fmt);
  int m = vsnprintf(line + len, sizeof(line) - len - 1, fmt, args);  // keep room for '\n'
  va_end(args);
  if (m > 0) len += static_cast<size_t>(m);
  if (len > sizeof(line) - 2) len = sizeof(line) - 2;
  line[len++] = '\n';
  line[len] = '\0';

  xSemaphoreTake(mutex(), portMAX_DELAY);
  if (gOut) gOut->write(reinterpret_cast<const uint8_t*>(line), len);
  appendHistory(line, len);
  xSemaphoreGive(mutex());
}

void Log::history(String& out) {
  xSemaphoreTake(mutex(), portMAX_DELAY);
  out = "";
  if (!gWrapped) {
    out.concat(gHistory, gHead);
  } else {
    // Skip the (probably cut) first line of the oldest part.
    size_t start = gHead;
    while (start < kHistorySize && gHistory[start] != '\n') ++start;
    if (start < kHistorySize) out.concat(gHistory + start + 1, kHistorySize - start - 1);
    out.concat(gHistory, gHead);
  }
  xSemaphoreGive(mutex());
}

}  // namespace sc
