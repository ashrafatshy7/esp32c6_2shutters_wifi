#pragma once
// The complete runtime configuration. Nothing here is fixed at compile time:
// factory values come from Defaults.cpp. The Wi-Fi network is set by the mobile
// app (EZ mode / AP mode provisioning) or on the setup page of AP mode
// (192.168.4.1, which also holds the MQTT broker); the shutter settings are Home
// Assistant entities (HaEntities.cpp) and partly in the app. The serial console
// can change any field.

#include <stddef.h>
#include <stdint.h>

#include "../core/Types.h"
#include "../rf/AokProtocol.h"

namespace sc {

struct DeviceConfig {
  char name[32];           // Home Assistant device name
  char hostname[32];       // DHCP / mDNS name, also the setup access point name
  char otaPassword[64];    // network firmware upload (Arduino IDE); empty = no password
  uint8_t logLevel;        // LogLevel
  int8_t resetPin;         // hold this button (to GND) for resetHoldS seconds = factory reset; -1 = off
  uint8_t resetHoldS;
};

struct WifiConfig {
  char ssid[33];
  char password[65];
  char apPassword[65];       // AP mode password override; empty = the device's own password (label)
  uint16_t connectTimeoutS;  // one connection attempt to the saved network
  uint16_t apRetryS;         // longest wait between reconnection attempts (exponential backoff)
};

// Wi-Fi provisioning (STOP gesture, the app): see ProvisioningFsm.h.
struct ProvisioningConfig {
  uint16_t smartConfigTimeoutS;  // EZ mode (ESPTouch V2) listening time
  uint16_t softApTimeoutS;       // AP mode stays open this long
  bool fallbackToSoftAp;         // EZ mode failed: open AP mode by itself
  bool softApWhenUnconfigured;   // no Wi-Fi saved at start: open AP mode by itself
  uint16_t pairingWindowS;       // after provisioning: time for the app to claim the device
};

struct MqttConfig {
  char host[64];
  uint16_t port;
  char user[64];
  char password[64];
  char baseTopic[64];
  char discoveryPrefix[32];    // Home Assistant MQTT discovery
  uint16_t keepaliveS;
  uint16_t positionReportMs;   // position updates while a shutter moves
};

// The 433 MHz receiver that hears the original remotes.
struct RfConfig {
  int8_t rxPin;          // receiver DATA; -1 = no receiver
  uint16_t glitchUs;     // shorter receiver pulses are treated as interference
  uint16_t pressEndMs;   // quiet time that ends a remote key press
  aok::Timing timing;
};

struct ButtonsConfig {
  uint16_t debounceMs;
  uint16_t longPressMs;  // hold time for the "all shutters" action
  bool longPressAll;     // holding a button applies its action to every shutter
};

struct LedConfig {
  int8_t pin;  // addressable RGB status LED; -1 = off
  uint8_t brightness;
};

// The remote that belongs to a shutter. Command bytes are kNoCode when unknown.
struct RemoteCodes {
  uint32_t remoteId;  // 24 bits (frame bytes 1-3)
  uint16_t channel;   // frame bytes 4-5
  int16_t up, upRelease, stop, stopRelease, down, downRelease;
  bool listen;  // the remote's buttons drive this shutter's relays
};

struct RelayConfig {
  int8_t upPin;
  int8_t downPin;
  bool upActiveHigh;    // true: HIGH switches the up relay on (high-level trigger module)
  bool downActiveHigh;  // the same for the down relay (modules of both kinds can be mixed)
  uint16_t deadTimeMs;  // both relays off for at least this long before reversing
};

struct ShutterButtons {
  int8_t up, stop, down;  // push buttons to GND; -1 = none
};

struct ShutterConfig {
  char name[32];
  uint32_t travelUpMs;    // full travel closed -> open   (set in seconds)
  uint32_t travelDownMs;  // full travel open -> closed   (set in seconds)
  uint32_t endOverrunMs;  // relays stay on this long past a computed end position (set in seconds)
  RemoteCodes rf;
  RelayConfig relay;
  ShutterButtons buttons;
};

struct AppConfig {
  DeviceConfig device;
  WifiConfig wifi;
  ProvisioningConfig prov;
  MqttConfig mqtt;
  RfConfig rf;
  ButtonsConfig buttons;
  LedConfig led;
  ShutterConfig shutters[kShutterCount];
};

inline bool remoteConfigured(const RemoteCodes& r) {
  return r.up != kNoCode || r.stop != kNoCode || r.down != kNoCode;
}

}  // namespace sc
