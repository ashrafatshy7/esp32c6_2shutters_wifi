// Host test for the A-OK protocol codec and decoder (no hardware needed).
//   ./test/run_tests.sh
// Checks: all codes captured in the project README, encode -> decode round trips
// with timing jitter, interference glitches, a corrupted frame, the vote+repair
// path and press/release separation.

#include <stdio.h>
#include <stdlib.h>

#include <random>
#include <vector>

#include "../src/core/Hex.h"
#include "../src/rf/AokProtocol.h"

using namespace sc;
using namespace sc::aok;

static int gFailures = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
      ++gFailures;                                                     \
    }                                                                  \
  } while (0)

static const Timing kTiming = {0xA3, 5200, 530, 270, 565, 565, 5030};

static DecoderParams params() {
  DecoderParams p{};
  p.timing = kTiming;
  p.glitchUs = 100;
  p.pressEndMs = 700;
  p.maxMisses = 16;
  p.alignBits = 8;
  p.maxRepairBits = 10;
  return p;
}

struct Pulse {
  bool high;
  uint32_t us;
};

// Simulates the receiver: one press = `frames` frames of `code`, with jitter.
static void appendFrames(std::vector<Pulse>& out, uint64_t code, int frames, std::mt19937& rng, int jitterUs) {
  uint16_t buf[kPulsesPerFrame];
  std::uniform_int_distribution<int> j(-jitterUs, jitterUs);
  for (int f = 0; f < frames; ++f) {
    const size_t n = encodePulses(code, kTiming, buf, kPulsesPerFrame);
    for (size_t i = 0; i < n; ++i) out.push_back({(i % 2) == 0, static_cast<uint32_t>(buf[i] + j(rng))});
  }
}

static std::vector<PressCode> run(const std::vector<Pulse>& pulses, uint32_t quietAfterMs = 1000) {
  Decoder d;
  d.configure(params());
  std::vector<PressCode> codes;
  uint64_t us = 0;
  PressCode pc;
  for (const Pulse& p : pulses) {
    us += p.us;
    d.feed(p.high, p.us, static_cast<uint32_t>(us / 1000));
    while (d.pop(pc)) codes.push_back(pc);
  }
  // Long LOW to close the last frame, then let the press end.
  us += 20000;
  d.feed(false, 20000, static_cast<uint32_t>(us / 1000));
  d.poll(static_cast<uint32_t>(us / 1000) + quietAfterMs);
  while (d.pop(pc)) codes.push_back(pc);
  return codes;
}

static uint64_t hex(const char* s) {
  uint64_t v = 0;
  if (!parseHex(s, v, 16)) {
    printf("bad hex %s\n", s);
    exit(2);
  }
  return v;
}

static void testReadmeCodes() {
  printf("README codes: checksum and build()\n");
  struct Row {
    uint32_t id;
    uint8_t cmd;
    const char* expect;
  } rows[] = {
      {0xA31000, 0x43, "A3A31000010043F7"}, {0xA31000, 0xC3, "A3A310000100C377"},
      {0xA31000, 0x23, "A3A31000010023D7"}, {0xA31000, 0x5A, "A3A3100001005A0E"},
      {0xA31000, 0x0B, "A3A3100001000BBF"}, {0xA31000, 0x8B, "A3A3100001008B3F"},
      {0x530E00, 0x0B, "A3530E0001000B6D"}, {0x530E00, 0x8B, "A3530E0001008BED"},
      {0x530E00, 0x23, "A3530E0001002385"}, {0x530E00, 0x5A, "A3530E0001005ABC"},
      {0x530E00, 0x43, "A3530E00010043A5"}, {0x530E00, 0xC3, "A3530E000100C325"},
  };
  for (const Row& r : rows) {
    const uint64_t built = build(0xA3, r.id, 0x0100, r.cmd);
    CHECK(built == hex(r.expect));
    CHECK(checksumOk(hex(r.expect)));
    CHECK(remoteIdOf(built) == r.id);
    CHECK(channelOf(built) == 0x0100);
    CHECK(commandOf(built) == r.cmd);
  }
  char buf[17];
  toHex(hex("A3A31000010043F7"), 16, buf);
  CHECK(std::string(buf) == "A3A31000010043F7");
}

static void testRoundTrip() {
  printf("Round trip with +-60 us jitter\n");
  std::mt19937 rng(1);
  const uint64_t code = hex("A3A31000010043F7");
  std::vector<Pulse> p;
  appendFrames(p, code, 6, rng, 60);
  auto codes = run(p);
  CHECK(codes.size() == 1);
  if (!codes.empty()) {
    CHECK(codes[0].code == code);
    CHECK(!codes[0].repaired);
  }
}

static void testGlitches() {
  printf("Interference spikes (40 us) inside pulses\n");
  std::mt19937 rng(2);
  const uint64_t code = hex("A3530E0001002385");
  std::vector<Pulse> clean, noisy;
  appendFrames(clean, code, 6, rng, 40);
  for (size_t i = 0; i < clean.size(); ++i) {
    if (i % 37 == 5 && clean[i].us > 200) {  // split the pulse with a 40 us spike of the other level
      const uint32_t a = clean[i].us / 2;
      noisy.push_back({clean[i].high, a});
      noisy.push_back({!clean[i].high, 40});
      noisy.push_back({clean[i].high, clean[i].us - a - 40});
    } else {
      noisy.push_back(clean[i]);
    }
  }
  auto codes = run(noisy);
  CHECK(codes.size() == 1);
  if (!codes.empty()) CHECK(codes[0].code == code);
}

static void testPressThenRelease() {
  printf("Press code then release code\n");
  std::mt19937 rng(3);
  const uint64_t press = hex("A3A31000010043F7");
  const uint64_t release = hex("A3A310000100C377");
  std::vector<Pulse> p;
  appendFrames(p, press, 6, rng, 50);
  p.push_back({false, 30000});  // a short pause (still the same key press)
  appendFrames(p, release, 6, rng, 50);
  auto codes = run(p);
  CHECK(codes.size() == 2);
  if (codes.size() == 2) {
    CHECK(codes[0].code == press);
    CHECK(codes[1].code == release);
  }
}

static void testRepair() {
  printf("Vote + repair: every frame has one flipped bit (none passes the checksum)\n");
  const uint64_t code = hex("A3A3100001000BBF");
  Decoder d;
  d.configure(params());
  uint16_t buf[kPulsesPerFrame];
  uint64_t us = 0;
  const int flips[] = {12, 30, 47, 12, 55};
  for (int f = 0; f < 5; ++f) {
    const uint64_t bad = code ^ (1ULL << flips[f]);
    CHECK(!checksumOk(bad));
    const size_t n = encodePulses(bad, kTiming, buf, kPulsesPerFrame);
    for (size_t i = 0; i < n; ++i) {
      us += buf[i];
      d.feed((i % 2) == 0, buf[i], static_cast<uint32_t>(us / 1000));
    }
  }
  d.feed(false, 20000, static_cast<uint32_t>(us / 1000 + 20));
  PressCode pc;
  CHECK(!d.pop(pc));  // nothing verified yet
  d.poll(static_cast<uint32_t>(us / 1000) + 2000);
  CHECK(d.pop(pc));
  CHECK(pc.code == code);
  CHECK(pc.repaired);
}

static void testNoise() {
  printf("Random noise produces no code\n");
  std::mt19937 rng(4);
  std::uniform_int_distribution<int> len(60, 3000);
  std::vector<Pulse> p;
  bool high = true;
  for (int i = 0; i < 200000; ++i) {
    p.push_back({high, static_cast<uint32_t>(len(rng))});
    high = !high;
  }
  auto codes = run(p);
  CHECK(codes.empty());
}

static void testHex() {
  printf("Hex parser\n");
  uint64_t v;
  CHECK(parseHex("0x43", v, 2) && v == 0x43);
  CHECK(parseHex("a3 10 00", v, 6) && v == 0xA31000);
  CHECK(!parseHex("123", v, 2));
  CHECK(!parseHex("", v, 2));
  CHECK(!parseHex("zz", v, 2));
}

int main() {
  testReadmeCodes();
  testHex();
  testRoundTrip();
  testGlitches();
  testPressThenRelease();
  testRepair();
  testNoise();
  if (gFailures) {
    printf("\n%d check(s) FAILED\n", gFailures);
    return 1;
  }
  printf("\nAll tests passed\n");
  return 0;
}
