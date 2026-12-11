#!/usr/bin/env bash
# Run every host test suite (tests/host/<suite>/run.sh) from the repository root.
# Usage: bash tests/host/run.sh        exit code 0 = every suite passed (or no suite exists yet)
# A suite that runs longer than HOST_SUITE_TIMEOUT seconds (default 1200, 0 = no limit) is stopped and counts as failed.
set -o pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"

note()  { if [ "${GITHUB_ACTIONS:-}" = "true" ]; then echo "::notice::$*"; else echo "NOTICE: $*"; fi; }
error() { if [ "${GITHUB_ACTIONS:-}" = "true" ]; then echo "::error::$*"; else echo "ERROR: $*"; fi; }

shopt -s nullglob
suites=("$HERE"/*/run.sh)
shopt -u nullglob

if [ "${#suites[@]}" -eq 0 ]; then
  note "no host test suites found (tests/host/*/run.sh) - nothing to run"
  exit 0
fi

limit="${HOST_SUITE_TIMEOUT:-1200}"
case "$limit" in ''|*[!0-9]*) error "HOST_SUITE_TIMEOUT must be a number of seconds (got '$limit')"; exit 2 ;; esac
limiter=()
if [ "$limit" -gt 0 ]; then
  if command -v timeout >/dev/null 2>&1; then limiter=(timeout --kill-after=10 "$limit")
  else note "'timeout' not found - suites run without a time limit"; fi
fi

passed=()
failed=()
for s in "${suites[@]}"; do
  name="$(basename "$(dirname "$s")")"
  echo "=== host tests: $name ==="
  if (cd "$ROOT" && "${limiter[@]}" bash "$s"); then
    passed+=("$name")
    echo "=== $name: PASS ==="
  else
    rc=$?
    failed+=("$name")
    if [ "${#limiter[@]}" -gt 0 ] && { [ "$rc" -eq 124 ] || [ "$rc" -eq 137 ]; }; then
      echo "=== $name: FAIL (stopped after the ${limit} s limit) ==="
    else
      echo "=== $name: FAIL (exit $rc) ==="
    fi
  fi
done

echo "Host tests: ${#passed[@]} suite(s) passed${passed[*]:+ (${passed[*]})}, ${#failed[@]} failed${failed[*]:+ (${failed[*]})}"
if [ "${#failed[@]}" -ne 0 ]; then
  error "host test suite(s) failed: ${failed[*]}"
  exit 1
fi
exit 0
