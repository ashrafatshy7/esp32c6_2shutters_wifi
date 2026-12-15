# ESP32-C6 two-shutter controller

Firmware in C++17 for an ESP32-C6 that drives two roller-shutter motors through relays, plus a companion mobile app. Shutters can be controlled from the app, Home Assistant (MQTT discovery), physical buttons, and the original 433 MHz remotes.

Highlights:
- **RF:** reverse-engineered the remotes' 64-bit fixed-code protocol and wrote an encoder/decoder with microsecond timing.
- **Security:** authenticated local protocol (HMAC-SHA256) with per-device secrets derived from a setup code; Wi-Fi provisioning state machine (ESPTouch V2 and SoftAP).
- **Testing:** 7 host-side unit test suites built with `-Wall -Wextra -Werror` and hardware shims. Firmware, app and a Python reference all check against shared test vectors.
- **Structure:** modules for RF, input, shutter motion, networking, identity, config and UI under `shutter_controller/src/`.

| Part | Directory | Start here |
|---|---|---|
| Firmware (Arduino, ESP32 core 4.0.0) | `shutter_controller/` | [`shutter_controller/README.md`](shutter_controller/README.md): build, flash, STOP gesture, LED, Home Assistant |
| Mobile app (Expo, iOS / Android / iPad) | `app/` | [`app/README.md`](app/README.md): development build, iOS entitlements, Android permissions |
| Identity, provisioning and local protocol | `docs/` | [`docs/PROTOCOL.md`](docs/PROTOCOL.md), shared test vectors (`tools/gen_vectors.py`) |
| What still needs a board and a phone | `docs/` | [`docs/HARDWARE_TEST_CHECKLIST.md`](docs/HARDWARE_TEST_CHECKLIST.md) |
| RF investigation sketch | `rf_frequency_test/` | its README |

Quick checks (no hardware needed):

```bash
arduino-cli compile --fqbn "esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" shutter_controller
```

```bash
shutter_controller/test/run_tests.sh
```

```bash
cd app && npm install && npm run typecheck && npm test
```

The sections below are the original handoff notes from the RF investigation.

## 1. Project goal

An **ESP32-C6** controller for **2 roller shutters**, written in the **Arduino IDE** (not ESPHome). It should:

- connect to **Wi-Fi** and be controlled from **Home Assistant**;
- be controlled by the **existing RF remotes**;
- be controlled by **physical push buttons**: UP / DOWN / STOP.

## 2. Key finding: the motors can be controlled by RF

The ESP32 **controlled a motor directly by radio**, using the codes captured from the existing remotes (sent from a cheap FS1000A transmitter on GPIO 4).

That allows a design **without relays or mains wiring**: the ESP32 acts as an **RF bridge**. Home Assistant or a push button tells the ESP32 to send the remote's code, and the motor reacts as if the original remote was pressed. The ESP32 can also **listen** to the original remotes, to know when someone used them.

The design is not decided yet: RF bridge or relays (see section 9).

## 3. Hardware

| Part | Details |
|---|---|
| Board | **MuseLab ESP32-C6** dev board, chip ESP32-C6 (QFN40) rev v0.1, **16 MB flash**, built-in RGB LED (`RGB_BUILTIN`), 5V and 3V3 pins |
| USB ports | **"ESP32C6"** native USB: **use this one**. **"CH343"** USB-to-TTL: fails on macOS (see section 8) |
| RF receivers | XY-MK-5V super-regenerative receivers, one from a **315 MHz** kit and one from a **433 MHz** kit |
| Push buttons | **6×6 mm tactile switches**, 4 legs (through-hole, momentary). See "Push buttons" below. |
| RF transmitters | FS1000A, from both kits. The metal can is marked `R433` or `R315`. **One 433 MHz transmitter shorted 5V and is probably damaged.** |

Board headers:
- Top: `5V 13 12 11 10 8 1 0 7 6 5 4 RST 3V3 GND`
- Bottom: `5V GND 9 18 19 20 21 22 23 15 RX TX 3 2 GND`

### Current test wiring

| Signal | Pin |
|---|---|
| Receiver from the **433 MHz** kit, DATA | **GPIO 2** |
| Receiver from the **315 MHz** kit, DATA | **GPIO 3** |
| Transmitter DATA | **GPIO 4** |
| Receivers and transmitter VCC | **5V** |
| GND | GND |

Notes:
- **The receivers only work on 5V.** On 3.3 V they output nothing.
- **The ESP32-C6 GPIOs are not 5 V tolerant.** The receivers' DATA currently goes straight to the GPIO, which was fine for short tests. For the real build, use a divider on each DATA line: DATA, then 4.7 kΩ to the GPIO, and 10 kΩ from the GPIO to GND.
- The transmitter needs no resistor: 3.3 V logic drives it fine.
- **The receivers were swapped once:** the two kits' receivers look identical. The self-test (`t` in the test sketch) is how we found out which is which. Label them.
- **Range:** without antennas it is short. Add a straight wire on the `ANT` pad: **17.3 cm** for 433 MHz, **23.8 cm** for 315 MHz.

### Push buttons

The user chose the common **6×6 mm tactile switch** (4 legs).

- **The legs are joined in pairs inside the switch.** Pressing it connects the two pairs. **Use two diagonally opposite legs**, which always works. Two legs on the same side may already be joined, so the button would look always pressed.
- **Wiring:** one leg to a GPIO, the diagonal leg to **GND**. No resistor is needed: use `INPUT_PULLUP`, so pressed = LOW.
- **Debounce in software**, about 30–50 ms.
- **Suggested GPIOs: 18, 19, 20, 21, 22, 23**, all next to each other on the bottom header. For example:

| Button | Shutter 1 | Shutter 2 |
|---|---|---|
| UP | GPIO 18 | GPIO 21 |
| STOP | GPIO 19 | GPIO 22 |
| DOWN | GPIO 20 | GPIO 23 |

**GPIOs to avoid for buttons:**
- **4, 5, 8, 9, 15:** strapping pins. A held button at power-up can stop the board from booting. 9 is also the BOOT button. 8 is probably the built-in RGB LED (`RGB_BUILTIN`).
- **12, 13:** native USB.
- **16, 17:** UART (`TX`, `RX`).
- **2, 3, 4:** already used by the RF modules.

## 4. Toolchain and flashing

- **Arduino IDE** with the Espressif **esp32 core 4.0.0** (esptool 5.3.1); arduino-cli is also installed.
- Board: `ESP32C6 Dev Module`. FQBN: `esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashSize=16M`.
- **Port:** native USB, `/dev/cu.usbmodem1101`.
- **USB CDC On Boot: Enabled.** With the IDE default (Disabled), `Serial` goes to the CH343 port and the Serial Monitor on the native port stays **empty**.
- **Flash Size:** 16MB.
- **Close the Serial Monitor before uploading**, because it locks the port ("Resource busy").
- After an upload, the board sometimes stays in **download mode**. Press **RST** once.

## 5. Remote protocol (A-OK style, 64-bit fixed code)

Both remotes use the same format. Timings are as measured, and as used by the working sender.

```
start pulse   HIGH 5200 µs
              LOW   530 µs
64 data bits  bit 1 = HIGH 565 µs + LOW 270 µs
              bit 0 = HIGH 270 µs + LOW 565 µs     (≈ 835 µs per bit, MSB first)
closing pulse HIGH  565 µs
silence       LOW  5030 µs, then the next frame
```

Frame bytes:

| Byte | 0 | 1–3 | 4–5 | 6 | 7 |
|---|---|---|---|---|---|
| Meaning | start byte, always `A3` | **remote ID** | **channel** | **command** | **checksum** |

- **Checksum:** byte 7 = (byte 1 + … + byte 6) mod 256. Byte 0 is not included.
- **Repeats:** the remote repeats each frame about **6 times** per press. The test sketch sends 8.
- **Press + release:** every button press sends **two codes**: the button code, and about 1 s later (when the button is released) a **release code**. **The release code must be sent too.** Without it, the motor treats the button as still held and ignores a new direction command until it receives STOP. With the original remote, UP then DOWN reverses directly. In the test sketch, the button code ×8, a 200 ms pause, then the release code ×8 works.
- **It is a fixed code:** the remote ID never changes, and every button repeats exactly the same codes. The ESP32 can learn it and replay it.

## 6. Remote codes (all captured and checksum-verified)

### Remote 1: ID `A3 10 00`, channel `01 00`

| Button | Button code | Release code |
|---|---|---|
| **UP** | `43` → `A3A31000010043F7` | `C3` → `A3A310000100C377` |
| **STOP** | `23` → `A3A31000010023D7` | `5A` → `A3A3100001005A0E` |
| **DOWN** | `0B` → `A3A3100001000BBF` | `8B` → `A3A3100001008B3F` |

### Remote 2: ID `53 0E 00`, channel `01 00`

| Button | Button code | Release code |
|---|---|---|
| **UP** | `0B` → `A3530E0001000B6D` | `8B` → `A3530E0001008BED` |
| **STOP** | `23` → `A3530E0001002385` | `5A` → `A3530E0001005ABC` |
| **DOWN** | `43` → `A3530E00010043A5` | `C3` → `A3530E000100C325` |

Notes:
- **`0B` and `43` mean opposite things on the two remotes.** The direction depends on how each motor was installed, so map every remote separately and never assume a fixed meaning. These labels come from the user pressing the buttons.
- Only the command byte matches between remotes. The full code differs (ID and checksum), so each motor only reacts to its own remote.
- Release codes: UP and DOWN set the top bit (`0B` → `8B`, `43` → `C3`). STOP's release is `5A`.

## 7. Receiving: what worked

The decoder in `rf_frequency_test/rf_frequency_test.ino` (between `LC-DECODER-BEGIN` and `LC-DECODER-END`) is proven on real captures. Reuse it.

- **Edge capture:** a GPIO interrupt on CHANGE stores pulse lengths in a ring buffer. A frame ends on a LOW longer than 2500 µs.
- **Deglitch:** pulses shorter than 100 µs are merged into their neighbours. These are 1 ms interference spikes from USB power.
- **Slot decoder:** find the start pulse (HIGH 3–9 ms), then sample each bit slot in its middle, re-syncing on the nearest rising edge (±40 % of the bit period). A lost or extra pulse then only damages one bit. Decoding pulse pairs one by one failed on every real frame.
- **Checksum check:** accept a frame only if the checksum matches.
- **Vote and repair:** take a per-bit majority over the frames of one press, then try the possible values of the disagreeing bits until the checksum matches.
- **End of press:** 700 ms of quiet.

Typical receiver output for these remotes: HIGH about 250 / 540 µs, LOW about 300 / 570 µs.

**Frequency, partly open:**
- Remote 1 was only decoded by the receiver from the **315 MHz** kit.
- Remote 2 was decoded by **both** receivers.
- It is not recorded which transmitter (`R315` or `R433`) moved the motor.

## 8. Problems already solved (don't repeat them)

| Problem | Cause / fix |
|---|---|
| Upload fails: `Failed to write to target RAM (0107: Checksum error)` | The CH343 port with Apple's CDC driver corrupts large transfers. Use the native ESP32C6 port, or install WCH's CH34x driver. |
| `Resource busy` on upload | The Serial Monitor holds the port. Close it first. |
| Empty Serial Monitor | USB CDC On Boot was Disabled. Enable it. |
| No output after upload | The board stayed in download mode. Press RST. |
| Receivers show 0 edges/s | They were on 3.3 V. Use 5V. |
| USB disconnects when the transmitter gets power | A short in that transmitter (or its breadboard row). Replacing the module fixed it. |
| UP then DOWN does nothing; only STOP then DOWN works | The release code was not sent. Always send button code + release code. |

## 9. Open decisions for the full project

1. **Architecture:** an RF bridge (send the remote codes, no mains wiring) or relays on the motors? If relays: what motor type (230 V AC tubular?), and do 4 relays need an interlock and a dead time before reversing?
2. **Which remote is which shutter?** Remote 1 → shutter ?, remote 2 → shutter ?
3. **Frequency:** which transmitter moved the motor, `R315` or `R433`?
4. **Position tracking** (e.g. 50 %): based on the travel time per shutter, measured once. With an RF bridge, the original remotes' presses can be received to keep the position in sync.
5. **Home Assistant:** MQTT (Mosquitto) with auto-discovery as `cover` entities?
6. **Wi-Fi setup:** WiFiManager captive portal or fixed credentials; OTA updates?
7. **Push buttons:** the type is chosen (6×6 mm tactile, see section 3). Still open: 3 per shutter (6 in total, as suggested) or fewer? Is a long press needed, e.g. for "both shutters"?
8. **Receiver in the final build:** decided: one receiver, the one from the **433 MHz** kit, on GPIO 2 with a 5 V divider on DATA. No transmitter.

## 10. Files

| Path | What |
|---|---|
| `shutter_controller/` | The firmware (see its README) |
| `app/` | The mobile app (see its README) |
| `docs/PROTOCOL.md`, `docs/protocol-test-vectors.json` | Protocol and the vectors both sides are tested against |
| `docs/HARDWARE_TEST_CHECKLIST.md` | Tests that need the board and phones |
| `tools/gen_vectors.py` | Independent Python reference that generates the vectors |
| `rf_frequency_test/rf_frequency_test.ino` | Test sketch: dual-receiver sniffer, A-OK decoder (checksum, vote, repair), 433 MHz self-test (`t`), sending the remote codes (`4`–`9`) |
| `rf_frequency_test/README.md` | How to wire and run the test sketch, and all its serial commands |
