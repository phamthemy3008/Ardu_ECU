# env.sh - common environment of the self-contained ESP32 Arduino toolchain (see setup.sh).
#
# Sourced (not executed) by setup.sh, compile.sh and acli.
#
# Everything lives under the directory that contains this file ("$TC").
# arduino-cli is kept from touching anything outside of it:
#   * HOME and TMPDIR are redirected into $TC
#   * every arduino-cli directory is set through an ARDUINO_* environment
#     variable (these override arduino-cli.yaml, and because they are derived
#     from the location of this file the tree keeps working if it is moved)
#
# Select another installed core version with:  ESP32_CORE=<version> ./compile.sh ...

TC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"

# arduino-esp32 core version: the one .github/workflows/compile-firmware.yml pins (ESP32_CORE).
ESP32_CORE_DEFAULT=3.3.11
ESP32_CORE="${ESP32_CORE:-$ESP32_CORE_DEFAULT}"

TC_CLI="$TC/bin/arduino-cli"
TC_CONFIG="$TC/arduino-cli.yaml"
TC_DATA="$TC/data/esp32-$ESP32_CORE"                               # directories.data (one per core version)
TC_INDEX="$TC/index/package_esp32_${ESP32_CORE}_local_index.json"  # trimmed copy of the official ESP32 index
TC_PLATFORM="$TC_DATA/packages/esp32/hardware/esp32/$ESP32_CORE"

# do not let stray variables of the calling shell redirect arduino-cli
unset ARDUINO_DATA_DIR ARDUINO_DOWNLOADS_DIR ARDUINO_SKETCHBOOK_DIR \
      ARDUINO_DIRECTORIES_BUILTIN_LIBRARIES ARDUINO_SKETCH_ALWAYS_EXPORT_BINARIES

export HOME="$TC/home"
export TMPDIR="$TC/tmp"
export ARDUINO_DIRECTORIES_DATA="$TC_DATA"
export ARDUINO_DIRECTORIES_DOWNLOADS="$TC/downloads"
export ARDUINO_DIRECTORIES_USER="$TC/user"
export ARDUINO_BUILD_CACHE_PATH="$TC/build-cache"
export ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS="file://$TC_INDEX"
export ARDUINO_UPDATER_ENABLE_NOTIFICATION=false
mkdir -p "$HOME" "$TMPDIR"

# arduino-cli with the toolchain-local configuration
acli() { "$TC_CLI" --config-file "$TC_CONFIG" "$@"; }
