#pragma once
// A-OK style 64-bit fixed-code protocol used by the shutter remotes.
// Pure C++ (no Arduino dependency): compiled by the firmware and by the host tests.
//
// Frame:  start HIGH, LOW gap, 64 data bits MSB first, closing HIGH, silence LOW.
//         bit 1 = long HIGH + short LOW, bit 0 = short HIGH + long LOW.
// Bytes:  0 start byte | 1-3 remote ID | 4-5 channel | 6 command | 7 checksum
//         checksum = (byte1 + ... + byte6) mod 256 (byte 0 is not included).

#include <stddef.h>
#include <stdint.h>

namespace sc {
namespace aok {

constexpr uint8_t kDataBits = 64;
constexpr uint16_t kSymbolsPerFrame = kDataBits + 2;      // start, 64 bits, closing (HIGH+LOW each)
constexpr uint16_t kPulsesPerFrame = 2 * kSymbolsPerFrame;  // alternating HIGH / LOW durations
constexpr uint16_t kMaxPulseUs = 0x7FFF;                   // ring-buffer duration limit
constexpr uint64_t kNoStartByteMask = 0x00FFFFFFFFFFFFFFULL;

struct Timing {
  uint8_t startByte;
  uint16_t startUs;     // start pulse HIGH
  uint16_t startGapUs;  // LOW after the start pulse
  uint16_t shortUs;
  uint16_t longUs;
  uint16_t closingUs;   // closing HIGH after the last bit
  uint16_t silenceUs;   // LOW between frames

  uint32_t bitPeriodUs() const { return static_cast<uint32_t>(shortUs) + longUs; }
  uint32_t frameUs() const;
};

inline uint8_t byteAt(uint64_t code, unsigned index) { return static_cast<uint8_t>(code >> (8 * (7 - index))); }
inline uint32_t remoteIdOf(uint64_t code) { return static_cast<uint32_t>(code >> 32) & 0xFFFFFF; }
inline uint16_t channelOf(uint64_t code) { return static_cast<uint16_t>(code >> 16); }
inline uint8_t commandOf(uint64_t code) { return static_cast<uint8_t>(code >> 8); }
inline uint64_t withStartByte(uint64_t code, uint8_t startByte) {
  return (code & kNoStartByteMask) | (static_cast<uint64_t>(startByte) << 56);
}

uint8_t checksum(uint64_t code);
bool checksumOk(uint64_t code);
uint64_t build(uint8_t startByte, uint32_t remoteId, uint16_t channel, uint8_t command);

// Writes one frame as alternating HIGH/LOW durations (starting HIGH). Returns the
// number of entries written (kPulsesPerFrame), or 0 if cap is too small.
size_t encodePulses(uint64_t code, const Timing& t, uint16_t* out, size_t cap);

// Per-bit majority vote over several frames, then repair of the bits the frames
// disagreed on until the checksum matches (fewest changes first).
bool voteAndRepair(uint8_t frames, const uint8_t ones[kDataBits], uint8_t maxUnsureBits, uint64_t& code,
                   uint8_t& unsure);

struct DecoderParams {
  Timing timing;
  uint16_t glitchUs;    // shorter pulses are interference spikes and are merged away
  uint16_t pressEndMs;  // quiet time that ends a key press
  uint8_t maxMisses;    // a frame with more lost bit re-syncs is discarded
  uint8_t alignBits;    // unverified frames further than this from the group are a new group
  uint8_t maxRepairBits;
};

// One code heard from a remote (emitted once per press and code).
struct PressCode {
  uint64_t code;
  uint8_t frames;  // frames that contributed
  bool repaired;   // recovered by vote + repair rather than a checksum-valid frame
};

struct DecoderStats {
  uint32_t frames;    // frames that decoded to 64 bits
  uint32_t verified;  // ... and passed the checksum
  uint32_t codes;     // codes emitted
};

// Turns a stream of pulses from one receiver into press codes.
//  * Deglitch: a pulse shorter than glitchUs is merged with its neighbours.
//  * Frames end on a long LOW; each frame is decoded with a slot decoder that
//    samples each bit in the middle of its slot and re-syncs on rising edges,
//    so a lost or extra pulse damages one bit instead of the rest of the frame.
//  * A checksum-valid frame is emitted at once (low latency). Frames that never
//    pass the checksum are voted and repaired at the end of the group.
class Decoder {
 public:
  static constexpr uint16_t kMaxFramePulses = 300;

  void configure(const DecoderParams& p);
  void reset();
  void feed(bool levelWasHigh, uint32_t durationUs, uint32_t nowMs);
  void poll(uint32_t nowMs);
  bool pop(PressCode& out);
  const DecoderStats& stats() const { return stats_; }

 private:
  struct Group {
    uint8_t frames;
    uint64_t ref;   // first frame of the group
    bool verified;
    uint64_t code;  // verified code
    uint8_t ones[kDataBits];
  };

  void finishFrame(uint32_t nowMs);
  bool decodeSlots(uint64_t& code, uint8_t& misses);
  void onFrame(uint64_t code, uint32_t nowMs);
  bool belongsToGroup(uint64_t code, bool verified) const;
  void addToGroup(uint64_t code);
  void flushGroup();
  void emit(uint64_t code, uint8_t frames, bool repaired);

  DecoderParams p_{};
  uint32_t hdrMinUs_ = 0, hdrMaxUs_ = 0, bitMinUs_ = 0, bitMaxUs_ = 0;
  uint32_t maxStartGapUs_ = 0, frameGapUs_ = 0, groupGapMs_ = 0;

  uint16_t cur_[kMaxFramePulses] = {};
  uint32_t times_[kMaxFramePulses + 1] = {};
  uint16_t curLen_ = 0;
  bool curStartHigh_ = true;
  bool mergeNext_ = false;
  uint32_t glitchUs_ = 0;

  bool inPress_ = false;
  uint32_t lastFrameMs_ = 0;
  bool hasEmitted_ = false;
  uint64_t lastEmitted_ = 0;
  Group group_{};

  static constexpr uint8_t kFifo = 4;
  PressCode fifo_[kFifo] = {};
  uint8_t fifoHead_ = 0, fifoCount_ = 0;

  DecoderStats stats_{};
};

}  // namespace aok
}  // namespace sc
