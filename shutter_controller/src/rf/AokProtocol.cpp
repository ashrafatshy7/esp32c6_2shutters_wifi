#include "AokProtocol.h"

#include <string.h>

namespace sc {
namespace aok {
namespace {

inline uint8_t popcount64(uint64_t v) { return static_cast<uint8_t>(__builtin_popcountll(v)); }
inline uint32_t absDiff(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }
constexpr uint8_t kMinBitPeriods = 16;  // bit periods needed to estimate the bit clock

}  // namespace

uint32_t Timing::frameUs() const {
  return static_cast<uint32_t>(startUs) + startGapUs + kDataBits * bitPeriodUs() + closingUs + silenceUs;
}

uint8_t checksum(uint64_t code) {
  uint8_t sum = 0;
  for (unsigned i = 1; i <= 6; ++i) sum = static_cast<uint8_t>(sum + byteAt(code, i));
  return sum;
}

bool checksumOk(uint64_t code) { return checksum(code) == byteAt(code, 7); }

uint64_t build(uint8_t startByte, uint32_t remoteId, uint16_t channel, uint8_t command) {
  const uint64_t c = (static_cast<uint64_t>(startByte) << 56) | (static_cast<uint64_t>(remoteId & 0xFFFFFF) << 32) |
                     (static_cast<uint64_t>(channel) << 16) | (static_cast<uint64_t>(command) << 8);
  return c | checksum(c);
}

size_t encodePulses(uint64_t code, const Timing& t, uint16_t* out, size_t cap) {
  if (!out || cap < kPulsesPerFrame) return 0;
  size_t n = 0;
  out[n++] = t.startUs;
  out[n++] = t.startGapUs;
  for (int b = kDataBits - 1; b >= 0; --b) {
    const bool one = (code >> b) & 1;
    out[n++] = one ? t.longUs : t.shortUs;
    out[n++] = one ? t.shortUs : t.longUs;
  }
  out[n++] = t.closingUs;
  out[n++] = t.silenceUs;
  return n;
}

bool voteAndRepair(uint8_t frames, const uint8_t ones[kDataBits], uint8_t maxUnsureBits, uint64_t& code,
                   uint8_t& unsure) {
  uint8_t pos[kDataBits];
  uint8_t np = 0;
  code = 0;
  unsure = 0;
  if (frames == 0) return false;
  for (uint8_t b = 0; b < kDataBits; ++b) {
    const uint8_t o = ones[b];
    const uint8_t z = static_cast<uint8_t>(frames - o);
    code = (code << 1) | (o > z ? 1u : 0u);
    if (o && z) {
      ++unsure;
      if (b >= 8) pos[np++] = b;  // byte 0 is not covered by the checksum
    }
  }
  if (checksumOk(code)) return true;
  if (np == 0 || np > maxUnsureBits || np > 16) return false;
  for (uint8_t flips = 1; flips <= np; ++flips) {
    for (uint32_t m = 1; m < (1UL << np); ++m) {
      if (static_cast<uint8_t>(__builtin_popcount(m)) != flips) continue;
      uint64_t c = code;
      for (uint8_t i = 0; i < np; ++i)
        if (m & (1UL << i)) c ^= 1ULL << (kDataBits - 1 - pos[i]);
      if (checksumOk(c)) {
        code = c;
        return true;
      }
    }
  }
  return false;
}

// ---------------------------------------------------------------- Decoder

void Decoder::configure(const DecoderParams& p) {
  p_ = p;
  const Timing& t = p_.timing;
  const uint32_t period = t.bitPeriodUs();
  // Acceptance windows derived from the nominal timing (cheap receivers stretch
  // and shrink pulses, so the windows are generous).
  hdrMinUs_ = static_cast<uint32_t>(t.startUs) * 55 / 100;
  hdrMaxUs_ = static_cast<uint32_t>(t.startUs) * 175 / 100;
  if (hdrMaxUs_ > kMaxPulseUs) hdrMaxUs_ = kMaxPulseUs;
  bitMinUs_ = period * 65 / 100;
  bitMaxUs_ = period * 155 / 100;
  maxStartGapUs_ = static_cast<uint32_t>(t.startGapUs) * 3;
  const uint32_t longest = t.longUs > t.startGapUs ? t.longUs : t.startGapUs;
  frameGapUs_ = t.silenceUs / 2;
  if (frameGapUs_ < 3 * longest) frameGapUs_ = 3 * longest;
  groupGapMs_ = 3 * t.frameUs() / 1000 + 1;
  if (groupGapMs_ > p_.pressEndMs) groupGapMs_ = p_.pressEndMs;
  reset();
}

void Decoder::reset() {
  curLen_ = 0;
  mergeNext_ = false;
  inPress_ = false;
  hasEmitted_ = false;
  group_ = Group{};
}

void Decoder::feed(bool levelWasHigh, uint32_t d, uint32_t nowMs) {
  // Deglitch: join  previous + glitch + this  into one pulse.
  if (mergeNext_) {
    mergeNext_ = false;
    if (curLen_ > 0) d += cur_[--curLen_] + glitchUs_;
  } else if (d < p_.glitchUs) {
    glitchUs_ = d;
    mergeNext_ = true;
    return;
  }
  if (d > kMaxPulseUs) d = kMaxPulseUs;

  if (!levelWasHigh && d >= frameGapUs_) {  // long LOW: frame boundary
    finishFrame(nowMs);
    curLen_ = 0;
    return;
  }
  if (curLen_ == 0) curStartHigh_ = levelWasHigh;
  if (curLen_ < kMaxFramePulses) {
    cur_[curLen_++] = static_cast<uint16_t>(d);
  } else {
    curLen_ = 0;  // no gap for far too long: noise, start over
  }
}

void Decoder::finishFrame(uint32_t nowMs) {
  if (curLen_ < 2 * kDataBits) return;
  uint64_t code;
  uint8_t misses;
  if (!decodeSlots(code, misses) || misses > p_.maxMisses) return;
  onFrame(code, nowMs);
}

bool Decoder::decodeSlots(uint64_t& code, uint8_t& misses) {
  const uint16_t* f = cur_;
  const uint16_t n = curLen_;
  const bool startHigh = curStartHigh_;
  uint32_t* t = times_;
  t[0] = 0;
  for (uint16_t k = 0; k < n; ++k) t[k + 1] = t[k] + f[k];
  const uint32_t end = t[n];
  auto isHigh = [startHigh](uint16_t k) { return ((k & 1) == 0) == startHigh; };

  // 1. find the start pulse
  uint16_t hi = startHigh ? 0 : 1;
  while (hi < n && !(f[hi] >= hdrMinUs_ && f[hi] <= hdrMaxUs_)) hi += 2;
  if (hi + 2 >= n) return false;
  const uint16_t first = hi + 2;  // first data HIGH (a rising edge)
  if (t[first] - t[hi + 1] > maxStartGapUs_) return false;

  // 2. bit clock: average distance between rising edges that look like one bit
  uint32_t sum = 0, cnt = 0;
  for (uint16_t k = first; k + 2 < n; k += 2) {
    const uint32_t dt = t[k + 2] - t[k];
    if (dt >= bitMinUs_ && dt <= bitMaxUs_) {
      sum += dt;
      ++cnt;
    }
  }
  if (cnt < kMinBitPeriods) return false;
  const uint32_t period = sum / cnt;
  const uint32_t win = period * 4 / 10;  // re-sync window +-40 %

  // 3. sample each slot in its middle, re-sync on the nearest rising edge
  uint32_t s = t[first];
  uint16_t idx = first;
  uint16_t rise = first;
  code = 0;
  misses = 0;
  for (uint8_t b = 0; b < kDataBits; ++b) {
    const uint32_t x = s + period / 2;
    bool level = false;  // past the end = LOW (the gap)
    if (x < end) {
      while (idx + 1 < n && t[idx + 1] <= x) ++idx;
      level = isHigh(idx);
    }
    code = (code << 1) | (level ? 1u : 0u);

    const uint32_t want = s + period;
    uint32_t bestD = win + 1, bestT = 0;
    for (uint16_t k = rise + 2; k < n; k += 2) {
      if (t[k] + win < want) continue;
      if (t[k] > want + win) break;
      const uint32_t dd = absDiff(t[k], want);
      if (dd < bestD) {
        bestD = dd;
        bestT = t[k];
        rise = k;
      }
    }
    if (bestD <= win) {
      s = bestT;
    } else {
      s = want;
      ++misses;
    }
  }
  return true;
}

bool Decoder::belongsToGroup(uint64_t code, bool verified) const {
  if (group_.verified) {
    if (verified) return code == group_.code;
    return popcount64((code ^ group_.code) & kNoStartByteMask) <= p_.alignBits;
  }
  return popcount64((code ^ group_.ref) & kNoStartByteMask) <= p_.alignBits;
}

void Decoder::addToGroup(uint64_t code) {
  if (group_.frames == 0) {
    group_.ref = code;
    memset(group_.ones, 0, sizeof(group_.ones));
  }
  for (uint8_t b = 0; b < kDataBits; ++b)
    if ((code >> (kDataBits - 1 - b)) & 1) ++group_.ones[b];
  if (group_.frames < 255) ++group_.frames;
}

void Decoder::onFrame(uint64_t code, uint32_t nowMs) {
  ++stats_.frames;
  const bool verified = checksumOk(code);
  if (verified) {
    ++stats_.verified;
    code = withStartByte(code, p_.timing.startByte);
  }
  const bool timeBreak = group_.frames && (nowMs - lastFrameMs_) > groupGapMs_;
  if (group_.frames && (timeBreak || !belongsToGroup(code, verified))) flushGroup();

  lastFrameMs_ = nowMs;
  inPress_ = true;
  addToGroup(code);
  if (verified && !group_.verified) {
    group_.verified = true;
    group_.code = code;
    emit(code, group_.frames, false);
  }
}

void Decoder::flushGroup() {
  if (!group_.verified && group_.frames >= 2) {
    uint64_t code;
    uint8_t unsure;
    if (voteAndRepair(group_.frames, group_.ones, p_.maxRepairBits, code, unsure))
      emit(withStartByte(code, p_.timing.startByte), group_.frames, true);
  }
  group_ = Group{};
}

void Decoder::emit(uint64_t code, uint8_t frames, bool repaired) {
  if (hasEmitted_ && code == lastEmitted_) return;  // once per press and code
  hasEmitted_ = true;
  lastEmitted_ = code;
  ++stats_.codes;
  if (fifoCount_ == kFifo) {  // full: drop the oldest
    fifoHead_ = (fifoHead_ + 1) % kFifo;
    --fifoCount_;
  }
  fifo_[(fifoHead_ + fifoCount_) % kFifo] = PressCode{code, frames, repaired};
  ++fifoCount_;
}

void Decoder::poll(uint32_t nowMs) {
  if (inPress_ && (nowMs - lastFrameMs_) > p_.pressEndMs) {
    flushGroup();
    inPress_ = false;
    hasEmitted_ = false;
  }
}

bool Decoder::pop(PressCode& out) {
  if (fifoCount_ == 0) return false;
  out = fifo_[fifoHead_];
  fifoHead_ = (fifoHead_ + 1) % kFifo;
  --fifoCount_;
  return true;
}

}  // namespace aok
}  // namespace sc
