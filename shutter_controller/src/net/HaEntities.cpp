#include "HaEntities.h"

namespace sc {
namespace ha {
namespace {

constexpr float kPinMin = -1, kPinMax = 30;  // -1 = not connected
constexpr const char* kHexByte = "^([0-9A-Fa-f]{1,2})?$";
constexpr float kPulseMax = 32767;           // aok::kMaxPulseUs

// clang-format off
constexpr Entity kShutter[] = {
  // kind            id                   name                       path                   min      max     step  unit  extra                   icon                              adv    pw
  {Kind::Number, "travel_up",         "travel time up",          "travel_up_s",          1,       600,    0.1f, "s",  nullptr,                "mdi:timer-arrow-up-outline",     false, false},
  {Kind::Number, "travel_down",       "travel time down",        "travel_down_s",        1,       600,    0.1f, "s",  nullptr,                "mdi:timer-arrow-down-outline",   false, false},
  {Kind::Number, "end_overrun",       "end overrun",             "end_overrun_s",        0,       60,     0.1f, "s",  nullptr,                "mdi:timer-plus-outline",         false, false},
  {Kind::Switch, "relay_up_active_high", "up relay switches on HIGH", "relay.up_active_high", 0,  0,      0,    "",   nullptr,                "mdi:electric-switch",            false, false},
  {Kind::Switch, "relay_down_active_high", "down relay switches on HIGH", "relay.down_active_high", 0, 0, 0,  "",   nullptr,                "mdi:electric-switch",            false, false},
  {Kind::Number, "relay_dead_time",   "reverse delay",           "relay.dead_time_ms",   0,       10000,  50,   "ms", nullptr,                "mdi:timer-pause-outline",        false, false},
  {Kind::Switch, "remote_listen",     "follow remote",           "remote.listen",        0,       0,      0,    "",   nullptr,                "mdi:remote",                     false, false},
  {Kind::Button, "learn_up",          "learn remote up",         "learn %u up",          0,       0,      0,    "",   nullptr,                "mdi:arrow-up-bold-box-outline",  false, false},
  {Kind::Button, "learn_stop",        "learn remote stop",       "learn %u stop",        0,       0,      0,    "",   nullptr,                "mdi:stop-circle-outline",        false, false},
  {Kind::Button, "learn_down",        "learn remote down",       "learn %u down",        0,       0,      0,    "",   nullptr,                "mdi:arrow-down-bold-box-outline",false, false},
  {Kind::Button, "mark_open",         "mark as fully open",      "calibrate %u 100",     0,       0,      0,    "",   nullptr,                "mdi:window-shutter-open",        false, false},
  {Kind::Button, "mark_closed",       "mark as fully closed",    "calibrate %u 0",       0,       0,      0,    "",   nullptr,                "mdi:window-shutter",             false, false},
  {Kind::Number, "relay_up_pin",      "up relay GPIO",           "relay.up_pin",         kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "relay_down_pin",    "down relay GPIO",         "relay.down_pin",       kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "button_up_pin",     "up button GPIO",          "buttons.up",           kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "button_stop_pin",   "stop button GPIO",        "buttons.stop",         kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "button_down_pin",   "down button GPIO",        "buttons.down",         kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Text,   "remote_id",         "remote ID",               "remote.remote_id",     0,       6,      0,    "",   "^[0-9A-Fa-f]{1,6}$",   "mdi:remote",                     true,  false},
  {Kind::Text,   "remote_channel",    "remote channel",          "remote.channel",       0,       4,      0,    "",   "^[0-9A-Fa-f]{1,4}$",   "mdi:remote",                     true,  false},
  {Kind::Text,   "code_up",           "remote code up",          "remote.up",            0,       2,      0,    "",   kHexByte,               "mdi:remote",                     true,  false},
  {Kind::Text,   "code_up_release",   "remote code up release",  "remote.up_release",    0,       2,      0,    "",   kHexByte,               "mdi:remote",                     true,  false},
  {Kind::Text,   "code_stop",         "remote code stop",        "remote.stop",          0,       2,      0,    "",   kHexByte,               "mdi:remote",                     true,  false},
  {Kind::Text,   "code_stop_release", "remote code stop release","remote.stop_release",  0,       2,      0,    "",   kHexByte,               "mdi:remote",                     true,  false},
  {Kind::Text,   "code_down",         "remote code down",        "remote.down",          0,       2,      0,    "",   kHexByte,               "mdi:remote",                     true,  false},
  {Kind::Text,   "code_down_release", "remote code down release","remote.down_release",  0,       2,      0,    "",   kHexByte,               "mdi:remote",                     true,  false},
};

constexpr Entity kDevice[] = {
  {Kind::Switch, "long_press_all",    "Long press moves all shutters", "buttons.long_press_all", 0,  0,      0,    "",   nullptr,                "mdi:gesture-tap-hold",           false, false},
  {Kind::Number, "long_press",        "Long press time",         "buttons.long_press_ms", 300,    10000,  100,  "ms", nullptr,                "mdi:timer-outline",              false, false},
  {Kind::Number, "led_brightness",    "Status LED brightness",   "led.brightness",       0,       255,    1,    "",   nullptr,                "mdi:brightness-6",               false, false},
  {Kind::Select, "log_level",         "Log level",               "device.log_level",     0,       0,      0,    "",   "debug|info|warn|error","mdi:math-log",                   false, false},
  {Kind::Number, "debounce",          "Button debounce",         "buttons.debounce_ms",  5,       500,    1,    "ms", nullptr,                "mdi:timer-outline",              true,  false},
  {Kind::Number, "position_report",   "Position report interval","mqtt.position_report_ms", 200,  60000,  100,  "ms", nullptr,                "mdi:timer-outline",              true,  false},
  {Kind::Number, "rf_rx_pin",         "RF receiver GPIO",        "rf.rx_pin",            kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "led_pin",           "Status LED GPIO",         "led.pin",              kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "reset_pin",         "Reset button GPIO",       "device.reset_pin",     kPinMin, kPinMax, 1,   "",   nullptr,                "mdi:pin",                        true,  false},
  {Kind::Number, "reset_hold",        "Reset button hold time",  "device.reset_hold_s",  2,       60,     1,    "s",  nullptr,                "mdi:timer-outline",              true,  false},
  {Kind::Number, "rf_glitch",         "RF glitch filter",        "rf.rx_glitch_us",      0,       500,    10,   "µs", nullptr,                "mdi:filter-outline",             true,  false},
  {Kind::Number, "rf_press_end",      "RF key press end",        "rf.press_end_ms",      100,     5000,   50,   "ms", nullptr,                "mdi:timer-outline",              true,  false},
  {Kind::Text,   "rf_start_byte",     "RF start byte",           "rf.timing.start_byte", 1,       2,      0,    "",   "^[0-9A-Fa-f]{1,2}$",   "mdi:sine-wave",                  true,  false},
  {Kind::Number, "rf_start_us",       "RF start pulse",          "rf.timing.start_us",   100,     kPulseMax, 1, "µs", nullptr,                "mdi:sine-wave",                  true,  false},
  {Kind::Number, "rf_start_gap_us",   "RF start gap",            "rf.timing.start_gap_us", 50,    kPulseMax, 1, "µs", nullptr,                "mdi:sine-wave",                  true,  false},
  {Kind::Number, "rf_short_us",       "RF short pulse",          "rf.timing.short_us",   50,      kPulseMax, 1, "µs", nullptr,                "mdi:sine-wave",                  true,  false},
  {Kind::Number, "rf_long_us",        "RF long pulse",           "rf.timing.long_us",    50,      kPulseMax, 1, "µs", nullptr,                "mdi:sine-wave",                  true,  false},
  {Kind::Number, "rf_closing_us",     "RF closing pulse",        "rf.timing.closing_us", 50,      kPulseMax, 1, "µs", nullptr,                "mdi:sine-wave",                  true,  false},
  {Kind::Number, "rf_silence_us",     "RF silence between frames","rf.timing.silence_us", 1000,   kPulseMax, 1, "µs", nullptr,                "mdi:sine-wave",                  true,  false},
  {Kind::Text,   "ota_password",      "Firmware upload password","device.ota_password",  0,       63,     0,    "",   nullptr,                "mdi:lock",                       true,  true},
  {Kind::Text,   "ap_password",       "AP mode password override", "wifi.ap_password", 0,       63,     0,    "",   "^(.{8,63})?$",         "mdi:lock",                       true,  true},
  {Kind::Switch, "prov_fallback",     "EZ mode falls back to AP mode", "provisioning.smartconfig_fallback_softap", 0, 0, 0, "", nullptr,          "mdi:wifi-cog",                   true,  false},
  {Kind::Number, "prov_ez_timeout",   "EZ mode timeout",         "provisioning.smartconfig_timeout_s", 20, 600, 1,  "s",  nullptr,                "mdi:timer-outline",              true,  false},
  {Kind::Number, "prov_ap_timeout",   "AP mode timeout",         "provisioning.softap_timeout_s", 60,  3600,   10,   "s",  nullptr,                "mdi:timer-outline",              true,  false},
  {Kind::Number, "pairing_window",    "App pairing window",      "provisioning.pairing_window_s", 60,  3600,   10,   "s",  nullptr,                "mdi:timer-outline",              true,  false},
};
// clang-format on

// Removed in 1.2: the RF transmitter (RF-bridge motor driver) and the second receiver.
// Removed in 1.2.3: one on-level for both relays (now one per relay).
constexpr Retired kRetired[] = {
    {"select", "driver", true},          {"number", "rf_tx_pin", false},     {"number", "rf_rx_pin_1", false},
    {"number", "rf_rx_pin_2", false},    {"number", "rf_tx_repeats", false}, {"number", "rf_release_delay", false},
    {"number", "rf_tx_mute", false},     {"switch", "relay_active_high", true},
};

}  // namespace

const Entity* shutterEntities(size_t& count) {
  count = sizeof(kShutter) / sizeof(kShutter[0]);
  return kShutter;
}

const Entity* deviceEntities(size_t& count) {
  count = sizeof(kDevice) / sizeof(kDevice[0]);
  return kDevice;
}

const Retired* retiredEntities(size_t& count) {
  count = sizeof(kRetired) / sizeof(kRetired[0]);
  return kRetired;
}

}  // namespace ha
}  // namespace sc
