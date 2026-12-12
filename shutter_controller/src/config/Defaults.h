#pragma once

#include "Config.h"

namespace sc {

// Factory configuration (used on first boot and after a factory reset).
void makeDefaultConfig(AppConfig& cfg);
// Factory values for the shutter at `index` (also used when a shutter is added).
void makeDefaultShutter(ShutterConfig& s, uint8_t index);
// Hostname / IDs derived from the chip's MAC address.
void defaultHostname(char* out, size_t cap);
void deviceUid(char* out, size_t cap);  // 12 hex digits, stable for Home Assistant unique IDs

}  // namespace sc
