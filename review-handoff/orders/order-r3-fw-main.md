# Work order r3-fw-main — third fix-up pass, main sketch (stop button path, config import, test gaps)

Owner of: `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`, `tests/host/sim/**`.
Not yours: `RpmV2.h`, `tests/host/rpm/**` (another engineer is editing them right now — do not touch, do not judge),
`EgtGuard.h`, `tests/host/egt/**`, dashboard, server, docs.
State to start from: commit `4d50432` for your files (the working tree equals it for your files).
Independent re-verification of 4d50432 (read it first, with its experiments):
`fix/review2/reverify-r2-fw-main.md`, `fix/notes/reverify-r2-fw-main.result.json`,
`fix/review2/work/reverify-r2-fw-main/` (scenarios `rv_*` in `reverify.inc`, mutants `mut_result.txt`, `mut2_result.txt`).
Background: `fix/orders/order-r2-fw-main.md` (item 1), SPEC `fix/SPEC.md` addenda A14 c and A15 b.

## Why this pass exists

Commit 4d50432 made the supervisor act on the button only while `updateButton()` had not run for more than 40 ms (a
decision of the lead, A15 b) and kept an "arm" flag that `updateButton()` clears. The re-verification proved that this
hand-over between the two detectors loses a real press: a 100–139 ms press with fuel on, loop gaps of 23/29 ms (or
81/15 ms) and a stall right after is never cut and never reported (`rv_lostpress`, `rv_lostsweep`); commit 8f08115 cut it
at the second supervisor tick. The verifier's one-line candidate (keep the arm until `raw == HIGH || btnStable == LOW`)
closes those two patterns, but not the class: e.g. a 100 ms press, tick phase 0.5 ms, loop gaps 45 / 16 / 40 ms — the tick
at 100.5 ms sees `now - btnSvcMs` = 39.5 ms (no cut), the pass at 101 ms reads HIGH and clears the arm: lost again.

**LEAD DECISION (replaces A15 b; it will be recorded as SPEC A16 a): the supervisor's button path never depends on the
loop.** A stop that the supervisor has qualified is executed by the supervisor. No gate on the loop's service time, no
arm flag, no veto by anything the loop reads. Priority order for every choice in this work order:
1. a real press is never lost and never cut later than on 8f08115 (+ the length of one sample);
2. exactly one report per press, no false 3 s hold (EV:A05), a real 3 s hold gives EV:A05;
3. no cut from interference that is shorter than one sample.
False stops by interference that really holds the line LOW for longer than one sample at two consecutive ticks are an
ACCEPTED residual (fail-safe direction, documented; the hardware remedy is an RC filter on the button input).

## Item 1 (HIGH) — stop button: supervisor path independent of the loop

### 1a. Supervisor tick
- Cut condition exactly as on 8f08115: two consecutive LOW samples, 50 ms apart (`supBtnLow >= 2`), fuel or igniter on,
  whatever the loop does; "LOW since boot needs a release first" kept; stall handling (`supTrip`, E05) unchanged.
- Remove `supBtnArm`, `btnSvcMs` and the 40 ms gate completely.
- A sample stays "LOW only when all 4 reads are LOW", but the reads must NOT be equally spaced: with 60 µs spacing a
  spike train whose period divides 60 µs (33.3 kHz, 16.7 kHz, ...) or nearly does (16 kHz = 62.5 µs: the four read
  instants fall within 7.5 µs of the same phase) puts a spike on all four reads, and 50 ms later the phase is the same
  again (800 × 62.5 µs) — motor PWM frequencies of ESCs are in that range. Use irregular offsets, about
  0 / 60 / 99 / 177 µs (a search over periods 20.8–260 µs showed that a spike train then needs a LOW duty of >= 15 % to
  cover all four reads, also with ±4 µs timing error per read; 0/60/120/180 needs 0 %). Keep the whole sample
  <= ~200 µs. Write the offsets as named constants with one comment line that says why they are irregular.
- Keep the cut time (`supBtnCutMs`) and add what 1b needs (e.g. a flag "a HIGH sample was seen since the cut").

### 1b. Loop side: one report per physical press, hold timing
Rule (level-based, no time window): **one physical press = one report**, where "the same press" means the button was
LOW without a release seen by the loop (`updateButton()` read HIGH) or by a supervisor sample (HIGH sample after the
cut) since the supervisor's cut.
- The loop reports a supervisor cut once (`buttonSupervisorCut()`), unless the debounce reported this press in the last
  200 ms (existing guard).
- When the debounce later accepts a press that is the same press as the supervisor's report: no second report; the 3 s
  hold is timed from the supervisor's cut (`supBtnCutMs`) — however long the stall(s) in between were.
- After a release (seen by the loop or by a supervisor sample) the next accepted press is a new press: normal report,
  hold timed from its acceptance. (4d50432 swallowed a new press within 300 ms of the report: that window goes away.)
- `buttonSupervisorCut()` never writes `btnStable` / `btnRawLast` (kept from 4d50432): no phantom hold from pulses.
- Remove `supBtnReported`, `supBtnReportMs`, the 300 ms window; keep the code as small as the rule allows.
Think through and test the orders of events inside one loop pass (supervisor cut handled at the top of `loop()`,
`updateButton()` later in the same pass) and the two-core races (debounce accepts and supervisor cuts in the same
millisecond, both orders): exactly one report in every order.

### 1c. Tests (tests/host/sim) — each must FAIL on 4d50432 or kill a mutant you list
(i) `rv_lostpress` (both patterns) and the lead's pattern (100 ms press starting 0.5 ms before a tick, loop gaps 45 / 16 /
40 ms, then HIGH) as fixed scenarios: cut at the second tick, one report.
(ii) Property sweep, deterministic seed, >= 3000 random cases with fuel on: press length 60–400 ms, start phase uniform
over the tick, 1–4 loop gaps of 0–120 ms before / during the press, then a stall of 0–1500 ms or a normally running loop;
with and without contact bounce at the press start (random toggling for up to 10 ms). Reference model computed in the
test from the pin trace: the first tick whose sample AND the previous tick's sample are entirely inside LOW time
(= what 8f08115 did, with the 4-read sample). Check for every case: (1) if the reference tick exists, valve 1 is LOW no
later than that tick (+ one sample length), i.e. never later than the supervisor alone would do it; (2) if a press holds
two complete samples the cut exists (nothing lost); (3) per press at most one `EV:A0x` + one `-> [BUTTON]` line, and exactly one when the press was cut or accepted;
(4) no `EV:A05` unless the press lasted >= 3 s. Print the worst cut latency. Run the same sweep on the 4d50432 sketch
once (not in the suite) and report how many cases it loses.
(iii) Hold: a 3.2 s hold that starts in a stall gives exactly one EV:A05, 3 s (± one tick) after the supervisor's cut,
also when the loop stalls again (400 ms and 1200 ms) between the report and the debounce acceptance; a press in a stall,
released (release seen by the loop; and separately: release only seen by a supervisor sample inside the stall) and
pressed again and held: a second report for the second press, EV:A05 3 s after the SECOND press and not before;
re-press 0.4 s after a supervisor report: new E-STOP report (`rv_heldclear` and the verifier's re-press case).
(iv) Interference, loop running normally AND loop stalled (700 ms), fuel on, 20 s each: LOW pulse trains 500.01/50 µs,
9990/200 µs, 10010/100 µs: no cut, no report. Spike trains with LOW duty <= 10 % and periods 20.8, 25, 30, 31.25, 33.33,
41.67, 50, 62.5, 83.33, 100, 125, 1000 µs (pulse width = 10 % of the period), each at 20 start phases: no sample reads
LOW (count the LOW samples through the sketch's own state as the sim sees it - no test-only code in the sketch -, expect 0).
Model these trains as a level function of time behind the pin read (a read hook), not as one timer event per edge, and
size each case to >= 200 supervisor ticks. Show in a comment / note that the same sweep with equal 60 µs spacing gives LOW
samples (mutant "equal spacing" killed).
(v) Accepted residual, pinned as behaviour (not as a wish): train 9970/500 µs (LOW 500 µs, in step with the tick) —
the engine may be stopped by it. Check only: if a cut happens, exactly one report per cut, no EV:A05, an armed purge is
kept, nothing is energised. Say so in the scenario text and in tests/host/sim/README.md.
(vi) Keep (adapt where the gate is named): press 100 / 300 ms in a 700 ms stall cut within the second tick; `LOW since
boot needs a release`; 1 ms LOW on two consecutive ticks = one E-STOP (that is the residual of (v), state it); after a
cut, 6 s of 50 µs / 100 µs pulses: no further report, no EV:A05, purge kept; button during setup; `safety_button*`,
`ser_deadlines`.
(vii) Mutants (list each with the killing test): equal read spacing; one read; count 1 instead of 2; gate re-added
(`now - last service > 40 ms`); "same press" never cleared on a loop HIGH; never cleared on a supervisor HIGH sample;
hold not back-dated; hold back-dated for a NEW press; raw level copied into `btnStable`; report suppressed when the
debounce reported > 200 ms ago.
A changed expectation of an existing scenario must be listed in your result with the reason (the removed gate is the
only allowed reason for the button scenarios); no check may be deleted or loosened otherwise.

## Item 2 (low) — `loadcfg` clears the earlier default URL only when the file itself sets it
`validateConfig("SD")` clears an earlier-default URL in RAM even when the imported file has no `otaurl` line, so a URL
the operator set with `set ota url` is lost (`rv_url_loadcfg_other`). Clear on import only when the file contained an
`otaurl` key (its value is the earlier default). Tests: `set ota url <earlier default>`, `loadcfg` of a file without
`otaurl`: URL kept, no notice; file with `otaurl=<earlier default>`: cleared with the notice (existing).

## Item 3 (low) — pins for the surviving mutants of 4d50432
- `nohost` / `norepo`: a URL on another host with the same tail, and a URL with another repository name and the same
  tail: kept (NVS migration and loadcfg).
- `nourlwrite`: first boot of the migration powered off right after setup, before the deferred save (`rv_url_powercut`):
  the NVS URL is already empty and the key set; the earlier default does not come back at the next boot.
- `println_pair`: EV:A03 / EV:A04 arrive as ONE write (check the sim's write/chunk log, default and bench build).
- `gate0`, `win3000`, `heldnoclear` disappear with item 1 — name the replacing mutants of 1c (vii).

## Suites and limits (run everything with `nice -n 10`, at most 2 jobs at a time)
- Both CI compiles (`<compile.sh>` default and bench build): 0 warnings; bench image <= 1,290,000 B (now 1,281,058 B);
  report your delta.
- `tests/host/run.sh` complete: 3/3 suites. The RPM suite and the sim build use the working-tree `RpmV2.h`, which the
  other engineer is changing: if a run fails in RPM code or in an `rpm_*` scenario, repeat it with the committed header
  (`git show 4d50432:PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` into a private copy of the tree) before you conclude
  anything, and report which header your final numbers used. Prefer building and running in a private copy of the tree
  with the committed `RpmV2.h` for all final numbers.
- Whole sim with `SIM_UART_ALL=1`: exactly the three known refusal failures (tel_help_cfg, cmd_deferred_nvs,
  rpm_rpmfilter_clamp), default and bench.
- Firmware version stays "8.0". No protocol string changes. No git write commands.

## Result
Notes file `fix/notes/X-r3-fw-main.md`; structured result as in the earlier passes (status, items with proof,
behaviour_changes, open_issues incl. every residual for the docs with numbers: sample length, worst cut latency from the
sweep, what interference still stops the engine).
