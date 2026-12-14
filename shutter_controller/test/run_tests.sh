#!/bin/sh
# Builds and runs the host unit tests:
#   RF protocol/decoder, shutter position model, configuration, crypto / identity /
#   local protocol (shared vectors), STOP gesture + debounce, Wi-Fi provisioning
#   state machine, LED patterns + paired-app registry.
# ARDUINOJSON_DIR can point to the ArduinoJson library (default: the Arduino sketchbook).
set -e
cd "$(dirname "$0")/.."
OUT="${TMPDIR:-/tmp}/shutter_controller_tests"
AJ="${ARDUINOJSON_DIR:-$HOME/Documents/Arduino/libraries/ArduinoJson}/src"
mkdir -p "$OUT"
FLAGS="-std=c++17 -O2 -Wall -Wextra -Werror"

c++ $FLAGS test/aok_protocol_test.cpp src/rf/AokProtocol.cpp src/core/Hex.cpp -o "$OUT/aok_protocol_test"
c++ $FLAGS test/shutter_test.cpp src/shutter/Shutter.cpp -o "$OUT/shutter_test"
c++ $FLAGS -Wno-unused-parameter -Itest/shim -I"$AJ" test/config_test.cpp src/config/ConfigStore.cpp \
  src/config/Defaults.cpp src/config/PinRules.cpp src/core/Types.cpp src/core/Hex.cpp src/core/LogLevel.cpp \
  src/rf/AokProtocol.cpp src/net/HaEntities.cpp -o "$OUT/config_test"
c++ $FLAGS test/crypto_test.cpp src/core/Sha256.cpp src/identity/SetupCode.cpp src/net/LocalProtocol.cpp \
  -o "$OUT/crypto_test"
c++ $FLAGS test/gesture_test.cpp src/input/StopGesture.cpp -o "$OUT/gesture_test"
c++ $FLAGS test/provisioning_test.cpp src/net/ProvisioningFsm.cpp -o "$OUT/provisioning_test"
c++ $FLAGS -Wno-unused-parameter -Itest/shim test/misc_test.cpp src/ui/LedPattern.cpp src/identity/ClientRegistry.cpp \
  src/core/LogLevel.cpp -o "$OUT/misc_test"

echo "== RF protocol =="
"$OUT/aok_protocol_test"
echo
echo "== Shutter =="
"$OUT/shutter_test"
echo
echo "== Configuration =="
"$OUT/config_test"
echo
echo "== Crypto, identity, local protocol =="
"$OUT/crypto_test"
echo
echo "== STOP gesture =="
"$OUT/gesture_test"
echo
echo "== Provisioning state machine =="
"$OUT/provisioning_test"
echo
echo "== LED patterns, paired apps =="
"$OUT/misc_test"
