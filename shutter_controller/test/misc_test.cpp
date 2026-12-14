// Host test: LED patterns and the paired-app registry (with the in-memory NVS shim).

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../src/core/Log.h"
#include "../src/identity/ClientRegistry.h"
#include "../src/ui/LedPattern.h"
#include "Arduino.h"
#include "Preferences.h"

using namespace sc;

namespace sc {
void Log::begin(Print&) {}
void Log::setLevel(LogLevel) {}
LogLevel Log::level() { return LogLevel::Debug; }
void Log::write(LogLevel, const char*, const char*, ...) {}
void Log::history(String& out) { out = ""; }
}  // namespace sc

static int gFailures = 0;
#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++gFailures;                                             \
    }                                                          \
  } while (0)

static int litTransitions(LedMode m, uint32_t fromMs, uint32_t toMs) {
  int n = 0;
  bool prev = ledColorAt(m, fromMs).lit();
  for (uint32_t t = fromMs + 1; t < toMs; ++t) {
    const bool cur = ledColorAt(m, t).lit();
    n += cur && !prev;
    prev = cur;
  }
  return n;
}

static void testLed() {
  printf("LED patterns\n");
  CHECK(!ledColorAt(LedMode::Off, 0).lit() && !ledColorAt(LedMode::Off, 12345).lit());
  // Success: steady green.
  for (uint32_t t = 0; t < 3000; t += 100) {
    const Rgb c = ledColorAt(LedMode::Success, t);
    CHECK(c.g > 0 && c.r == 0 && c.b == 0);
  }
  // Fast blinks for EZ ready / EZ mode, slow for AP mode.
  CHECK(litTransitions(LedMode::SmartConfigReady, 0, 2000) >= 8);
  CHECK(litTransitions(LedMode::SmartConfig, 0, 2000) >= 7);
  const int ap = litTransitions(LedMode::SoftAp, 0, 4000);
  CHECK(ap >= 3 && ap <= 5);
  // Connecting: double blink per second.
  CHECK(litTransitions(LedMode::Connecting, 500, 1500) == 2);
  // Error after connection failure: three flashes per cycle.
  CHECK(litTransitions(LedMode::ConnectionError, 1000, 3000) == 3);  // window starts while off
  // EZ and AP use different colours.
  bool sawCyan = false, sawBlue = false;
  for (uint32_t t = 0; t < 2000; t += 10) {
    const Rgb s = ledColorAt(LedMode::SmartConfig, t), a = ledColorAt(LedMode::SoftAp, t);
    sawCyan |= s.g > 0 && s.b > 0 && s.r == 0;
    sawBlue |= a.b > 0 && a.g == 0 && a.r == 0;
  }
  CHECK(sawCyan && sawBlue);
  // Patterns repeat (no drift after a long time).
  CHECK(ledColorAt(LedMode::SoftAp, 250) == ledColorAt(LedMode::SoftAp, 250 + 1000 * 3600));
}

static void testRegistry() {
  printf("Paired app registry\n");
  uint8_t key[32];
  for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(i);
  {
    ClientRegistry r;
    CHECK(r.load() && r.count() == 0);
    CHECK(r.put("00112233445566778899aabbccddeeff", "Phone", key));
    CHECK(r.count() == 1 && r.find("00112233445566778899AABBCCDDEEFF"));  // ids are case-insensitive
    key[0] = 99;
    CHECK(r.put("00112233445566778899aabbccddeeff", "Phone 2", key));  // same id replaces
    CHECK(r.count() == 1 && r.find("00112233445566778899aabbccddeeff")->key[0] == 99);
    CHECK(!strcmp(r.find("00112233445566778899aabbccddeeff")->name, "Phone 2"));
  }
  {
    ClientRegistry r;  // survives a restart
    CHECK(r.load() && r.count() == 1 && r.find("00112233445566778899aabbccddeeff")->key[0] == 99);
    char id[33];
    for (int i = 0; i < 9; ++i) {  // one more than fits: the oldest is dropped
      snprintf(id, sizeof(id), "aaaaaaaaaaaaaaaa%016d", i);
      CHECK(r.put(id, "x", key));
    }
    CHECK(r.count() == ClientRegistry::kMaxClients);
    CHECK(!r.find("00112233445566778899aabbccddeeff"));
    CHECK(r.find("aaaaaaaaaaaaaaaa0000000000000008"));
    CHECK(r.remove("aaaaaaaaaaaaaaaa0000000000000008") && !r.remove("aaaaaaaaaaaaaaaa0000000000000008"));
    CHECK(r.count() == ClientRegistry::kMaxClients - 1);
    r.clear();
    CHECK(r.count() == 0);
  }
  {
    ClientRegistry r;
    CHECK(r.load() && r.count() == 0);
    // Corrupt blob: ignored, not crashed on.
    Preferences p;
    p.begin("sc_clients");
    const uint8_t junk[7] = {9, 9, 9, 9, 9, 9, 9};
    p.putBytes("list", junk, sizeof(junk));
    p.end();
    r.load();
    CHECK(r.count() == 0);
  }
}

int main() {
  testLed();
  testRegistry();
  if (gFailures) {
    printf("%d check(s) failed\n", gFailures);
    return 1;
  }
  printf("All LED / registry tests passed\n");
  return 0;
}
