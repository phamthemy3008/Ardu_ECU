#!/usr/bin/env bash
# Host tests for PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h
# Builds into a temporary directory (nothing is written into the repository), runs everything, prints a PASS/FAIL
# table and exits non-zero on any failure.   Usage: tests/host/rpm/run.sh [threads]
# Every test binary runs under a time limit (RPM_TEST_TIMEOUT seconds, default 600); a binary that does not finish is
# reported as TIMEOUT (exit 3), separately from a failed check (exit 1).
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

rc=0; to=0
LIMIT="${RPM_TEST_TIMEOUT:-600}"
runT() {                                  # runT <name> <command...>: run with the time limit, record FAIL / TIMEOUT
  local name="$1" r=0; shift
  if command -v timeout >/dev/null 2>&1; then timeout "$LIMIT" "$@" || r=$?; else "$@" || r=$?; fi
  if [ "$r" = 124 ]; then echo "TIMEOUT $name: no result within $LIMIT s"; to=1; elif [ "$r" != 0 ]; then rc=1; fi
}
echo "== concurrency (ISR thread vs update(), critical-section hooks mapped to a mutex, ISR lead bounded)"
runT concurrency "$TMP/concurrency_test"
if [ "$TSAN" = 1 ]; then
  echo "== concurrency under ThreadSanitizer (free-running threads, race check)"
  runT concurrency_tsan env TSAN_OPTIONS="halt_on_error=1 exitcode=66" "$TMP/concurrency_tsan" --free
else
  echo "C01b SKIP ThreadSanitizer not available"
fi
echo "== scenarios"
runT rpm_tests "$TMP/rpm_tests" ${1:+"$1"}
echo "== policy (ambiguous trains, trust, duty, pulse loss, E07, storm guard, fuel gating, rule boundaries, wraps)"
runT policy_tests "$TMP/policy_tests" ${1:+"$1"}
if [ "$rc" != 0 ]; then echo "RPM HOST TESTS FAILED"; exit 1; fi
if [ "$to" != 0 ]; then echo "RPM HOST TESTS TIMED OUT"; exit 3; fi
echo "ALL RPM HOST TESTS PASSED"
exit 0
