/*
 * RF frequency test for ESP32-C6
 * ------------------------------
 * Purpose: find out whether the existing shutter remote transmits on
 * 433 MHz or 315 MHz, and whether it sends a FIXED code (can be learned)
 * or a ROLLING code.
 *
 * Both receivers (433 MHz and 315 MHz) are connected at the same time.
 * The sketch watches both and reports which one hears the remote.
 *
 * How it detects a real signal:
 *   These cheap receivers output random noise when nothing transmits.
 *   A remote, however, repeats the SAME frame several times per key press.
 *   The sketch splits the pulse stream into frames at long LOW gaps and
 *   reports a signal only when identical frames repeat. Noise does not.
 *
 * Board : ESP32-C6 (Arduino core esp32 3.x), Tools > Board > "ESP32C6 Dev Module"
 * Serial: 115200 baud
 *
 * Wiring (see README.md):
 *   433 MHz receiver DATA -> GPIO 2
 *   315 MHz receiver DATA -> GPIO 3
 *
 * Serial commands (type in Serial Monitor and press Enter):
 *   s  print receiver status (edges/sec)   r  toggle raw pulse dump
 *   q  toggle the 10 s status line         h  help
 *   p  toggle pulse view: print every frame each receiver outputs (diagnostics)
 *   t  self-test: send a known code through the 433 MHz transmitter (DATA -> GPIO 4)
 */

#include <Arduino.h>
#include "soc/gpio_reg.h"

// ---------------- Pins ----------------
constexpr uint8_t PIN_RX_433 = 2;
constexpr uint8_t PIN_RX_315 = 3;
constexpr uint8_t PIN_TX_433 = 4;   // transmitter DATA (self-test and sending the remote's codes)

// ---------------- Your remotes (captured with this sketch) ----------------
// Frame: start HIGH ~5.2 ms, LOW ~530 us, 64 bits, one closing HIGH, then ~5 ms LOW.
// Bytes: A3 | remote ID (3 bytes) | channel (2 bytes) | command | checksum (sum of bytes 1-6)
struct RemoteDef {
  const char* name;
  uint8_t id[3];
  uint8_t channel[2];
};
constexpr RemoteDef REMOTE1 = {"remote 1", {0xA3, 0x10, 0x00}, {0x01, 0x00}};
constexpr RemoteDef REMOTE2 = {"remote 2", {0x53, 0x0E, 0x00}, {0x01, 0x00}};
constexpr uint16_t RC_START_US   = 5200;  // start pulse HIGH
constexpr uint16_t RC_GAP_US     = 530;   // LOW after the start pulse
constexpr uint16_t RC_SHORT_US   = 270;
constexpr uint16_t RC_LONG_US    = 565;
constexpr uint16_t RC_SILENCE_US = 5030;  // LOW between frames
constexpr uint8_t  RC_REPEATS    = 8;     // frames per code (the remote sends ~6)

// ---------------- Self-test code (EV1527 style, like rc-switch protocol 1) ----------------
constexpr uint16_t TX_T_US     = 350;       // base pulse length
constexpr uint32_t TX_CODE     = 0xC0FFEE;  // 24-bit test code
constexpr uint8_t  TX_BITS     = 24;
constexpr uint8_t  TX_REPEATS  = 20;        // about 0.9 s of transmission

// ---------------- Tuning ----------------
constexpr uint16_t RING_SIZE       = 4096;  // must be a power of 2
constexpr uint16_t MAX_FRAME       = 300;   // max pulses in one frame
constexpr uint16_t MIN_FRAME_EDGES = 16;    // shorter frames are treated as noise
constexpr uint16_t GAP_MIN_US      = 2500;  // LOW longer than this ends a frame
constexpr uint16_t GLITCH_US       = 100;   // shorter pulses are interference spikes: merged away
constexpr uint8_t  HISTORY         = 4;     // recent frames kept for repeat matching
constexpr uint32_t BURST_END_MS    = 300;   // quiet time that ends a key press
constexpr uint32_t STATUS_EVERY_MS = 10000;

// ---------------- Long-code decoder (start pulse + 64 bits, A-OK style remotes) ----------------
constexpr uint8_t  LC_BITS      = 64;    // bits after the start pulse
constexpr uint16_t LC_HDR_MIN   = 3000;  // start pulse: HIGH between these lengths (us)
constexpr uint16_t LC_HDR_MAX   = 9000;
constexpr uint16_t LC_BIT_MIN   = 550;   // one bit = HIGH + LOW, total length range (us)
constexpr uint16_t LC_BIT_MAX   = 1300;
constexpr uint32_t LC_END_MS    = 700;   // quiet time that ends a press (frames can drop out for a while)
constexpr uint8_t  LC_ALIGN_MAX = 8;     // a frame differing in more bits is ignored (misaligned)

// ---------------- Per-receiver state ----------------
struct Channel {
  const char* name;
  uint8_t pin;
  uint8_t ledR, ledG, ledB;

  // ISR ring buffer: bit15 = level that just ended (1 = HIGH), bits 0..14 = duration in us
  volatile uint16_t ring[RING_SIZE];
  volatile uint16_t head;
  volatile uint16_t tail;
  volatile uint32_t lastEdgeUs;
  volatile uint32_t edgeCount;
  volatile uint32_t overflows;

  // Frame being assembled
  uint16_t cur[MAX_FRAME];
  uint16_t curLen;
  bool curValid;
  bool curStartHigh;
  bool mergeNext;      // a glitch was dropped: merge the next pulse into the previous one
  uint32_t glitchUs;   // length of the dropped glitch

  // Recent valid frames (for repeat detection)
  uint16_t hist[HISTORY][MAX_FRAME];
  uint16_t histLen[HISTORY];
  uint8_t histNext;

  // Current key press (burst)
  bool inBurst;
  uint16_t burstFrames;
  uint32_t burstLastMs;
  uint16_t best[MAX_FRAME];
  uint16_t bestLen;
  uint16_t bestGap;

  // Previous decoded code (fixed vs rolling hint)
  bool hasLast;
  uint16_t lastBits;
  uint8_t lastData[32];

  uint32_t detections;

  // Long-code decoder: votes per bit over all frames of one key press
  uint8_t lcFrames;
  uint8_t lcOnes[LC_BITS];
  uint64_t lcFirst;
  uint32_t lcLastMs;
  uint8_t lcTotal;      // frames decoded in this press (voted or not)
  uint8_t lcGood;       // frames that passed the A-OK checksum
  uint64_t lcGoodCode;
  bool lcHasPrev;
  uint64_t lcPrev;
};

// Result of decoding one frame (defined here, before any function, so the
// Arduino IDE auto-generated prototypes can see it)
struct Decoded {
  bool ok;
  uint16_t bits;
  uint8_t data[32];  // up to 256 bits, MSB first
  uint16_t shortH, longH;
};

Channel ch433 = {"433 MHz", PIN_RX_433, 0, 0, 40};
Channel ch315 = {"315 MHz", PIN_RX_315, 0, 40, 0};
Channel* channels[] = {&ch433, &ch315};

bool rawDump = false;
bool pulseMode = false;
bool statusLine = true;
uint32_t lastStatusMs = 0;
uint32_t ledOffMs = 0;

// ---------------- ISR ----------------
// Reads the GPIO input register directly so the ISR does not call flash code.
void IRAM_ATTR onEdge(void* arg) {
  Channel* ch = static_cast<Channel*>(arg);
  uint32_t now = micros();
  uint32_t d = now - ch->lastEdgeUs;
  ch->lastEdgeUs = now;
  ch->edgeCount = ch->edgeCount + 1;
  if (d > 0x7FFF) d = 0x7FFF;

  bool levelNow = (REG_READ(GPIO_IN_REG) >> ch->pin) & 1;
  uint16_t entry = (uint16_t)d | (levelNow ? 0 : 0x8000);  // the level that just ENDED

  uint16_t h = ch->head;
  uint16_t next = (h + 1) & (RING_SIZE - 1);
  if (next == ch->tail) {
    ch->overflows = ch->overflows + 1;
    return;
  }
  ch->ring[h] = entry;
  ch->head = next;
}

// ---------------- Helpers ----------------
static bool durMatch(uint16_t a, uint16_t b) {
  uint16_t hi = a > b ? a : b;
  uint16_t diff = a > b ? a - b : b - a;
  return diff <= 120 + hi / 4;
}

static bool framesMatch(const uint16_t* a, uint16_t na, const uint16_t* b, uint16_t nb) {
  if (na != nb || na == 0) return false;
  for (uint16_t i = 0; i < na; i++) {
    if (!durMatch(a[i], b[i])) return false;
  }
  return true;
}

// ---------------- Decoder ----------------
// Decodes PWM-style OOK (EV1527, PT2262, HT12, rc-switch protocols, KeeLoq data part):
// each bit = HIGH pulse + LOW pulse, one short and one long.

static Decoded decodeFrame(const uint16_t* f, uint16_t n) {
  Decoded r = {};
  uint16_t pairs = n / 2;  // a trailing odd pulse is the sync HIGH, ignore it
  if (pairs < 8) return r;

  uint16_t minH = 0xFFFF, maxH = 0, minL = 0xFFFF, maxL = 0;
  for (uint16_t i = 0; i < pairs; i++) {
    uint16_t h = f[2 * i], l = f[2 * i + 1];
    if (h < minH) minH = h;
    if (h > maxH) maxH = h;
    if (l < minL) minL = l;
    if (l > maxL) maxL = l;
  }
  // Both HIGH and LOW pulses must come in two clearly different lengths
  if (maxH * 10 < minH * 14 || maxL * 10 < minL * 14) return r;

  uint16_t thrH = (minH + maxH) / 2;
  uint16_t thrL = (minL + maxL) / 2;
  uint32_t sumS = 0, cntS = 0, sumL = 0, cntL = 0;

  for (uint16_t i = 0; i < pairs && i < 256; i++) {
    bool hShort = f[2 * i] < thrH;
    bool lShort = f[2 * i + 1] < thrL;
    uint8_t bit;
    if (hShort && !lShort) bit = 0;
    else if (!hShort && lShort) bit = 1;
    else return r;  // not a short/long pair -> unknown encoding

    if (hShort) { sumS += f[2 * i]; cntS++; } else { sumL += f[2 * i]; cntL++; }
    if (bit) r.data[i / 8] |= (0x80 >> (i % 8));
    r.bits++;
  }
  r.shortH = cntS ? sumS / cntS : 0;
  r.longH = cntL ? sumL / cntL : 0;
  r.ok = true;
  return r;
}

static void printHex(const uint8_t* data, uint16_t bits) {
  // Print the bits as hex, right-aligned to whole nibbles
  uint16_t nibbles = (bits + 3) / 4;
  uint16_t pad = nibbles * 4 - bits;
  for (uint16_t n = 0; n < nibbles; n++) {
    uint8_t v = 0;
    for (uint8_t k = 0; k < 4; k++) {
      int32_t bitIndex = (int32_t)(n * 4 + k) - pad;
      v <<= 1;
      if (bitIndex >= 0 && (data[bitIndex / 8] & (0x80 >> (bitIndex % 8)))) v |= 1;
    }
    Serial.print(v, HEX);
  }
}

static void printBinary(const uint8_t* data, uint16_t bits) {
  for (uint16_t i = 0; i < bits; i++) {
    Serial.print((data[i / 8] & (0x80 >> (i % 8))) ? '1' : '0');
    if (i % 8 == 7 && i + 1 < bits) Serial.print(' ');
  }
}

static void printRaw(const uint16_t* f, uint16_t n, uint16_t gap) {
  Serial.print(F("  Raw (us, +HIGH -LOW): "));
  for (uint16_t i = 0; i < n; i++) {
    Serial.print((i % 2 == 0) ? '+' : '-');
    Serial.print(f[i]);
    Serial.print(' ');
    if (i % 16 == 15) Serial.print(F("\n                        "));
  }
  Serial.print('-');
  Serial.println(gap);
}

static void setLed(uint8_t r, uint8_t g, uint8_t b) {
#ifdef RGB_BUILTIN
  rgbLedWrite(RGB_BUILTIN, r, g, b);
#endif
}

// ---------------- Reporting ----------------
static void reportBurst(Channel& ch) {
  ch.detections++;
  setLed(ch.ledR, ch.ledG, ch.ledB);
  ledOffMs = millis() + 400;

  Serial.println();
  Serial.println(F("=================================================="));
  Serial.printf(">>> SIGNAL on %s receiver  (%u identical frames)\n", ch.name, ch.burstFrames);
  Serial.printf("    Frame: %u pulses, gap after frame %u us\n", ch.bestLen, ch.bestGap);

  Decoded d = decodeFrame(ch.best, ch.bestLen);
  if (d.ok) {
    Serial.printf("    Decoded: %u bits  code = 0x", d.bits);
    printHex(d.data, d.bits);
    Serial.println();
    Serial.print(F("    Bits   : "));
    printBinary(d.data, d.bits);
    Serial.println();
    Serial.printf("    Pulse  : short ~%u us, long ~%u us\n", d.shortH, d.longH);

    if (ch.hasLast) {
      bool same = (ch.lastBits == d.bits) && memcmp(ch.lastData, d.data, (d.bits + 7) / 8) == 0;
      if (same) {
        Serial.println(F("    Same code as the previous press -> FIXED code (good, can be learned)"));
      } else if (ch.lastBits == d.bits) {
        Serial.println(F("    Code differs from the previous press."));
        Serial.println(F("    If you pressed the SAME button both times -> ROLLING code"));
        Serial.println(F("    If it was a different button -> normal, compare per button"));
      }
    }
    ch.hasLast = true;
    ch.lastBits = d.bits;
    memcpy(ch.lastData, d.data, sizeof(ch.lastData));
  } else {
    Serial.println(F("    Could not decode as a short/long pulse code."));
    Serial.println(F("    A signal is heard, but it is not a clean short/long code (raw timings below)."));
  }

  if (rawDump || !d.ok) printRaw(ch.best, ch.bestLen, ch.bestGap);
  Serial.println(F("=================================================="));
}

// ---------------- Frame processing ----------------
// ---------------- Long-code decoder ----------------
// Frame layout (A-OK style shutter remotes): start pulse (HIGH 3-9 ms), a LOW,
// then 64 bits of ~820 us each. Bit 1 = long HIGH + short LOW, bit 0 = short HIGH + long LOW.
// The decoder works on time slots rather than pulse pairs: each bit is sampled in the middle
// of its slot, and the slot start re-syncs on the nearest rising edge. A lost or extra pulse
// then only damages one bit instead of shifting all the following ones.
// LC-DECODER-BEGIN (pure C++, also compiled by the host test)
static bool decodeSlots(const uint16_t* f, uint16_t n, bool startHigh,
                        uint64_t& code, uint8_t& misses) {
  static uint32_t t[MAX_FRAME + 1];   // start time of each pulse
  t[0] = 0;
  for (uint16_t k = 0; k < n; k++) t[k + 1] = t[k] + f[k];
  const uint32_t end = t[n];
  auto isHigh = [&](uint16_t k) { return ((k % 2) == 0) == startHigh; };

  // 1. find the start pulse
  uint16_t hi = startHigh ? 0 : 1;
  while (hi < n && !(f[hi] >= LC_HDR_MIN && f[hi] <= LC_HDR_MAX)) hi += 2;
  if (hi + 2 >= n) return false;
  uint16_t first = hi + 2;                       // first data HIGH (a rising edge)
  if (t[first] - t[hi + 1] > 1500) return false; // LOW after the start pulse too long

  // 2. bit period: average distance between rising edges that look like one bit
  uint32_t sum = 0, cnt = 0;
  for (uint16_t k = first; k + 2 < n; k += 2) {
    uint32_t dt = t[k + 2] - t[k];
    if (dt >= LC_BIT_MIN && dt <= LC_BIT_MAX) { sum += dt; cnt++; }
  }
  if (cnt < 16) return false;
  const uint32_t P = sum / cnt;
  const uint32_t win = P * 4 / 10;               // re-sync window +-40 %

  // 3. sample each slot in its middle
  uint32_t s = t[first];
  uint16_t idx = first;     // pulse containing the sample time
  uint16_t rise = first;    // last rising edge used
  code = 0;
  misses = 0;
  for (uint8_t b = 0; b < LC_BITS; b++) {
    uint32_t x = s + P / 2;
    bool level = false;                            // past the end = LOW (the gap)
    if (x < end) {
      while (idx + 1 < n && t[idx + 1] <= x) idx++;
      level = isHigh(idx);
    }
    code = (code << 1) | (level ? 1 : 0);

    // next slot: the rising edge closest to s + P, else free-run
    uint32_t want = s + P, bestD = win + 1, bestT = 0;
    for (uint16_t k = rise + 2; k < n; k += 2) {
      if (t[k] + win < want) continue;
      if (t[k] > want + win) break;
      uint32_t dd = t[k] > want ? t[k] - want : want - t[k];
      if (dd < bestD) { bestD = dd; bestT = t[k]; rise = k; }
    }
    if (bestD <= win) s = bestT;
    else { s = want; misses++; }
  }
  return true;
}

// A-OK checksum: byte 7 = sum of bytes 1..6 (byte 0 is the fixed start byte 0xA3)
static bool aokChecksumOk(uint64_t code) {
  uint8_t sum = 0;
  for (uint8_t B = 1; B <= 6; B++) sum += (uint8_t)(code >> (8 * (7 - B)));
  return sum == (uint8_t)code;
}
// Majority vote over the frames of one press. Bits where frames disagree and the vote is
// unclear are then tried both ways: the combination that passes the checksum wins
// (fewest changes from the majority first). Returns true if the result passes the checksum.
static bool voteAndRepair(uint8_t frames, const uint8_t* ones, uint64_t& code, uint8_t& unsure) {
  uint8_t pos[LC_BITS];
  uint8_t np = 0;
  code = 0;
  unsure = 0;
  if (frames == 0) return false;
  for (uint8_t b = 0; b < LC_BITS; b++) {
    uint8_t o = ones[b], z = frames - o;
    code = (code << 1) | (o > z ? 1 : 0);
    if (o && z) {
      unsure++;
      if (b >= 8) pos[np++] = b;   // byte 0 is not covered by the checksum
    }
  }
  if (aokChecksumOk(code)) return true;
  if (np == 0 || np > 10) return false;
  for (uint8_t flips = 1; flips <= np; flips++) {
    for (uint32_t m = 1; m < (1UL << np); m++) {
      if ((uint8_t)__builtin_popcount(m) != flips) continue;
      uint64_t c = code;
      for (uint8_t i = 0; i < np; i++)
        if (m & (1UL << i)) c ^= 1ULL << (LC_BITS - 1 - pos[i]);
      if (aokChecksumOk(c)) { code = c; return true; }
    }
  }
  return false;
}
// LC-DECODER-END

static void reportLongCode(Channel& ch);

static void tryLongCode(Channel& ch) {
  uint64_t code;
  uint8_t misses;
  if (!decodeSlots(ch.cur, ch.curLen, ch.curStartHigh, code, misses)) return;
  if (misses > 16) return;
  if (ch.lcTotal < 255) ch.lcTotal++;

  const uint64_t M = 0x00FFFFFFFFFFFFFFULL;   // byte 0 is outside the checksum
  if (aokChecksumOk(code) && ch.lcGood && ((ch.lcGoodCode ^ code) & M) != 0)
    reportLongCode(ch);   // a different verified code: the remote switched code, report the first
  if (aokChecksumOk(code)) {
    // a verified frame: count it
    if (ch.lcGood == 0 || ((ch.lcGoodCode ^ code) & M) == 0) {
      if (ch.lcGood == 0 || (uint8_t)(code >> 56) == 0xA3) ch.lcGoodCode = code;
      if (ch.lcGood < 255) ch.lcGood++;
    }
  }
  if (ch.lcFrames == 0) {
    ch.lcFirst = code;
    memset(ch.lcOnes, 0, sizeof(ch.lcOnes));
  }
  if (__builtin_popcountll(code ^ ch.lcFirst) <= LC_ALIGN_MAX) {
    for (uint8_t b = 0; b < LC_BITS; b++)
      if ((code >> (LC_BITS - 1 - b)) & 1) ch.lcOnes[b]++;
    if (ch.lcFrames < 255) ch.lcFrames++;
  }
  ch.lcLastMs = millis();
}

static void printCode64(uint64_t v) {
  Serial.printf("%08lX%08lX", (unsigned long)(v >> 32), (unsigned long)(v & 0xFFFFFFFF));
}

static void reportLongCode(Channel& ch) {
  bool verified = ch.lcGood > 0;
  uint64_t code = 0;
  uint8_t unsure = 0;
  if (verified) {
    code = (ch.lcGoodCode & 0x00FFFFFFFFFFFFFFULL) | (0xA3ULL << 56);
  } else {
    verified = voteAndRepair(ch.lcFrames, ch.lcOnes, code, unsure);
  }

  ch.detections++;
  setLed(ch.ledR, ch.ledG, ch.ledB);
  ledOffMs = millis() + 400;

  Serial.println();
  Serial.println(F("=================================================="));
  Serial.printf(">>> REMOTE on %s receiver: start pulse + 64-bit code\n", ch.name);
  Serial.print(F("    Code    : 0x"));
  printCode64(code);
  Serial.println();
  Serial.print(F("    Bytes   :"));
  for (int8_t B = 7; B >= 0; B--) Serial.printf(" %02X", (unsigned)((code >> (8 * B)) & 0xFF));
  Serial.println();
  if (verified) {
    if (ch.lcGood)
      Serial.printf("    Checksum: OK (%u verified frame(s) of %u)\n", ch.lcGood, ch.lcTotal);
    else
      Serial.printf("    Checksum: OK after combining %u frames (%u bits disagreed)\n", ch.lcFrames, unsure);
    Serial.printf("    Fields  : remote ID %02X %02X %02X, channel %02X %02X, command %02X\n",
                  (unsigned)((code >> 48) & 0xFF), (unsigned)((code >> 40) & 0xFF),
                  (unsigned)((code >> 32) & 0xFF), (unsigned)((code >> 24) & 0xFF),
                  (unsigned)((code >> 16) & 0xFF), (unsigned)((code >> 8) & 0xFF));
  } else {
    Serial.printf("    Checksum: FAILED - code is unreliable (%u frames", ch.lcFrames);
    if (unsure) Serial.printf(", %u bits disagreed", unsure);
    Serial.println(F("). Hold the button longer or come closer."));
  }

  if (verified && ch.lcHasPrev) {
    uint64_t diff = code ^ ch.lcPrev;
    if (diff == 0) {
      Serial.println(F("    Same code as the previous press -> FIXED code (good, can be learned)"));
    } else if ((diff & 0x00FFFFFFFFFF0000ULL) == 0) {
      Serial.printf("    Same remote ID and channel as the previous code, command %02X -> %02X\n",
                    (unsigned)((ch.lcPrev >> 8) & 0xFF), (unsigned)((code >> 8) & 0xFF));
    } else {
      Serial.println(F("    Remote ID or channel differs from the previous code."));
      Serial.println(F("    Same remote and channel both times -> ROLLING code. Other remote/channel -> normal."));
    }
  }
  Serial.println(F("=================================================="));

  if (verified) {
    ch.lcHasPrev = true;
    ch.lcPrev = code;
  }
  ch.lcFrames = 0;
  ch.lcTotal = 0;
  ch.lcGood = 0;
}

static void finishFrame(Channel& ch, uint16_t gap) {
  if (ch.curLen >= 2 * LC_BITS) tryLongCode(ch);  // start pulse + 64 bits (checked before the
                                                  // generic path, which rejects long start pulses)
  if (!ch.curValid || ch.curLen < MIN_FRAME_EDGES) return;

  bool repeated = false;
  for (uint8_t i = 0; i < HISTORY; i++) {
    if (framesMatch(ch.cur, ch.curLen, ch.hist[i], ch.histLen[i])) {
      repeated = true;
      break;
    }
  }

  if (repeated) {
    if (!ch.inBurst) {
      ch.inBurst = true;
      ch.burstFrames = 1;  // the earlier copy in history
      ch.bestLen = 0;
    }
    ch.burstFrames++;
    ch.burstLastMs = millis();
    if (ch.curLen > ch.bestLen) {  // keep the longest repeating frame (the data frame)
      memcpy(ch.best, ch.cur, ch.curLen * sizeof(uint16_t));
      ch.bestLen = ch.curLen;
      ch.bestGap = gap;
    }
  }

  memcpy(ch.hist[ch.histNext], ch.cur, ch.curLen * sizeof(uint16_t));
  ch.histLen[ch.histNext] = ch.curLen;
  ch.histNext = (ch.histNext + 1) % HISTORY;
}

// Pulse view: print a frame exactly as the receiver produced it
static void printPulseFrame(Channel& ch, uint16_t gap, const char* why) {
  Serial.printf("[%s] %u pulses, %s, %s (%u us):\n  ", ch.name, ch.curLen,
                ch.curValid ? "clean" : "has glitches", why, gap);
  bool high = ch.curStartHigh;
  for (uint16_t i = 0; i < ch.curLen; i++) {
    Serial.print(high ? '+' : '-');
    Serial.print(ch.cur[i]);
    Serial.print(' ');
    high = !high;
    if (i % 16 == 15) Serial.print(F("\n  "));
  }
  Serial.println();
}

static void feed(Channel& ch, uint16_t entry) {
  bool wasHigh = entry & 0x8000;
  uint32_t d = entry & 0x7FFF;

  // Deglitch: a very short pulse inside a longer one (e.g. the 1 ms USB interference spike)
  // is removed by joining  previous + glitch + next  into one pulse.
  if (ch.mergeNext) {
    ch.mergeNext = false;
    if (ch.curLen > 0) d += ch.cur[--ch.curLen] + ch.glitchUs;
  } else if (d < GLITCH_US) {
    ch.glitchUs = d;
    ch.mergeNext = true;
    return;
  }
  if (d > 0x7FFF) d = 0x7FFF;

  if (!wasHigh && d >= GAP_MIN_US) {  // long LOW = frame boundary
    if (pulseMode && ch.curLen >= 8) printPulseFrame(ch, d, "ended by long LOW");
    finishFrame(ch, d);
    ch.curLen = 0;
    ch.curValid = true;
    return;
  }
  if (d >= GAP_MIN_US) ch.curValid = false;                    // too long HIGH
  if (ch.curLen == 0 && !wasHigh) ch.curValid = false;         // frame must start with HIGH
  if (ch.curLen == 0) ch.curStartHigh = wasHigh;
  if (ch.curLen < MAX_FRAME) ch.cur[ch.curLen++] = d;
  else ch.curValid = false;
  if (pulseMode && ch.curLen == MAX_FRAME) {  // no gaps at all: dump and start over
    printPulseFrame(ch, d, "no gap found (buffer full)");
    ch.curLen = 0;
  }
}

static void processChannel(Channel& ch) {
  // Drain the ring buffer (bounded so one noisy receiver cannot starve the other)
  for (uint16_t n = 0; n < RING_SIZE && ch.tail != ch.head; n++) {
    uint16_t t = ch.tail;
    uint16_t entry = ch.ring[t];
    ch.tail = (t + 1) & (RING_SIZE - 1);
    feed(ch, entry);
  }
  if (ch.inBurst && millis() - ch.burstLastMs > BURST_END_MS) {
    ch.inBurst = false;
    reportBurst(ch);
  }
  if (ch.lcTotal && millis() - ch.lcLastMs > LC_END_MS) reportLongCode(ch);
}

// ---------------- Status / commands ----------------
static void printStatus() {
  static uint32_t lastMs = 0;
  static uint32_t lastEdges[2] = {0, 0};
  uint32_t now = millis();
  float secs = lastMs ? (now - lastMs) / 1000.0f : now / 1000.0f;
  if (secs <= 0) secs = 1;

  Serial.print(F("[status] "));
  for (uint8_t i = 0; i < 2; i++) {
    Channel& ch = *channels[i];
    uint32_t e = ch.edgeCount;
    uint32_t rate = (uint32_t)((e - lastEdges[i]) / secs);
    lastEdges[i] = e;
    Serial.printf("%s: %lu edges/s, %lu signals", ch.name, (unsigned long)rate,
                  (unsigned long)ch.detections);
    if (ch.overflows) Serial.printf(", %lu overflows", (unsigned long)ch.overflows);
    if (rate == 0) Serial.print(F(" (NO ACTIVITY - check wiring/power)"));
    Serial.print(i == 0 ? F("  |  ") : F("\n"));
  }
  lastMs = now;
}

static void printHelp() {
  Serial.println(F("Commands: s = status, r = toggle raw dump, p = toggle pulse view, t = 433 MHz self-test, q = toggle 10 s status line, h = help"));
  Serial.println(F("Send remote codes: remote 1: 7 = UP, 8 = STOP, 9 = DOWN | remote 2: 4 = UP, 5 = STOP, 6 = DOWN"));
}

static void selfTest433();
static void sendRemoteButton(const RemoteDef& rm, const char* name, uint8_t command, uint8_t release);

static void handleSerial() {
  while (Serial.available()) {
    char c = tolower(Serial.read());  // accept T as well as t
    switch (c) {
      case 's':
      case 'i': printStatus(); break;
      case 'r':
        rawDump = !rawDump;
        Serial.printf("Raw dump %s\n", rawDump ? "ON" : "OFF");
        break;
      case 'q':
        statusLine = !statusLine;
        Serial.printf("Status line %s\n", statusLine ? "ON" : "OFF");
        break;
      case 'p':
        pulseMode = !pulseMode;
        Serial.printf("Pulse view %s\n", pulseMode ? "ON (press the remote now)" : "OFF");
        break;
      case 't': selfTest433(); break;
      case '4': sendRemoteButton(REMOTE2, "UP",   0x0B, 0x8B); break;
      case '5': sendRemoteButton(REMOTE2, "STOP", 0x23, 0x5A); break;
      case '6': sendRemoteButton(REMOTE2, "DOWN", 0x43, 0xC3); break;
      case '7': sendRemoteButton(REMOTE1, "UP",   0x43, 0xC3); break;
      case '8': sendRemoteButton(REMOTE1, "STOP", 0x23, 0x5A); break;
      case '9': sendRemoteButton(REMOTE1, "DOWN", 0x0B, 0x8B); break;
      case 'h': printHelp(); break;
      default: break;
    }
  }
}

// ---------------- Setup / loop ----------------
void setup() {
  Serial.begin(115200);
  uint32_t start = millis();
  while (!Serial && millis() - start < 2000) delay(10);  // wait for native USB serial
  delay(300);

  Serial.println();
  Serial.println(F("=== ESP32-C6 RF frequency test (433 vs 315 MHz) ==="));
  Serial.printf("433 MHz receiver DATA -> GPIO %u\n", PIN_RX_433);
  Serial.printf("315 MHz receiver DATA -> GPIO %u\n", PIN_RX_315);
  Serial.println(F("Hold the remote 1-2 m away and press one button for ~1 second."));
  printHelp();
  Serial.println();

  pinMode(PIN_TX_433, OUTPUT);
  digitalWrite(PIN_TX_433, LOW);  // transmitter off
  Serial.printf("Transmitter DATA -> GPIO %u (t = self-test, 4-9 = send remote codes)\n", PIN_TX_433);

  setLed(0, 0, 0);
  for (Channel* ch : channels) {
    pinMode(ch->pin, INPUT);
    ch->curValid = false;
    ch->lastEdgeUs = micros();
    attachInterruptArg(ch->pin, onEdge, ch, CHANGE);
  }
}

// ---------------- 433 MHz self-test ----------------
static void txPulse(bool high, uint32_t us) {
  digitalWrite(PIN_TX_433, high ? HIGH : LOW);
  delayMicroseconds(us);
}

static void selfTest433() {
  Serial.println();
  Serial.printf("[self-test] Sending code 0x%06lX (%u bits) %u times on the 433 MHz transmitter (GPIO %u)...\n",
                (unsigned long)TX_CODE, TX_BITS, TX_REPEATS, PIN_TX_433);
  uint32_t before433 = ch433.detections, before315 = ch315.detections;
  ch433.hasLast = false;  // so the result is not compared with an old press

  for (uint8_t r = 0; r < TX_REPEATS; r++) {
    for (int8_t b = TX_BITS - 1; b >= 0; b--) {
      bool one = (TX_CODE >> b) & 1;
      txPulse(true,  (one ? 3 : 1) * TX_T_US);
      txPulse(false, (one ? 1 : 3) * TX_T_US);
    }
    txPulse(true, TX_T_US);        // sync: short HIGH ...
    txPulse(false, 31 * TX_T_US);  // ... and a long LOW that ends the frame
    processChannel(ch433);         // keep the ring buffers from filling up
    processChannel(ch315);
  }
  digitalWrite(PIN_TX_433, LOW);   // transmitter off

  // Give the receiver side time to finish the burst (BURST_END_MS of quiet)
  uint32_t start = millis();
  while (millis() - start < BURST_END_MS + 700) {
    processChannel(ch433);
    processChannel(ch315);
    delay(1);
  }

  uint8_t expect[3] = {(uint8_t)(TX_CODE >> 16), (uint8_t)(TX_CODE >> 8), (uint8_t)TX_CODE};
  bool heard = ch433.detections > before433;
  bool match = heard && ch433.lastBits == TX_BITS && memcmp(ch433.lastData, expect, 3) == 0;
  Serial.println();
  if (match) {
    Serial.println(F("[self-test] PASS: the 433 MHz receiver decoded the test code correctly."));
    Serial.println(F("            Receiver, wiring and decoder work. If the remote is not seen,"));
    Serial.println(F("            it is not a 433 MHz short/long code remote."));
  } else if (heard) {
    Serial.println(F("[self-test] PARTIAL: the 433 MHz receiver heard something, but not the exact code."));
    Serial.println(F("            Move the transmitter closer / further (try 20-50 cm) and run 't' again."));
  } else {
    Serial.println(F("[self-test] FAIL: the 433 MHz receiver did not pick up the transmitter."));
    Serial.println(F("            Check: transmitter VCC=5V, GND, DATA=GPIO 4, antennas on both modules,"));
    Serial.println(F("            and the receiver VCC/GND/DATA wiring."));
  }
  if (ch315.detections > before315)
    Serial.println(F("            Note: the 315 MHz receiver also heard it (it is close by, that can happen)."));
  Serial.println();
}

// ---------------- Send the remote's codes ----------------
static uint64_t buildRemoteCode(const RemoteDef& rm, uint8_t command) {
  uint8_t b[8] = {0xA3, rm.id[0], rm.id[1], rm.id[2], rm.channel[0], rm.channel[1], command, 0};
  for (uint8_t i = 1; i <= 6; i++) b[7] += b[i];  // checksum
  uint64_t code = 0;
  for (uint8_t i = 0; i < 8; i++) code = (code << 8) | b[i];
  return code;
}

static void sendRemoteFrame(uint64_t code) {
  txPulse(true, RC_START_US);
  txPulse(false, RC_GAP_US);
  for (int8_t bit = 63; bit >= 0; bit--) {
    bool one = (code >> bit) & 1;
    txPulse(true,  one ? RC_LONG_US : RC_SHORT_US);
    txPulse(false, one ? RC_SHORT_US : RC_LONG_US);
  }
  txPulse(true, RC_LONG_US);       // closing pulse
  txPulse(false, RC_SILENCE_US);
}

// One button press as the remote does it: the button code ("pressed"), then its
// release code. Without the release code the motor treats the button as still held
// and ignores the next direction command until STOP.
static void sendRemoteButton(const RemoteDef& rm, const char* name, uint8_t command, uint8_t release) {
  uint64_t code = buildRemoteCode(rm, command);
  uint64_t code2 = buildRemoteCode(rm, release);
  Serial.printf("\n[send] %s %s: 0x%08lX%08lX x%u, then release 0x%08lX%08lX x%u on GPIO %u\n",
                rm.name, name, (unsigned long)(code >> 32), (unsigned long)code, RC_REPEATS,
                (unsigned long)(code2 >> 32), (unsigned long)code2, RC_REPEATS, PIN_TX_433);
  for (uint8_t r = 0; r < RC_REPEATS; r++) {
    sendRemoteFrame(code);
    processChannel(ch433);   // keep the receive buffers from overflowing
    processChannel(ch315);
  }
  uint32_t start = millis();
  while (millis() - start < 200) { processChannel(ch433); processChannel(ch315); delay(1); }
  for (uint8_t r = 0; r < RC_REPEATS; r++) {
    sendRemoteFrame(code2);
    processChannel(ch433);
    processChannel(ch315);
  }
  digitalWrite(PIN_TX_433, LOW);   // transmitter off
  Serial.println(F("[send] done"));
}

void loop() {
  processChannel(ch433);
  processChannel(ch315);
  handleSerial();

  uint32_t now = millis();
  if (ledOffMs && (int32_t)(now - ledOffMs) >= 0) {
    setLed(0, 0, 0);
    ledOffMs = 0;
  }
  if (statusLine && now - lastStatusMs >= STATUS_EVERY_MS) {
    lastStatusMs = now;
    printStatus();
  }
  delay(1);  // let the idle task run (keeps the watchdog happy)
}
