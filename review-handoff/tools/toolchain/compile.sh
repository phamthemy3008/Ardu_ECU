#!/usr/bin/env bash
# compile.sh <sketch_dir> [build_dir] [extra arduino-cli compile options...]
# Compiles a sketch for the ESP32 Dev Module with the pinned core, same board and warning options as
# .github/workflows/compile-firmware.yml. The image is <build_dir>/<sketch>.ino.bin.
# Example of a build variant (extra preprocessor defines; a string value is written with nested plain quotes):
#   compile.sh <sketch_dir> <build_dir> --build-property 'compiler.cpp.extra_flags=-DNAME=1 "-DTEXT="some text""'
set -euo pipefail
[ $# -ge 1 ] || { echo "usage: compile.sh <sketch_dir> [build_dir] [extra arduino-cli compile options...]" >&2; exit 2; }
SK="$(cd "$1" && pwd -P)"; shift
BUILD=""
if [ $# -ge 1 ] && [ "${1#-}" = "$1" ]; then mkdir -p "$1"; BUILD="$(cd "$1" && pwd -P)"; shift; fi
# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"
BUILD="${BUILD:-$TC/build/$(basename "$SK")}"
mkdir -p "$BUILD"
acli compile --fqbn esp32:esp32:esp32 --warnings all --build-path "$BUILD" --no-color "$@" "$SK"
