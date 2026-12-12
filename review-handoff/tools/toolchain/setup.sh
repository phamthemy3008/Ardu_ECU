#!/usr/bin/env bash
# setup.sh - (re)create a self-contained ESP32 Arduino toolchain in the directory that holds this script.
#
# Do not run it inside the repository (it would put ~2 GB of tools into the working tree):
# use install.sh <target_dir>, which copies these scripts to <target_dir> and runs setup.sh there.
#
#   ./setup.sh                    install core 3.3.11 (default, = the version CI pins)
#   ESP32_CORE=4.0.0 ./setup.sh   install another core version next to it (own data dir)
#
# Idempotent: finished steps are skipped, downloads are cached (dl/ and downloads/),
# so a re-run needs no network as long as those caches are still there.
#
# Network use (first run only): only github.com release assets (arduino-cli, the Arduino
# builtin tools, ESP32 core + xtensa toolchain + esp32-libs + esptool) and
# raw.githubusercontent.com (ESP32 package index). Nothing is fetched from
# downloads.arduino.cc / espressif.github.io / dl.espressif.com, so it also works where
# only GitHub is reachable. Each workaround is described where it is applied.
set -euo pipefail

# shellcheck source=env.sh
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"

# ----------------------------------------------------------------------------- pins
ARDUINO_CLI_VERSION=1.6.0
# identical to the value in the release's own 1.6.0-checksums.txt
ARDUINO_CLI_SHA256=321ee249f44c78053234fec0f36101092bc6021bf24939e15e0cc2449c5ed250

ESP32_INDEX_URL=https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json

# Arduino "builtin" tools: name version strip-components sha256 url
# (sha256 computed from the downloaded GitHub release assets - these releases
#  publish no checksum file; the official package_index.json that carries the
#  official checksums lives on the blocked downloads.arduino.cc)
BUILTIN_TOOLS=(
  "ctags 5.8-arduino11 0 34f3e5fa9c131eabe407d2a86fb5600c3c3fd0aea007c16ae1dbb7e365e52a23 https://github.com/arduino/ctags/releases/download/5.8-arduino11/ctags-5.8-arduino11-x86_64-pc-linux-gnu.tar.bz2"
  "serial-discovery 1.5.2 1 7a95d7386c66c0846fe4aa96b601e72783ae64f541eb2f5edb4fc9e69a04b6d3 https://github.com/arduino/serial-discovery/releases/download/v1.5.2/serial-discovery_v1.5.2_Linux_64bit.tar.gz"
  "mdns-discovery 1.1.0 1 6966f406e5b6e80d82a388706d6d9d8a63d46035d19d1e6b4fb1ebeaf7fea056 https://github.com/arduino/mdns-discovery/releases/download/v1.1.0/mdns-discovery_v1.1.0_Linux_64bit.tar.gz"
  "serial-monitor 0.15.0 1 f1bc9680f2cff08688bc4ccbaf5e9be4ce38aa3f10d40a487a7704c04006f19b https://github.com/arduino/serial-monitor/releases/download/v0.15.0/serial-monitor_v0.15.0_Linux_64bit.tar.gz"
  "dfu-discovery 0.1.2 1 d82649741fd6cbe369d7fe22d290efd7e28e4d6fd0b81b7b1eabff43b495b5f8 https://github.com/arduino/dfu-discovery/releases/download/v0.1.2/dfu-discovery_v0.1.2_Linux_64bit.tar.gz"
)

# ----------------------------------------------------------------------------- helpers
say()  { printf '\n== %s\n' "$*"; }
die()  { printf 'setup.sh: ERROR: %s\n' "$*" >&2; exit 1; }

sha_ok() { [ -s "$1" ] && echo "$2  $1" | sha256sum --check --status; }

# fetch <url> <dest> [sha256]   - cached download, verified if a checksum is given
fetch() {
  local url=$1 dest=$2 sha=${3:-}
  if [ -s "$dest" ] && { [ -z "$sha" ] || sha_ok "$dest" "$sha"; }; then
    printf '  cached    %s\n' "${dest#"$TC"/}"
    return 0
  fi
  mkdir -p "$(dirname "$dest")"
  printf '  download  %s\n' "$url"
  curl --fail --silent --show-error --location --retry 3 --retry-delay 2 \
       --output "$dest.part" "$url" || die "download failed: $url"
  if [ -n "$sha" ] && ! sha_ok "$dest.part" "$sha"; then
    rm -f "$dest.part"
    die "SHA-256 mismatch for $url (expected $sha)"
  fi
  mv -f "$dest.part" "$dest"
}

[ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ] || die "this setup only knows the Linux x86_64 archives"
for t in curl tar sha256sum python3 bash; do
  command -v "$t" >/dev/null || die "required host tool missing: $t"
done

mkdir -p "$TC/bin" "$TC/dl" "$TC/downloads" "$TC/index" "$TC/user/libraries" "$TC/build" "$TC_DATA"

# ----------------------------------------------------------------------------- 1. arduino-cli
say "1/5 arduino-cli $ARDUINO_CLI_VERSION"
cli_tgz="$TC/dl/arduino-cli/arduino-cli_${ARDUINO_CLI_VERSION}_Linux_64bit.tar.gz"
fetch "https://github.com/arduino/arduino-cli/releases/download/v${ARDUINO_CLI_VERSION}/arduino-cli_${ARDUINO_CLI_VERSION}_Linux_64bit.tar.gz" \
      "$cli_tgz" "$ARDUINO_CLI_SHA256"
have_cli="$({ [ -x "$TC_CLI" ] && "$TC_CLI" version 2>/dev/null; } || true)"
case "$have_cli" in
  *"Version: $ARDUINO_CLI_VERSION "*) ;;
  *)
    rm -rf "$TC/dl/arduino-cli/x" && mkdir -p "$TC/dl/arduino-cli/x"
    tar -xzf "$cli_tgz" -C "$TC/dl/arduino-cli/x" --no-same-owner
    install -m 755 "$TC/dl/arduino-cli/x/arduino-cli" "$TC_CLI"
    rm -rf "$TC/dl/arduino-cli/x"
    ;;
esac
"$TC_CLI" version

# ----------------------------------------------------------------------------- 2. config + stub indexes
say "2/5 arduino-cli configuration and stub indexes"
cat > "$TC_CONFIG" <<'EOF'
# arduino-cli configuration of the self-contained ESP32 toolchain (written by setup.sh).
#
# Deliberately almost empty: the directories (data / downloads / user), the build
# cache and the additional board-manager URL are supplied by env.sh through
# ARDUINO_* environment variables. Always run arduino-cli through ./acli or
# ./compile.sh - the bare binary would fall back to ~/.arduino15 and try to
# download indexes from the (blocked) downloads.arduino.cc.
updater:
  enable_notification: false
EOF
# WORKAROUND: arduino-cli downloads package_index.json / library_index.json from
# downloads.arduino.cc on first use ("first update") when they are missing in the
# data directory. Minimal valid stand-ins prevent that; nothing is needed from them.
[ -s "$TC_DATA/package_index.json" ] || printf '{"packages":[]}\n'  > "$TC_DATA/package_index.json"
[ -s "$TC_DATA/library_index.json" ] || printf '{"libraries":[]}\n' > "$TC_DATA/library_index.json"
echo "  $TC_CONFIG"
echo "  $TC_DATA/{package_index.json,library_index.json} (stubs)"

# ----------------------------------------------------------------------------- 3. builtin tools
say "3/5 Arduino builtin tools (hand-installed from GitHub release assets)"
# WORKAROUND: arduino-cli normally installs these from downloads.arduino.cc as listed
# in the official package_index.json. It treats any directory
#   <data>/packages/builtin/tools/<name>/<version>/
# as an installed tool, so they are unpacked there by hand. Only ctags is used by
# `compile` (prototype generation); the others just keep arduino-cli's start-up
# free of "discovery ... not found" warnings.
for entry in "${BUILTIN_TOOLS[@]}"; do
  read -r name ver strip sha url <<<"$entry"
  arc="$TC/dl/builtin/$(basename "$url")"
  dest="$TC_DATA/packages/builtin/tools/$name/$ver"
  fetch "$url" "$arc" "$sha"
  if [ ! -x "$dest/$name" ]; then
    rm -rf "$dest" && mkdir -p "$dest"
    tar -xf "$arc" -C "$dest" --strip-components="$strip" --no-same-owner
    [ -x "$dest/$name" ] || die "builtin tool $name: executable missing after unpacking $arc"
  fi
  printf '  installed builtin:%s@%s\n' "$name" "$ver"
done

# ----------------------------------------------------------------------------- 4. local ESP32 index
say "4/5 local ESP32 package index for core $ESP32_CORE"
if [ ! -s "$TC_INDEX" ]; then
  upstream="$TC/dl/index/package_esp32_index.json"
  # use the cached upstream index if it already knows the requested version
  if ! { [ -s "$upstream" ] && grep -q "/releases/download/${ESP32_CORE}/" "$upstream"; }; then
    rm -f "$upstream"
    fetch "$ESP32_INDEX_URL" "$upstream"
  fi
  # WORKAROUND: the official index is trimmed to exactly one platform release and to the
  # tools a plain-ESP32 (Xtensa) compile needs. Dropped: arduino:dfu-util (only on
  # downloads.arduino.cc), the RISC-V toolchain, both gdb, openocd and the SDK libs of
  # the other SoCs. URLs, sizes and SHA-256 of what is kept are untouched, so
  # arduino-cli still verifies every archive against the official checksums.
  python3 -I - "$upstream" "$ESP32_CORE" "$TC_INDEX" <<'PY'
import json, sys

src, version, dst = sys.argv[1:4]
KEEP = ("esp-x32", "esptool_py", "esp32-libs", "mkspiffs", "mklittlefs")
REQUIRED = ("esp-x32", "esptool_py", "esp32-libs")
HOST = "x86_64-pc-linux-gnu"

with open(src, encoding="utf-8") as fh:
    index = json.load(fh)
packages = [p for p in index["packages"] if p["name"] == "esp32"]
if len(packages) != 1:
    sys.exit("esp32 package not found in " + src)
pkg = packages[0]
releases = [p for p in pkg["platforms"] if p["architecture"] == "esp32" and p["version"] == version]
if len(releases) != 1:
    sys.exit("core version %s not found in %s" % (version, src))
rel = releases[0]

deps = [d for d in rel["toolsDependencies"] if d["packager"] == "esp32" and d["name"] in KEEP]
dropped = [d for d in rel["toolsDependencies"] if d not in deps]
missing = [n for n in REQUIRED if n not in [d["name"] for d in deps]]
if missing:
    sys.exit("core %s does not use the expected tool names (missing: %s) - this script only "
             "knows the 3.3.6+ layout (esp-x32 / esptool_py / esp32-libs)" % (version, ", ".join(missing)))
wanted = {(d["name"], d["version"]) for d in deps}
tools = [t for t in pkg["tools"] if (t["name"], t["version"]) in wanted]
if {(t["name"], t["version"]) for t in tools} != wanted:
    sys.exit("tool entries missing in index for: %s" % sorted(wanted))

rel["toolsDependencies"] = deps
pkg["platforms"] = [rel]
pkg["tools"] = tools
index["packages"] = [pkg]
with open(dst, "w", encoding="utf-8") as fh:
    json.dump(index, fh, indent=2)
    fh.write("\n")

print("  platform  esp32:esp32@%s  %s" % (rel["version"], rel["url"]))
for t in tools:
    urls = [s["url"] for s in t["systems"] if s["host"] == HOST]
    print("  keep      esp32:%s@%s  %s" % (t["name"], t["version"], urls[0] if urls else "NO %s BUILD" % HOST))
    if not urls:
        sys.exit("no %s build of %s" % (HOST, t["name"]))
print("  dropped   " + ", ".join("%s:%s@%s" % (d["packager"], d["name"], d["version"]) for d in dropped))
PY
else
  echo "  present   ${TC_INDEX#"$TC"/}"
fi

# ----------------------------------------------------------------------------- 5. core + tools
say "5/5 esp32:esp32@$ESP32_CORE (downloaded, checksum-verified and unpacked by arduino-cli itself)"
if [ ! -f "$TC_PLATFORM/boards.txt" ]; then
  # (progress-bar lines are filtered out of the output)
  acli core install "esp32:esp32@$ESP32_CORE" --no-color 2>&1 | tr '\r' '\n' \
    | { grep -v -E '^[[:space:]]*$|[0-9.]+ ?(B|KiB|MiB|GiB) / ' || true; } \
    || die "arduino-cli core install failed"
  [ -f "$TC_PLATFORM/boards.txt" ] || die "core install did not produce $TC_PLATFORM"
else
  echo "  present   ${TC_PLATFORM#"$TC"/}"
fi

# ----------------------------------------------------------------------------- summary
say "installed"
acli core list
for gxx in "$TC_DATA"/packages/esp32/tools/esp-x32/*/bin/xtensa-esp32-elf-g++; do
  if [ -x "$gxx" ]; then "$gxx" --version | sed -n 1p; fi
done
for d in "$TC_DATA"/packages/*/tools/*/*/; do
  d=${d%/}; printf '  tool %s\n' "${d#"$TC_DATA"/packages/}"
done
printf '\nsetup.sh: OK - compile with:  %s/compile.sh <sketch_dir>\n' "$TC"
