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
