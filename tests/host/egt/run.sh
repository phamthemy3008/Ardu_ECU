#!/usr/bin/env bash
# Build and run the EgtGuard host tests in a temp dir (nothing is written into the repo).
# Usage: tests/host/egt/run.sh        exit code 0 = all PASS
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/egt_host.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
CXX="${CXX:-g++}"
"$CXX" -std=gnu++17 -O2 -Wall -Wextra -Wshadow -Wno-unused-function \
  -o "$TMP/egt_tests" "$HERE"/test_main.cpp "$HERE"/test_decode.cpp "$HERE"/test_readraw.cpp "$HERE"/test_filter.cpp \
  "$HERE"/test_trips.cpp "$HERE"/test_replay.cpp
"$TMP/egt_tests" "$ROOT"
# Without the recorded log folders (partial checkout) the replay is a failed check that names the folder, not a crash.
mkdir "$TMP/nologs"
rc=0; "$TMP/egt_tests" "$TMP/nologs" > "$TMP/nologs.txt" 2>&1 || rc=$?
if [ "$rc" != 1 ] || ! grep -q "missing directory $TMP/nologs/LogFileFromSD" "$TMP/nologs.txt"; then
  echo "FAIL  replay without the log folders: exit $rc (expected 1 and a failed check naming the folder)"; exit 1
fi
echo "PASS  replay without the log folders: failed check naming the folder, exit 1"
