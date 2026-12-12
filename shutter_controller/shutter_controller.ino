// ESP32-C6 controller for roller shutters.
// Two relays per motor; control comes from Home Assistant (MQTT discovery), push
// buttons and the original remotes (heard by a 433 MHz receiver).
//
// Wi-Fi and the MQTT broker are set on the setup page (192.168.4.1); every other
// setting is an entity in Home Assistant. All settings are made at runtime and
// stored in flash: see README.md. The sketch itself only starts the application.
//
// Arduino IDE: board "ESP32C6 Dev Module", USB CDC On Boot: Enabled,
// Flash Size: 16MB, Partition Scheme: "16M Flash (3MB APP/9.9MB FATFS)".

#include "src/app/App.h"

static sc::App app;

void setup() { app.setup(); }

void loop() { app.loop(); }
