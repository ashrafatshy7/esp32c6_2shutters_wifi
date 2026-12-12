#include "RfReceiver.h"

#include <soc/gpio_reg.h>

#include "../core/Hex.h"
#include "../core/Log.h"

namespace sc {
namespace {
constexpr const char* kTag = "rf-rx";
constexpr uint16_t kRingMask = RfReceiver::kRingSize - 1;
static_assert((RfReceiver::kRingSize & kRingMask) == 0, "ring size must be a power of two");
}  // namespace

// Runs on every edge. Reads the input register directly so nothing here lives in flash.
void IRAM_ATTR RfReceiver::onEdge(void* arg) {
  Channel* ch = static_cast<Channel*>(arg);
  const uint32_t now = micros();
  uint32_t d = now - ch->lastEdgeUs;
  ch->lastEdgeUs = now;
  ch->edges = ch->edges + 1;
  if (d > aok::kMaxPulseUs) d = aok::kMaxPulseUs;

  const bool levelNow = (REG_READ(GPIO_IN_REG) >> ch->pin) & 1;
  const uint16_t entry = static_cast<uint16_t>(d) | (levelNow ? 0 : 0x8000);  // bit 15: the level that ENDED was HIGH

  const uint16_t h = ch->head;
  const uint16_t next = (h + 1) & kRingMask;
  if (next == ch->tail) {
    ch->overflows = ch->overflows + 1;
    return;
  }
  ch->ring[h] = entry;
  ch->head = next;
}

bool RfReceiver::begin(const RfConfig& cfg, RfCodeListener* listener) {
  listener_ = listener;
  enabled_ = false;
  if (cfg.rxPin == kNoPin) {
    SC_LOGI(kTag, "No receiver configured");
    return true;
  }
  if (cfg.rxPin >= 32) {  // GPIO_IN_REG covers GPIO 0-31
    SC_LOGE(kTag, "GPIO %d cannot be used as a receiver input", cfg.rxPin);
    return false;
  }

  aok::DecoderParams p{};
  p.timing = cfg.timing;
  p.glitchUs = cfg.glitchUs;
  p.pressEndMs = cfg.pressEndMs;
  p.maxMisses = 16;
  p.alignBits = 8;
  p.maxRepairBits = 10;
  decoder_.configure(p);

  ch_.pin = cfg.rxPin;
  ch_.head = 0;
  ch_.tail = 0;
  ch_.edges = 0;
  ch_.overflows = 0;
  pinMode(ch_.pin, INPUT);
  ch_.lastEdgeUs = micros();
  attachInterruptArg(ch_.pin, onEdge, &ch_, CHANGE);
  enabled_ = true;
  lastRateMs_ = millis();
  SC_LOGI(kTag, "Receiver on GPIO %d", ch_.pin);
  return true;
}

void RfReceiver::loop() {
  if (!enabled_) return;
  const uint32_t now = millis();

  uint16_t tail = ch_.tail;
  const uint16_t head = ch_.head;
  while (tail != head) {
    const uint16_t entry = ch_.ring[tail];
    tail = (tail + 1) & kRingMask;
    decoder_.feed(entry & 0x8000, entry & 0x7FFF, now);
  }
  ch_.tail = tail;

  decoder_.poll(now);
  aok::PressCode pc;
  while (decoder_.pop(pc)) dispatch(pc, now);

  if (now - lastRateMs_ >= 1000) {
    const uint32_t elapsed = now - lastRateMs_;
    lastRateMs_ = now;
    const uint32_t e = ch_.edges;
    edgesPerSec_ = (e - lastEdges_) * 1000 / elapsed;
    lastEdges_ = e;
  }
}

void RfReceiver::dispatch(const aok::PressCode& pc, uint32_t nowMs) {
  const RfEvent e{pc.code, pc.frames, pc.repaired, nowMs};
  recentHead_ = static_cast<uint8_t>((recentHead_ + kRecent - 1) % kRecent);
  recent_[recentHead_] = e;
  if (recentCount_ < kRecent) ++recentCount_;
  ++revision_;

  char hex[17];
  toHex(pc.code, 16, hex);
  SC_LOGI(kTag, "Code %s (%u frames%s)", hex, pc.frames, pc.repaired ? ", repaired" : "");
  if (listener_) listener_->onRfCode(e);
}

RfReceiver::Stats RfReceiver::stats() const {
  return Stats{enabled_ ? ch_.pin : kNoPin, edgesPerSec_, ch_.overflows, decoder_.stats()};
}

const RfEvent& RfReceiver::recent(uint8_t i) const { return recent_[(recentHead_ + i) % kRecent]; }

}  // namespace sc
