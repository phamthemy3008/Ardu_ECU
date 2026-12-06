#!/usr/bin/env bash
# Run every host test suite (tests/host/<suite>/run.sh) from the repository root.
# Usage: bash tests/host/run.sh        exit code 0 = every suite passed (or no suite exists yet)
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

passed=()
failed=()
for s in "${suites[@]}"; do
  name="$(basename "$(dirname "$s")")"
  echo "=== host tests: $name ==="
  if (cd "$ROOT" && bash "$s"); then
    passed+=("$name")
    echo "=== $name: PASS ==="
  else
    rc=$?
    failed+=("$name")
    echo "=== $name: FAIL (exit $rc) ==="
  fi
done

echo "Host tests: ${#passed[@]} suite(s) passed${passed[*]:+ (${passed[*]})}, ${#failed[@]} failed${failed[*]:+ (${failed[*]})}"
if [ "${#failed[@]}" -ne 0 ]; then
  error "host test suite(s) failed: ${failed[*]}"
  exit 1
fi
exit 0
