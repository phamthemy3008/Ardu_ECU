# WORK ORDER r2-fw-main  (round 2, main sketch + its simulation + two small EGT test items)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`, `tests/host/sim/**`, `tests/host/run.sh`,
and for items 9 and 10 only `tests/host/egt/**`.
YOU MUST NOT EDIT: `RpmV2.h`, `tests/host/rpm/**` (another engineer is editing them at the same time), `EgtGuard.h`
(if item 2 or 9 seems to need a change there, describe it under open_issues), dashboard, server, docs.

BINDING TEXT FOR THIS ROUND: the LEAD DECISIONS below (they take the place of the curated file for these items) and
SPEC addendum A15. Everything decided before stays binding (`fix/review2/curated-final-fw.md`, SPEC incl. A14).
Read first: the independent verifiers' reports `fix/review2/reverify-fw-main-a.md`, `reverify-fw-main-b.md`,
`reverify-fw-egt.md`, their structured results `fix/notes/reverify-fw-*.result.json` (new_defects), and their
experiments: `fix/review2/work/reverify-fw-main-a/` (`tree/tests/host/sim/reverify.inc` with `btnperiodic`, `esccal`,
`altflood`, `row3`, `pumpraise`; `mut/mut.py`, `mut/mut_result.txt`), `fix/review2/work/reverify-fw-main-b/`
(`scenarios_rv.inc`: `rv_d_url_after_reboot`, `rv_v3_loadcfg_pending`, `rv_nourl_nowifi`), `fix/review2/work/
reverify-fw-egt/` (`tree` with scenario `rv_e03u_lowpair`, `tree2` = prototype of item 2, `mut/`).
Round-1 notes of the sketch: `fix/notes/X-fw-main-a.md`, `X-fw-main-b.md`.

Work through the items in this order (1 and 2 first - they are the safety items):

1. (MEDIUM) E-stop button in the supervisor tick: no false stop from interference, no phantom hold.
   Now: `supervisorTick()` reads the pin once per 50 ms tick and cuts fuel after two LOW ticks; LOW pulses whose
   period is close to a divisor of 50 ms (the verifier's 9970/500 us, 500.01/50 us, 9990/200 us, 10010/100 us) stop a
   running engine although loop() runs normally - the 30 ms loop debounce never did. `buttonSupervisorCut()` then
   copies one raw read into `btnStable`, so continuing pulses read as a 3 s hold: EV:A05, ALL-OFF, purge cancelled.
   LEAD DECISION - the supervisor path is a fall-back for a loop that does not service the button, nothing more:
   a. The supervisor may cut on the button only while `updateButton()` has not run for more than
      BTN_DEBOUNCE_MS + 10 ms (a time stamp written by updateButton(), read in the tick). While loop() services the
      button, the loop debounce (30 ms continuous LOW) is the only button path - exactly as before this change-set.
      LOW samples are still counted all the time, so a press that begins shortly before a stall is not lost.
   b. One tick counts as LOW only when several reads spread over about 150-200 us are all LOW (for example 4 reads);
      any HIGH read resets the count. Two consecutive LOW ticks are still required. Keep "LOW since boot needs a
      release first". The tick stays short (it runs in the timer task): no waiting beyond those reads.
   c. `buttonSupervisorCut()` reports the press once (cause BUTTON, one E-STOP report) and does NOT write the raw
      level into `btnStable`: the press / release / 3 s hold decisions stay with the loop debounce. A press that the
      loop debounce accepts within 300 ms after the supervisor's report is the same press: no second report, but the
      hold timer starts so that holding the button for 3 s still gives ALL-OFF.
   Tests (sim, deterministic, FAIL-able): (i) loop running normally, engine on fuel, 20 s of each of the four pulse
   trains above -> no cut, no EV line, fuel stays on (fails on the committed sketch); (ii) injected stall with
   pulses of 50 us and 100 us placed exactly on consecutive supervisor ticks -> no cut; (iii) the existing acceptance
   stays: presses of 100 ms and 300 ms inside a 700 ms stall cut fuel within 150 ms of the press, exactly one report;
   a press that begins 20 ms before the stall is cut as well; held at boot is ignored; (iv) supervisor cut followed
   by continuing 9970/500 us pulses -> no EV:A05 within 6 s and a running purge is not cancelled; (v) a real hold of
   3.2 s that starts inside a stall still gives EV:A05; (vi) mutants: one-sample cut (the verifier's B2), no gate
   on the loop service time, raw copy into btnStable - each killed. If the sim's pin model cannot place reads with
   sub-millisecond precision, extend the harness minimally and say how.
   Residual to list under open_issues for the docs owner: during a loop stall, interference whose LOW pulses are
   longer than the read spread and line up with two ticks can still stop the engine.

2. (LOW, safety) An E03 trip must not trust the EGT value it has just rejected.
   Now: the no-confirmed-sample rule fires while a provisional sample still makes `egt.ok` true; `emergencyStop("E03")`
   asks `thermalReason()`, which believes a wrong low value -> EV:A04, no cooling purge on a hot engine (the
   verifier's `rv_e03u_lowpair`: true 700 C, pattern FFFFFHLHLHLL with L = 40 C).
   LEAD DECISION: for the cause E03 the purge decision treats the EGT as invalid (E03 needs fuel on, so the history
   term is true and the purge row of the A14 a table applies); the report line for this cause is `EV:A03|EGT=ERR`
   (or `EV:A03|START=<us>` when the starter was running, as today). `egtSeenHot` / `outputsEverOn` logic unchanged;
   the purge END logic (valid EGT below 80 C for 5 s, or the time limit) is not changed in this round.
   Tests: the low-pair scenario purges (starter at the purge speed, purge timer armed); the high-pair control and
   every existing E03 / estop-table scenario unchanged; a mutant that removes the rule is killed.

3. (LOW) ESC calibration is not "fuel or igniter energised": `outputsEverOn` is set from `tripFuelOn() || ignCmd`
   (A12: the valves are forced closed during `esccal`). Test: thermocouple unplugged on a power-on boot, `esccal
   start`, 6 s, `estop` -> EV:A04, starter never above the safe value; an estop DURING the calibration ends it the
   same way; the existing calibration scenarios unchanged.

4. (LOW) The stored OTA URL is migrated once, and only the historic default.
   LEAD DECISION: clear the URL only when it is the earlier default file - prefix `https://raw.githubusercontent.com/`,
   a path segment `/Adru_ECU/` or `/Ardu_ECU/`, and the exact tail `/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin`
   - and only (i) when loading from NVS while a one-shot NVS key says the migration has not run yet (set the key on the
   first boot of this firmware whether or not something was cleared), or (ii) in a file imported with `loadcfg`.
   `set ota url` keeps what the operator typed, also across boots. No account name in the source. Tests: set such a
   URL, reboot twice -> kept; NVS with the old default (both spellings) and no key -> cleared once with the one notice
   line and written back once; `loadcfg` of a file with the old default -> cleared; adapt `ota_url_typo` and
   `tel_cfg_repair` only as far as this decision changes them (list each changed expectation with the reason).

5. (LOW) `ota check` with an empty URL answers `EV:OTA_ERR|NO_URL` also when WiFi is off (test the URL before WiFi in
   the check path, as `ota confirm` does). Test for both commands, WiFi on and off.

6. (LOW) `sdLogUsed()` / `sdPickLogSlot()` probe with a local buffer; `sdLogPath` is written only when the final name
   is known (`sdStartFile` / `initSdLogging`), so `sdstatus` never shows a probe name. No behaviour change otherwise.

7. (LOW) Floods of DIFFERENT stop commands (`estop` / `alloff` alternating, five different stop words, `estop` /
   `status`): loop passes of 30-42 ms and lost RX bytes; fuel and igniter are off after the first line, no E05 / E04.
   LEAD DECISION: accepted as bounded for abnormal input. Do the cheap part only: every EV line of a stop handler is
   one write (no println pair) where that is a one-line change; correct the source comment that says one pass prints
   "at most a few" lines; pin the bound with a test (mixed flood: outputs off after the first line and before its
   first serial write, no E05 / E04 / reset, longest pass <= 60 ms in both availableForWrite modes) and report the
   measured numbers. No new limiter.

8. Test gaps the verifiers proved with surviving mutants - add FAIL-able cases, no code change expected:
   G5 (per-pass RX bound: a mixed flood checks the bound), G7 (`estop` / `starter 1300` / `estop` in one pass -> two
   EV lines), G13 (`pump <higher>` while TX is busy -> ERR:REFUSED|BUSY and pump target unchanged), G16 (an ERR / EV
   line right after non-essential output near the limit never waits), T2 (TRIP2 of a code other than E04 with a
   running starter -> no purge timer), E7 (button press with a cold running starter -> starter kept, PURGE=0), M5
   (`loadcfg` alone that changes the URL while an update is pending: a few ms later no pending window, exactly one
   EV:OTA_CANCELED, telemetry OTA=OFF, and only then `ota confirm` -> nothing flashed).

9. (tests/host/egt) Pin the latch of the UNCONFIRMED E03: after that trip keep fuel on and feed steady good frames -
   `e03()` stays true and `e03Text()` stays "UNCONFIRMED" until fuel goes off (the verifier's mutant V6 must die).

10. (tests/host/egt) `test_replay.cpp` must not crash when `LogFileFromSD/` or `PROJECT_CURRENT/Docs/BringUp_Logs/` is
    missing: a clear failed check that names the missing directory (exit code still non-zero).

RULES: outputs first - no item may add a path that energises fuel or igniter or delays a stop. No protocol string
changes except the ones named above; list every changed string and every changed test expectation.
SUITES: while working use single sim scenarios. At the end run ONCE: the CI-toolchain compile in BOTH builds (default
and bench `-DECU_ENABLE_ARDUINO_OTA=1` with a placeholder password define on the command line; 0 warnings; the bench
image must stay at or below 1,290,000 B - now 1,280,482 B - and the RPM engineer needs part of that room, so report
your own delta against the committed sketch with the committed `RpmV2.h`), the complete `tests/host/run.sh`, and the
whole sim with `SIM_UART_ALL=1` (with and without the cap) - the same 3 known refusal failures as before, nothing new.
If the rpm suite or an RPM-related sim scenario fails at that moment, the RPM engineer may be mid-edit: wait 3
minutes, re-run once, then check with the committed header (`git show HEAD:PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h`
into a scratch copy) before you conclude anything.
Notes file: `fix/notes/X-r2-fw-main.md`.
