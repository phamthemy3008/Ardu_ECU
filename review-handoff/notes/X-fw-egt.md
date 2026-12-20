# X-fw-egt - EGT module fixes after the final review (owner: EgtGuard.h, tests/host/egt/**)

Work dir for experiments: SCR/fix/work-xegt/
  runexp.sh <header> <outdir>  builds + runs the verifier's experiments (copied from review2/work/fw-egt-v) against a header
  before/  = repo header at c293472 (byte-identical to the verifier's EgtGuard.repo.h)   after/ = new header
  simtree/ = scratch whole-firmware sim (sketch + RpmV2.h from c293472, new EgtGuard.h, verifier's review scenarios)
  mut/mut.py = reviewer's 30 mutants adapted + 11 new ones (X1..X11); mut2/mutate2.py = F2's 55 mutants (2 remapped)

## Status
- [x] fw-egt-1: third E03 rule (no CONFIRMED sample >= 1800 ms with fuel on, verifier fix2) + `e03Text()` accessor
- [x] fw-egt-2: `!gapSeen_ &&` removed from the TC-step check (verifier N2)
- [x] fw-egt-4: tests added; mutation re-run
- [x] final: CI compile (size), tests/host/run.sh   (see "Final verification" at the end)

## What changed (EgtGuard.h)
- `EgtGuard::NO_CONF_MS = 1800`; member `noConfFromMs_` = later of (fuel-on edge / every e03() call with fuel off) and
  the newest CONFIRMED sample (set in update() only when `confirmed`); `fuelWas_` for the fuel-on edge (needed when the
  first e03() call already has fuel on - the verifier's first draft tripped replay files that start with fuel on).
  One timestamp instead of the verifier's two (confMs_/fuelSinceMs_): identical condition (max of two monotonic event
  times), wrap-safe because it is refreshed every confirmed sample / every loop with fuel off and the trip latches.
- `EgtInvalidTimer::poll(..., bool noConfirmed = false)`: default argument -> source compatible; fires when neither
  older rule fires and noConfirmed is true; flag `unconfirmed` records that ONLY this rule latched the trip
  (another rule that fires first or at the same poll keeps its own text). reset() clears it (fuel off).
- `const char* EgtGuard::e03Text() const`: "UNCONFIRMED" when the no-confirmed rule latched the E03, else faultText().
- frameCheck(): `tcBad = |ref| < 3 && haveGood_ && |tc - lastTc_| > 100` (gap no longer disables it).
- Header comment: E03 rule list, frame-check sentence, e03Text in the interface list.

## SKETCH CHANGE NEEDED (for fw-main-a; I may not edit the .ino)
ECU_ManualV1.ino, updateEgt(), the E03 report line:
    snprintf(d, sizeof(d), "EGT_INVALID|FAULT=%s", egtGuard.faultText());
->  snprintf(d, sizeof(d), "EGT_INVALID|FAULT=%s", egtGuard.e03Text());
Result: `ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED` when the E03 came from the third rule; every other E03 line unchanged.
Format unchanged (lead: "if the line carries a cause/detail field, give this rule its own text"). Without this edit the
third rule still trips; the line then shows the last fault text (OPEN / SPI/WIRING ...). Telemetry `EGT=ERR(...)` keeps
faultText() - do not change it. No other sketch change is needed: e03() already gets tripFuelOn() (A12).
Docs / dashboard / assistant prompt: new FAULT text `UNCONFIRMED` = "EGT readings never confirmed for 1.8 s with fuel on
(loose connector / disagreeing readings)".

## Sim scenarios affected by MY change
None of the repo scenarios (tests/host/sim) changes verdict (checked in the final run.sh, see below). In the scratch sim
with the verifier's review scenarios: r_hidden_overtemp now ends with `ERR:E03|EGT_INVALID|FAULT=OPEN` at 9.726 s
(pattern starts ~7.95 s -> 1.78 s; with the sketch change above the text becomes UNCONFIRMED); r_cold_cj_slip: no E02
(true 450 C, before: `EV:A03|EGT=900.0` + `ERR:E02|PEGT=900.0|EGT=900.0`). Both scenarios assert the defect, so they
now "FAIL" = defect gone (same as the verifier's fix2+N2 run).

## Measurements before -> after (verifier's experiments, rebuilt against both headers)
fw-egt-1 gates:
- exp_one (5 ms / 4-10 / 8-17 ms loop, 100/300 C/s, all phases), runs without a trip:
  FFFFFHLHLHH 57/66 -> 0/66; FFFFHLHH 26/48 -> 0/48; FFFFHLHLHH 35/60 -> 0/60; FFFFHLHLHLHH 27/72 -> 0/72; FFFFFHLHH 0/54 -> 0/54
- exp_pat HLF len <= 9 (DL 400): max H share with no trip 0.38 (FFHLHHFF) -> 0.33 (FHLLHHFFF: needs 2 agreeing wrong
  frames per cycle = documented median-of-3 limit, open since F2)
- Log replay (myreplay, HOLD/NEAR/STRS x 3 seeds): 0 E02, E03 only ECU019@1679709 and @1828699 (both legitimate) in all
  9 runs - identical before/after. Unit replay (test_replay.cpp): 0 false E02/E03, 2/2 legitimate E03 - identical.
- False-trip measurements: exp_flaprand (random-fault model of the unit test, 300 cases): extra 0 / earlier 0 /
  same 232 / neither 68 -> identical. exp_bursts (k OPEN reads + m good reads repeated, steady 600 C): E03 table
  identical (5-6 fault reads trip only for m <= 4; 7-9 for m <= 10). exp_single (smallest single burst that trips):
  120/125/130/135 ms period: 12/11/11/10 reads -> identical.
fw-egt-2 numbers (verifier's list):
- exp_cjgap: rows with a FALSE E02 (true EGT below the limit): 10 -> 0 (only the true-900 C rows trip, legitimately);
  value never shown wrong after the fix.
- exp_lock (300k random corrupted prefixes then clean): never stuck (0 -> 0); worst time to valid+correct 750 -> 619 ms;
  worst wrong-but-valid time 491 -> 491 ms.
- Cost (exp_gapstep, CJ 1 C): a real TC change > 100 C during a 6/10-read gap: 0 -> 2 frames rejected, valid+correct
  120 -> 360 ms after the first good frame (|CJ| < 3 C only).
- exp_gapburst (own): smallest single OPEN burst that trips E03 when the TC moved 150 C during the burst:
  CJ 1 C 12 -> 10 reads (fail-safe direction; both the continuous rule and the new rule give 10); CJ 25 C 12 -> 12.

## Tests added (tests/host/egt) - all fail without the corresponding fix/rule (mutation run)
- test_trips.cpp "E03: no confirmed sample for 1800 ms with fuel on" (new): FFFFFHLHLHH at 900/500 C with OPEN /
  0xFFFFFFFF / 0x0 bad words -> E03 exactly 1800 ms after the last confirmed sample, E02 0, EGT shown > 800 C, bad
  reads < 13/24, invalid < 1000 ms, e03Text "UNCONFIRMED", faultText unchanged; fuel on during the pattern -> E03 at
  fuel-on + 1800; confirmed every 1440 ms -> no E03 in 17 s; fuel interruption restarts the 1800 ms and fuel off clears
  the text; unplugged TC -> E03 at 1000 ms with text "OPEN" (still "OPEN" at 2.5 s); healthy sensor across a millis wrap.
- test_trips.cpp flapping test: "1 good of 3" also with 0xFFFFFFFF and 0x0 words (EGT always valid, E03 from the read
  window); fault text follows the newest bad frame (OPEN -> INVALID -> "SPI/WIRING" -> SHORT_GND SHORT_VCC).
- test_filter.cpp "restart: cold junction (|CJ| < 3 C), TC step check also right after a gap" (new): 24 cases CJ
  0.25..2 C, TC 300/450/600, <<1 / >>1 slipped pairs after a 720 ms burst -> both rejected, shown value exact, 0 E02;
  real step during the gap: 2 rejected, valid after 360 ms, tracking afterwards; >600 ms of rejected (CJ-jump) frames
  is a gap (filter restarts).
- test_filter.cpp cold-ambient test: real step then 10 tracked frames (only the 2 step frames rejected); 3 rejected
  frames that agree in CJ but not in TC do not re-baseline.
- test_filter.cpp gradient: window edge with sparse samples (500 ms apart -> slope, 510 ms -> unknown).
- test_filter.cpp wrap: a gap seen by e03() is remembered when the next frame comes 2^32 ms later.
Suite: 30 tests (was 28), 0 failed, 0.2 s.

## Mutation results
- Reviewer's script (adapted copy mut/mut.py; N2 inverted = the old code; N21 pattern adapted) + X1..X11 for the new
  rule: before the new tests 21/37 killed; after: 37/41 killed. Of the reviewer's 30: 26 killed (was 19/30); survivors
  N12, N21, N29, N30 are equivalent: N12 (span check) for any read period >= 100 ms; N21 (expire() runs first in e03,
  hasSample_ == ok()); N29 / N30 each masked by the other (expire() drops > 1000 ms entries before lsqSlope; lsqSlope
  filters by age) - the pair together (X11) and GRAD_WIN 1000->1100 (X10) are killed.
  X1 rule removed, X2 1800->2400, X9 1800->1400, X3 provisional resets timer, X4 no fuel-on edge, X5 text ignored,
  X6 text overwritten after another rule fired, X7 rejected frame refreshes timer, X8 timer from fuel-on only: all killed.
- F2's 55-mutant script (mut2/, M23/M30 remapped to the new code): 55/55 killed.

## Notes / residuals
- Residual (documented, unchanged): patterns with 2 agreeing wrong frames per cycle (e.g. FHLLHHFFF) - median-of-3 limit.
- Loop stalls: a stall long enough to trip the new rule (>~1.4 s) is already cut by the supervisor (800 ms with fuel on).

## Final verification
- CI toolchain (ESP32 core 3.3.11, --warnings all), 0 warnings:
  - isolated (my EgtGuard.h + RpmV2.h/sketch as committed at c293472): default 1,220,111 bytes (baseline 1,220,015: +96);
    bench build -DECU_ENABLE_ARDUINO_OTA=1 1,273,230 (baseline 1,273,126: +104) of 1,310,720.
  - working tree at that moment (incl. the rpm engineer's in-progress RpmV2.h): default 1,220,923 bytes.
- tests/host/run.sh (whole tree, rpm engineer mid-edit): egt 30 tests 0 failed; rpm ALL PASSED (47 PASS + 39 PASS);
  sim 91/91 default + 91/91 bench -> "3 suite(s) passed (egt rpm sim), 0 failed". No sim scenario changed verdict.
- mut/mut.py final: 37/41 killed (survivors N12, N21, N29, N30 equivalent); mut2/mutate2.py: 55/55.
