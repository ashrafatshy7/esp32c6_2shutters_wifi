#pragma once
// Listens to the 433 MHz super-regenerative receiver that hears the original remotes.
// A GPIO interrupt stores every pulse length in a ring buffer; the main loop feeds
// them to an aok::Decoder, which reports each key press once.

#include <Arduino.h>

#include "../config/Config.h"
#include "AokProtocol.h"

namespace sc {

struct RfEvent {
  uint64_t code;
  uint8_t frames;
  bool repaired;
  uint32_t atMs;
};

class RfCodeListener {
 public:
  virtual ~RfCodeListener() = default;
  virtual void onRfCode(const RfEvent& e) = 0;
};

class RfReceiver {
 public:
  static constexpr uint16_t kRingSize = 2048;  // power of two
  static constexpr uint8_t kRecent = 12;

  struct Stats {
    int8_t pin;
    uint32_t edgesPerSec;
    uint32_t overflows;
    aok::DecoderStats decoder;
  };

  bool begin(const RfConfig& cfg, RfCodeListener* listener);
  void loop();

  bool enabled() const { return enabled_; }
  Stats stats() const;

  // Recent codes, newest first (for Home Assistant and the serial console).
  uint8_t recentCount() const { return recentCount_; }
  const RfEvent& recent(uint8_t i) const;
  uint32_t revision() const { return revision_; }  // changes when a code is heard

 private:
  struct Channel {
    // Written by the ISR.
    volatile uint16_t ring[kRingSize];
    volatile uint16_t head;
    volatile uint32_t lastEdgeUs;
    volatile uint32_t edges;
    volatile uint32_t overflows;
    volatile uint16_t tail;  // written by the main loop, read by the ISR
    int8_t pin;
  };

  static void IRAM_ATTR onEdge(void* arg);
  void dispatch(const aok::PressCode& pc, uint32_t nowMs);

  Channel ch_{};
  bool enabled_ = false;
  aok::Decoder decoder_;
  RfCodeListener* listener_ = nullptr;
  uint32_t lastEdges_ = 0;
  uint32_t edgesPerSec_ = 0;
  uint32_t lastRateMs_ = 0;

  RfEvent recent_[kRecent] = {};
  uint8_t recentHead_ = 0, recentCount_ = 0;
  uint32_t revision_ = 0;
};

}  // namespace sc
