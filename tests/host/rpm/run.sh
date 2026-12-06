#!/usr/bin/env bash
# Host tests for PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h
# Builds into a temporary directory (nothing is written into the repository), runs everything, prints a PASS/FAIL
# table and exits non-zero on any failure.   Usage: tests/host/rpm/run.sh [threads]
# mutate.sh (not run here) checks that the tests kill seeded defects of the module.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CXX="${CXX:-g++}"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/rpmv2-host.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

FLAGS=(-std=gnu++17 -O2 -Wall -Wextra -Werror -Wshadow -pthread)
echo "== build ($CXX ${FLAGS[*]})"
"$CXX" "${FLAGS[@]}" -o "$TMP/rpm_tests" "$HERE/rpm_tests.cpp"
"$CXX" "${FLAGS[@]}" -o "$TMP/policy_tests" "$HERE/policy_tests.cpp"
"$CXX" "${FLAGS[@]}" -o "$TMP/concurrency_test" "$HERE/concurrency_test.cpp"
TSAN=0
if "$CXX" -std=gnu++17 -O1 -g -fsanitize=thread -pthread -o "$TMP/concurrency_tsan" "$HERE/concurrency_test.cpp" 2>/dev/null \
   && "$TMP/concurrency_tsan" --probe >/dev/null 2>&1; then TSAN=1; fi

rc=0
echo "== concurrency (ISR thread vs update(), critical-section hooks mapped to a mutex)"
"$TMP/concurrency_test" || rc=1
if [ "$TSAN" = 1 ]; then
  echo "== concurrency under ThreadSanitizer"
  TSAN_OPTIONS="halt_on_error=1 exitcode=66" "$TMP/concurrency_tsan" || rc=1
else
  echo "C01b SKIP ThreadSanitizer not available"
fi
echo "== scenarios"
"$TMP/rpm_tests" ${1:+"$1"} || rc=1
echo "== policy (ambiguous trains, trust, duty, pulse loss, E07, storm guard, fuel gating, rule boundaries, wraps)"
"$TMP/policy_tests" ${1:+"$1"} || rc=1
if [ "$rc" = 0 ]; then echo "ALL RPM HOST TESTS PASSED"; else echo "RPM HOST TESTS FAILED"; fi
exit "$rc"
