#include "LedPattern.h"

namespace sc {
namespace {
constexpr Rgb kOff{0, 0, 0};
constexpr Rgb kWhite{255, 255, 255};
constexpr Rgb kCyan{0, 255, 255};
constexpr Rgb kBlue{0, 0, 255};
constexpr Rgb kYellow{255, 160, 0};
constexpr Rgb kGreen{0, 255, 0};
constexpr Rgb kRed{255, 0, 0};
constexpr Rgb kPurple{160, 0, 255};

bool blink(uint32_t t, uint32_t halfPeriod) { return (t / halfPeriod) % 2 == 0; }
}  // namespace

Rgb ledColorAt(LedMode mode, uint32_t t) {
  switch (mode) {
    case LedMode::Off: return kOff;
    case LedMode::Boot: return kWhite;
    case LedMode::Unconfigured: return (t % 2000) < 80 ? kWhite : kOff;
    case LedMode::SmartConfigReady: return blink(t, 100) ? kWhite : kOff;
    case LedMode::SmartConfig: return blink(t, 125) ? kCyan : kOff;
    case LedMode::SoftAp: return blink(t, 500) ? kBlue : kOff;
    case LedMode::Connecting: {
      const uint32_t p = t % 1000;
      return (p < 120 || (p >= 240 && p < 360)) ? kYellow : kOff;
    }
    case LedMode::Success: return kGreen;
    case LedMode::ConnectionError: {
      const uint32_t p = t % 2000;
      return (p < 150 || (p >= 300 && p < 450) || (p >= 600 && p < 750)) ? kRed : kOff;
    }
    case LedMode::MqttDown: return (t % 3000) < 120 ? kPurple : kOff;
    case LedMode::Error: return blink(t, 150) ? kRed : kOff;
    case LedMode::Identify: return blink(t, 250) ? kWhite : kBlue;
  }
  return kOff;
}

const char* toString(LedMode m) {
  switch (m) {
    case LedMode::Off: return "off";
    case LedMode::Boot: return "boot";
    case LedMode::Unconfigured: return "unconfigured";
    case LedMode::SmartConfigReady: return "ez-ready";
    case LedMode::SmartConfig: return "ez";
    case LedMode::SoftAp: return "ap";
    case LedMode::Connecting: return "connecting";
    case LedMode::Success: return "success";
    case LedMode::ConnectionError: return "connection-error";
    case LedMode::MqttDown: return "mqtt-down";
    case LedMode::Error: return "error";
    case LedMode::Identify: return "identify";
  }
  return "?";
}

}  // namespace sc
