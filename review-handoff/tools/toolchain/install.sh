#!/usr/bin/env bash
# install.sh <target_dir> - install the ESP32 build toolchain (arduino-cli + pinned core) into <target_dir>.
# <target_dir> must be outside the repository. Afterwards: <target_dir>/compile.sh <sketch_dir> [build_dir]
set -euo pipefail
[ $# -eq 1 ] || { echo "usage: install.sh <target_dir outside the repository>" >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
mkdir -p "$1"
T="$(cd "$1" && pwd -P)"
TOP="$(git -C "$HERE" rev-parse --show-toplevel 2>/dev/null || true)"
if [ -n "$TOP" ]; then
  case "$T/" in "$TOP/"*) echo "install.sh: <target_dir> must be outside the repository ($TOP)" >&2; exit 2;; esac
fi
cp -p "$HERE/env.sh" "$HERE/setup.sh" "$HERE/acli" "$HERE/compile.sh" "$T/"
chmod +x "$T/setup.sh" "$T/acli" "$T/compile.sh"
exec bash "$T/setup.sh"
