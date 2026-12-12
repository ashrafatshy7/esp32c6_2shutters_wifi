# RF frequency test (433 MHz vs 315 MHz)

This sketch finds out which frequency your existing shutter remote uses. It also tells you whether the remote sends a **fixed code** (which the controller can learn) or a **rolling code**.

Both receivers are connected at the same time, and the sketch reports which one hears the remote.

## Parts

From each kit you only need the **receiver**, the longer board with 4 pins. The transmitter is not used for this test. The transmitter is the small square board with the metal can; the can is marked `R433` or `R315`.

> The 433 MHz and 315 MHz receivers look identical. Keep them apart and **label them** (with tape or a marker) before mixing the two kits.

Receiver pins: `VCC  DATA  DATA  GND`. The order depends on which side you look from, so **go by the labels printed on the receiver** (usually on the back), not by position. The two middle pins (DATA) are joined on the board, so use either one.

## Your board (MuseLab ESP32-C6, 16 MB flash)

| What | Where on the board |
|---|---|
| **GPIO 2, GPIO 3** | Bottom header, right end, next to `GND` (`... RX TX 3 2 GND`) |
| **3V3** | Top header, right end (`... 4 RST 3V3 GND`) |
| **5V** | Left end of both headers |
| **GND** | Several pins on both headers |
| USB-C **"ESP32C6"** (native USB) | **Use this one.** Set **USB CDC On Boot = Enabled** |
| USB-C **"CH343"** (USB to TTL) | Avoid on macOS: uploads fail with `Checksum error` using the built-in driver |
| RGB LED | Built in, flashes when a signal is detected |

Run 5V and GND to a breadboard rail and power both receivers (and the transmitter) from it. **Check the rail polarity before connecting anything:** a short on 5V makes the Mac switch the USB port off.

## Wiring

| Receiver pin | 433 MHz receiver | 315 MHz receiver |
|---|---|---|
| VCC  | 5V | 5V |
| GND  | GND | GND |
| DATA | **GPIO 2** | **GPIO 3** |

### Power: 5V

These XY-MK-5V receivers **output nothing on 3.3 V**, so power them from **5V**.

The ESP32-C6 pins are **not 5 V tolerant**. A direct DATA connection worked for short tests, but for anything longer feed DATA to the ESP32 through a voltage divider:

```
DATA ──[ 4.7 kΩ ]──┬── GPIO
                   │
                [ 10 kΩ ]
                   │
                  GND
```

### 433 MHz transmitter (self-test only)

The self-test sends a known code from the 433 MHz transmitter (FS1000A) to the 433 MHz receiver. It proves the receiver, wiring and decoder work before you test the remote.

| Transmitter pin | Connect to |
|---|---|
| VCC (`+`) | **5V** |
| GND (`-`) | GND |
| DATA | **GPIO 4** (top header, `... 6 5 4 RST 3V3 GND`) |

No resistors are needed: the ESP32 drives the transmitter's input, and 3.3 V logic is enough for it. Keep the transmitter **20–50 cm** from the receiver; touching modules can overload the receiver.

### Antenna (optional)

For longer range, solder a straight wire to the `ANT` pad on each receiver:
- 433 MHz: **17.3 cm**
- 315 MHz: **23.8 cm**

You don't need an antenna for this close-range test.

## Arduino IDE settings

1. Plug the cable into the **ESP32C6** (native USB) port.
2. **Board:** `ESP32C6 Dev Module` (esp32 core by Espressif, version 3.x or 4.x).
3. **Port:** the `/dev/cu.usbmodem…` port that appears for the native port.
4. **USB CDC On Boot:** `Enabled`. Without it, the sketch's output goes to the CH343 port and the native port shows nothing.
5. **Flash Size:** `16MB (128Mb)`.
6. Close the Serial Monitor (it locks the port), then upload `rf_frequency_test.ino`.
7. If the board shows no output after the upload, press **RST** once. It sometimes stays in download mode after an upload.
8. Open the **Serial Monitor at 115200 baud**.

No extra libraries are needed.

## Running the test

1. After boot, wait for the first `[status]` line (it appears every 10 s). These receivers are fairly quiet without a signal: a few hundred edges/s, sometimes 0. Run the self-test (`t`) to prove the 433 MHz receiver and its wiring work.
2. Hold the remote **1–2 m** from the receivers. Press **UP** and hold it for about 1 second.
3. Find the `>>> SIGNAL on ... receiver` block in the output. The receiver named there is your frequency.
4. Press the **same button** two more times.
   - `Same code as the previous press -> FIXED code`: good, the controller can learn this remote.
   - The code differs each time on the same button: **rolling code**. See below.
5. Press **DOWN** and **STOP** as well, and note the code for each one. We will need these codes later.

The on-board RGB LED flashes **blue** when the 433 MHz receiver detects a signal and **green** for the 315 MHz receiver.

### Reading the result

| What you see | Meaning |
|---|---|
| Signal on only one receiver | That receiver's frequency is the remote's frequency. |
| Signal on both receivers | These receivers are not very selective, and at close range both can pick up the remote. Move the remote 3–5 m away. The receiver that still detects it (or shows more identical frames) is the right one. |
| `Could not decode`, with raw timings | The remote is heard, but it uses an encoding this test doesn't decode. Copy the output and send it to me. |
| No signal on either receiver, but edges/s look normal | The remote may use another frequency, such as 868 MHz or 2.4 GHz. Check the label on the back of the remote or inside its battery cover. |
| `NO ACTIVITY` | Check VCC, GND and DATA. Try 5 V with the voltage divider. |

### Shutter remotes with a 64-bit code (A-OK style)

Some shutter remotes send a **long start pulse (~5 ms)** followed by **64 bits** (bit 1 = long HIGH + short LOW, bit 0 = short HIGH + long LOW, ~820 µs per bit). The sketch decodes these separately and prints:

```
>>> REMOTE on 315 MHz receiver: start pulse + 64-bit code
    Code    : 0xA3A31000010043F7
    Bytes   : A3 A3 10 00 01 00 43 F7
    Checksum: OK (3 verified frame(s) of 7)
    Fields  : remote ID A3 10 00, channel 01 00, command 43
```

- **Checksum OK** means the code is exactly right: byte 7 is the sum of bytes 1–6.
- Only the **command** byte changes between buttons. Note which command each button sends.
- One press can send **two** codes in a row (on this remote, UP sends `43` and then `C3`).
- If the remote ID and channel stay the same on every press, it is a **fixed code** and the controller can learn it.
- To **send** these codes with `7`/`8`/`9`, the transmitter must use the **same frequency as the remote**. Your remote is heard by the 315 MHz receiver, so use the **315 MHz transmitter** (marked `R315`) on GPIO 4. The remote IDs and channels are set at the top of the sketch (`REMOTE1`, `REMOTE2`).

### Serial commands

Type a command in the Serial Monitor and press Enter.

| Key | Action |
|---|---|
| `s` | Print receiver status now |
| `r` | Turn the raw pulse dump on or off for every signal |
| `p` | Pulse view: print every frame each receiver outputs, even if it isn't recognised as a signal |
| `t` | 433 MHz self-test: send code `0xC0FFEE` from the transmitter and report PASS / PARTIAL / FAIL |
| `7` | Remote 1 (ID `A3 10 00`): send **UP** (`43`, then release `C3`) from the transmitter on GPIO 4 |
| `8` | Remote 1: send **STOP** (`23`, then release `5A`) |
| `9` | Remote 1: send **DOWN** (`0B`, then release `8B`) |
| `4` | Remote 2 (ID `53 0E 00`): send **UP** (`0B`, then release `8B`) |
| `5` | Remote 2: send **STOP** (`23`, then release `5A`) |
| `6` | Remote 2: send **DOWN** (`43`, then release `C3`) |
| `q` | Turn the 10-second status line on or off |
| `h` | Help |

Each number key sends the button code and then its **release** code, like the remote. Without the release code, the motor treats the button as still held and ignores a new direction until it gets STOP.

## About rolling codes

Most brand shutter motors use rolling (encrypted) codes, for example Somfy RTS, or KeeLoq-based remotes from Nice, Came and Dooya. The code changes on every press, so a cheap receiver cannot simply learn it and reuse it as a command.

If your remote turns out to use rolling codes, the usual fallback is a cheap generic **fixed-code 433 MHz remote** (EV1527 type) for the controller. Your existing remote would stay paired with the motors directly.
