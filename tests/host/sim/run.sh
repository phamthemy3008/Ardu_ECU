#!/usr/bin/env bash
# Whole-firmware host simulation of PROJECT_CURRENT/Firmware/ECU_ManualV1 (see README.md).
# Builds the harness twice in a temporary directory (default build and the ArduinoOTA bench build; nothing is written
# into the repository), runs every scenario of both, prints one PASS/FAIL line per scenario and exits non-zero on any
# failure.   Usage: tests/host/sim/run.sh [scenario]   (one scenario: verbose, in every build that has it)
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX="${CXX:-g++}"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/ecu-sim.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

# -w: firmware + Arduino shims are one host translation unit; the firmware's own warnings are checked by the ESP32
# build (arduino-cli --warnings all), not by the host compiler.
FLAGS=(-std=gnu++17 -O1 -w -I "$HERE/shim")
OTA_FLAGS=(-DECU_ENABLE_ARDUINO_OTA=1 '-DECU_OTA_PASSWORD="bench-pass-123"')
echo "== build ($CXX ${FLAGS[*]}): default build + ArduinoOTA bench build (${OTA_FLAGS[*]})"
"$CXX" "${FLAGS[@]}" -o "$TMP/harness" "$HERE/harness.cpp" & b1=$!
"$CXX" "${FLAGS[@]}" "${OTA_FLAGS[@]}" -o "$TMP/harness_ota" "$HERE/harness.cpp" & b2=$!
brc=0
wait "$b1" || brc=1
wait "$b2" || brc=1
if [ "$brc" != 0 ]; then echo "SIM BUILD FAILED"; exit 1; fi

rc=0
run() {   # run <label> <binary>
  echo "== $1"
  if [ -n "${SCENARIO:-}" ] && ! "$2" list | grep -q "^$SCENARIO "; then echo "(no scenario '$SCENARIO' in this build)"; return 0; fi
  "$2" ${SCENARIO:+"$SCENARIO"} || rc=1
}
SCENARIO="${1:-}"
run "default build (ECU_ENABLE_ARDUINO_OTA=0)" "$TMP/harness"
run "ArduinoOTA bench build (ECU_ENABLE_ARDUINO_OTA=1)" "$TMP/harness_ota"
if [ "$rc" = 0 ]; then echo "ALL SIM SCENARIOS PASSED"; else echo "SIM SCENARIOS FAILED"; fi
exit "$rc"
