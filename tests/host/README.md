# Host tests (no ESP32 needed)

These suites build the firmware modules (or the whole sketch with Arduino shims) with the host C++ compiler and run
them on a PC. Nothing is written into the repository (every suite builds in a temporary directory).

**What they prove and what they do not**: every result below comes from simulation with modelled hardware and
synthetic signals (RPM pulse trains, MAX31855 frames, UART timing). None of it has run on the real ECU board, sensor
or engine. The bench dry run (`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`) is the first step on hardware.

## Run everything

    bash tests/host/run.sh          # from the repository root; exit 0 = every suite passed

Runs every `tests/host/<suite>/run.sh` (today: `egt`, `rpm`, `sim`) and prints one PASS/FAIL line per suite. A suite
that runs longer than `HOST_SUITE_TIMEOUT` seconds (default 1200, 0 = no limit) is stopped and counts as failed. CI runs
this script before it compiles the firmware (`.github/workflows/compile-firmware.yml`). On a 4-CPU machine the whole
run takes a few minutes; the simulation sweep forks about 3000 cases.

## Suites

| Suite | What it covers | Run alone |
|---|---|---|
| `egt/` | `EgtGuard.h`: frame decoding, bit-banged read, glitch filter, E02 / E03 rules, replay of the recorded SD logs in `LogFileFromSD/` (without that folder the replay is one failed check that names the folder) | `bash tests/host/egt/run.sh` |
| `rpm/` | `RpmV2.h`: `rpm_tests` (measurement), `policy_tests` (E06 / E07 / W07 / W08 / trust / pair rules, INFO rows for accepted limits), `concurrency_test` (ISR thread against `update()`, also under ThreadSanitizer when available) | `bash tests/host/rpm/run.sh [threads]` |
| `sim/` | the whole sketch `ECU_ManualV1.ino` in a host simulation, built twice (default build and ArduinoOTA bench build); see [sim/README.md](sim/README.md) | `bash tests/host/sim/run.sh [scenario]` |

Options:
- `RPM_TEST_TIMEOUT` (seconds, default 600) limits each RPM test binary; a binary that does not finish is reported as
  `TIMEOUT` (exit 3), separately from a failed check (exit 1).
- `RPM_POLICY_ONLY=name,name` runs only the named policy tests.
- `RPM_POLICY_SKIP_INFO=1` skips the policy groups whose rows are all INFO (`mutate.sh` sets it; a normal run prints them).
- `tests/host/sim/run.sh <scenario>` runs one scenario verbosely in every build that has it.
- `SIM_UART_ALL=1` switches the UART timing model on for every simulation scenario. Three scenarios then fail by design:
  `tel_help_cfg`, `cmd_deferred_nvs` and `rpm_rpmfilter_clamp` send their commands back to back without waiting for the
  serial output to drain, so under the timing model some of their lines are refused `ERR:REFUSED|BUSY` as the firmware
  intends (115/118 is the expected result in that mode).

## Mutation check of the RPM module (not part of `run.sh`)

    MUTATE_JOBS=2 bash tests/host/rpm/mutate.sh [mutant-id ...]

Seeds 187 defects into a copy of `RpmV2.h` one at a time and checks that the RPM tests catch each one (KILLED). It
takes about 70 minutes with `MUTATE_JOBS=2` on a 4-CPU machine. Survivors that no policy requirement can distinguish
are listed in the script's `ACCEPTED` table with their reason. `MUTATE_TIMEOUT` (seconds, default 600) limits one run;
`MUTATE_ALL=1` runs both test binaries for every mutant. Exit status 1: an unexpected survivor or an INVALID /
INCONCLUSIVE mutant; 2: the unmodified header fails.

## Dashboard and server checks (in `review-handoff/`)

- Dashboard harness: `review-handoff/web/harness/` (headless Chromium through Playwright, loads the real
  `PROJECT_CURRENT/Tools/index.html` offline). `node run_all.js` runs every scenario (about 12-13 minutes), `node
  sNN_name.js` one scenario; `node mask_fuzz.js` checks the console masking of `set wifi` against the firmware's parse.
  See its README for set-up.
- Server check: `review-handoff/server/check.sh --slow` runs the server checks on localhost only (the AI service is
  replaced by a local mock).

## Results at the current commit (clean clone)

| Item | Result |
|---|---|
| `bash tests/host/run.sh` | 3 suites passed |
| `rpm_tests` | 49 PASS / 0 FAIL / 1 INFO |
| `policy_tests` | 105 PASS / 0 FAIL / 19 INFO |
| Firmware simulation | 118/118 scenarios in both builds |
| `mutate.sh` | 187 mutants |
| Dashboard harness | 1009 checks / 0 failed in 37 scenarios |
| Server check | 469 passed / 0 failed (1 skipped on a machine without IPv6) |
| ESP32 compile (core 3.3.11, `--warnings all`) | 0 warnings; image 1,229,200 B (default build), 1,282,416 B (bench build with ArduinoOTA); app partition 1,310,720 B |
