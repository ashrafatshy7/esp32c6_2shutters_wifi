#!/bin/sh
# Builds and runs the host unit tests:
#   RF protocol/decoder, shutter position model, configuration.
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

echo "== RF protocol =="
"$OUT/aok_protocol_test"
echo
echo "== Shutter =="
"$OUT/shutter_test"
echo
echo "== Configuration =="
"$OUT/config_test"
