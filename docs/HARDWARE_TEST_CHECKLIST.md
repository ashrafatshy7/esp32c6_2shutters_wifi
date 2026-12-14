# Hardware test checklist

## Already verified without hardware

| Area | How | Result |
|---|---|---|
| Firmware compiles for ESP32-C6 (core 4.0.0, 16 MB, app3M partition) | `arduino-cli compile` | builds, about 1.59 MB (50 %), no warnings from the sketch |
| STOP gesture timing: holds of 3, 4.99, 5, 5.001, 7, 9.9, 10, 15 s; one button; staggered presses; partial release; held at boot; bounce; glitches; `millis()` overflow | `shutter_controller/test/gesture_test.cpp` | pass |
| Provisioning state machine: EZ success, lost ack, timeout → AP → restore, no fallback, wrong password, invalid data, AP retry, deadline, cancel, reconnect backoff, overflow | `test/provisioning_test.cpp` | pass |
| SHA-256 / HMAC, setup code, derivations, protocol MACs and frames (firmware) | `test/crypto_test.cpp` + shared vectors | pass |
| Same derivations, MACs and frames in the app | `app/src/__tests__` + the same vectors | pass |
| App: handshake, forged frames, replays, claim with a fake device, EZ / AP / claim flows, fallback, error mapping | Jest | pass |
| App type check | `npm run typecheck` | pass |
| LED patterns, paired-app registry, RF, shutter model, configuration | firmware host tests | pass |

Everything below needs the board, the relays (motors optional at first), and phones.
Record the phone models and OS versions. Use a 2.4 GHz network.

## 1. Safety first (relays without motors)

- [ ] Relay polarity settings match each relay module (see the firmware README) before any motor is connected.
- [ ] Press UP then DOWN quickly on one shutter: the UP relay drops, both stay off for the reverse delay, then DOWN. Never both on (check the relay LEDs, or a meter).
- [ ] Hold both STOP buttons: both shutters stop **immediately** at press, before any timing starts.
- [ ] During EZ mode and AP mode, no relay switches unless a button, remote or app command asks for it.
- [ ] Power-cycle during a movement: after boot no relay is on.

## 2. STOP gesture (with a stopwatch; watch the LED)

| Hold both STOP | Expected | Pass |
|---|---|---|
| 3 s, release | normal stop only, no LED change, Wi-Fi untouched | [ ] |
| 5 s | LED fast white blink at 5 s | [ ] |
| 5 s → release at ~5.5 s | EZ mode (fast cyan blink) | [ ] |
| 7 s, release | EZ mode | [ ] |
| 9.9 s, release | EZ mode | [ ] |
| 10 s, keep holding | AP mode starts at 10 s without releasing (slow blue blink); nothing more happens on release | [ ] |
| 15 s, release | AP mode (started at 10 s), not restarted | [ ] |
| one STOP held 12 s | only that shutter stops; no mode change | [ ] |
| first STOP, the second 2 s later | the gesture counts from the second press | [ ] |
| release one button at 6 s, keep the other | gesture cancelled; nothing starts | [ ] |
| hold both, release both, press both again at once | a new gesture only after both were released | [ ] |
| UP pressed while the same shutter's STOP is held | ignored | [ ] |

After each EZ / AP test: positions, travel times, names, remotes and paired apps are unchanged (`status`, `config`, `clients` on the console).

## 3. EZ mode (ESPTouch V2)

Android phone, and an iPhone **with** the multicast entitlement (without it, expect a timeout and the AP offer).

- [ ] Add device → type the device ID and setup code → EZ mode → gesture 5 s, release → stages complete in order; the device appears with live state.
- [ ] Serial log never shows the Wi-Fi password, the setup code or any key.
- [ ] Wrong Wi-Fi password: device reports failure; the app ends with an error (timeout or wrong password) and offers AP mode; the previously saved network still works after the timeout.
- [ ] Device not in EZ mode: app times out after about 70 s and offers AP mode; tapping it goes to AP mode **without retyping the password**.
- [ ] A second controller in EZ mode at the same time does not join (different key).
- [ ] 60 s without a phone: falls back to AP mode once (if enabled), then restores the old network after the AP timeout. No loop.
- [ ] 5 GHz-only network: the app warns on Android; the device does not join; error is clear.

## 4. AP mode (SoftAP + Security 2)

- [ ] AP `SmartHome-C6-XXXX` is WPA2 (the phone asks for a password; joining with a wrong one fails).
- [ ] iOS: the system "Join" prompt appears; after setup the phone is back on the home Wi-Fi and the device network is gone from the list.
- [ ] Android: the "connect to device" sheet appears; after setup the phone uses the home Wi-Fi for the internet again (open a web page).
- [ ] A wrong setup code (type the code of another device) fails at "Opening an encrypted session".
- [ ] A network the device cannot see → "cannot see this network".
- [ ] Wrong password → "check the password"; retry with the right one in the same AP session works.
- [ ] 5 minutes without a phone: AP closes, the previous network is used again.
- [ ] Setup page without the app: join with the *AP password* from `pairing`, open `http://192.168.4.1/`, save Wi-Fi → joins.

## 5. Pairing and ownership

- [ ] A new device can be claimed by the first phone (no setup needed if it is already on Wi-Fi: "Already on my Wi-Fi").
- [ ] A second phone cannot claim it while the pairing window is closed ("paired with another phone" in Discovery; claim fails with the explanation).
- [ ] First phone → Device settings → *Allow another phone* → second phone can add it within the window.
- [ ] Remove the second phone from the first: its session closes at once; it shows "Needs pairing".
- [ ] 6 wrong setup codes in a row → "Too many attempts", accepted again after 2 minutes.
- [ ] Factory reset (BOOT 10 s): the phone shows "Needs pairing"; the same setup code still works.

## 6. Control and sync

- [ ] Open / stop / close per shutter and for "all", from Home, Device, Room, Shutter Control.
- [ ] Drag to 40 %: the shutter stops near 40 % of its travel; the app shows "estimated".
- [ ] Physical buttons and the RF remote update the app within about a second.
- [ ] Two phones at once: both show the same state; commands from either work.
- [ ] Double-tap a button quickly: the command is sent once.
- [ ] Router restart: device shows "Wi-Fi failed" LED, reconnects by itself; the app reconnects without user action.
- [ ] DHCP gives the device a new address: the app finds it again (mDNS / scan).
- [ ] Phone on mobile data only: devices show offline; buttons and remotes keep working on the device.
- [ ] Home Assistant (if MQTT configured) and the app control the device at the same time.

## 7. App quality

- [ ] iPhone and iPad (portrait and landscape), an Android phone.
- [ ] Light and dark; switching while open.
- [ ] Hebrew and Arabic: layout mirrored after the restart prompt; numbers, chevrons and the shutter drag still correct.
- [ ] VoiceOver / TalkBack: buttons have labels; the shutter is adjustable (swipe up / down).
- [ ] Kill and reopen: devices, rooms and settings are kept; the Wi-Fi password is not prefilled.
