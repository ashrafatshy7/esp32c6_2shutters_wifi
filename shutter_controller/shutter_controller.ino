// ESP32-C6 controller for roller shutters.
// Two relays per motor; control comes from the Smart Home app (local, encrypted
// pairing), Home Assistant (MQTT discovery, optional), push buttons and the
// original remotes (heard by a 433 MHz receiver).
//
// Wi-Fi: hold both STOP buttons 5 s and release for EZ mode (ESPTouch V2), or
// hold 10 s for AP mode (protected access point "SmartHome-C6-XXXX"); the app
// does the rest. All settings are made at runtime and stored in flash: see
// README.md and ../docs/. The sketch itself only starts the application.
//
// Arduino IDE: board "ESP32C6 Dev Module", USB CDC On Boot: Enabled,
// Flash Size: 16MB, Partition Scheme: "16M Flash (3MB APP/9.9MB FATFS)".

#include "src/app/App.h"

static sc::App app;

void setup() { app.setup(); }

void loop() { app.loop(); }
