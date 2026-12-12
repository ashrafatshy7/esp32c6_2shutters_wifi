// Log level names (kept apart from Log.cpp so the host tests can use them).
#include <strings.h>

#include "Log.h"

namespace sc {

const char* toString(LogLevel l) {
  switch (l) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warn: return "warn";
    case LogLevel::Error: return "error";
  }
  return "info";
}

bool parseLogLevel(const char* s, LogLevel& out) {
  if (!s) return false;
  static const LogLevel kAll[] = {LogLevel::Debug, LogLevel::Info, LogLevel::Warn, LogLevel::Error};
  for (LogLevel l : kAll) {
    if (!strcasecmp(s, toString(l))) {
      out = l;
      return true;
    }
  }
  return false;
}

}  // namespace sc
