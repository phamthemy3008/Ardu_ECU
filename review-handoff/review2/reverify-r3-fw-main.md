# Re-verification r3-fw-main (commit 775d300, work order order-r3-fw-main.md items 1-3 + lead change X-r3-lead.md)

Verifier work directory: `fix/review2/work/reverify-r3-fw-main/` (W). Everything was built and run on `git archive`
exports (W/tree = 775d300, W/t4d = 4d50432, W/t8f = 8f08115); nothing was written into the repository, no git write
command was used. All jobs ran with `nice -n 10`, never more than 2 at a time.

## Verdicts

| item | verdict | one line |
|---|---|---|
| 1 (HIGH) stop button, supervisor path independent of the loop | PARTLY_FIXED | Stop: fixed (0 lost presses in 9000 own cases + 140 in-pass orders, cut never later than the supervisor alone; lead's `supBtnForced` change verified necessary). Reports: one reproducible duplicate report corner (low) remains, so 1b's "exactly one report in every order" does not hold. |
| 2 (low) loadcfg clears the earlier default only when the file sets it | FIXED | `otaUrlMigrate = urlInFile` around `validateConfig("SD")`; test fails on 4d50432. One survivor mutant (flag not reset after SD) -> test gap, code correct. |
| 3 (low) pins for nohost / norepo / nourlwrite / println_pair | FIXED | All four (and println_pair on the bench build) killed by ota_url_typo / safety_estop_single_ev. |

## Suites (export of 775d300)

- CI compile, core 3.3.11, `--warnings all`: default exit 0, 0 warnings, 1,228,507 B; bench exit 0, 0 warnings,
  1,281,786 B (limit 1,290,000). (compile_default.log, compile_bench.log)
- `tests/host/run.sh`: rc 0, 3/3 suites: egt 30 tests / 0 failed; rpm 49 PASS / 0 FAIL and 78 PASS / 0 FAIL; sim 118/118
  default and 118/118 bench (runsh.log, 1 min 37 s).
- `SIM_UART_ALL=1`: 115/118 default and bench; only tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp (sim_uart_all.log).
- Lead facts (a) confirmed.
- Version string "8.0"; no protocol string changed; ESC output still raw LEDC escAttach()/escWriteUs(); no new dependency.
  Added repository text is neutral.

## Item 1 - stop

Code (775d300): `supervisorTick()` cuts on `supBtnLow >= 2` (two consecutive 4-read samples, reads at 0/60/99/177 us, LOW
only if all four are LOW) whenever fuel or igniter is commanded on; no gate, no arm flag; stall/E05 path unchanged.
The cut path equals 8f08115 except the sample. A LOW sample implies the 8f08115 single read at the same tick is LOW,
so the supervisor never stops more often on interference than 8f08115 did.

Own experiments (W/rv3.inc, built by W/xb.py into the repository sim, report causes instrumented without behaviour change):

- `rv3_sweep`: several presses per case, contact bounce at press and release, 1-6 loop stalls, five energise kinds
  (all / valve1 / valve2 / pump+valve2 / igniter), re-energise between presses, four loop pass profiles, and the
  supervisor tick injected at six positions INSIDE a loop pass (before processSerialRx; at updateButton's read, tick
  first / read first; after the IGN write and after the V2 write in applyOutputs; a whole loop pass inside the tick).
  Seeds 424242 / 99173 / 31337 x 3000 cases + 777001 x 1000: **lost 0** (every tick pair of two complete LOW samples
  while energised produced a cut within 1 ms of the second tick). Real 3 s holds with the loop running: 1743/1743 gave
  EV:A05. Same sweep on 4d50432: 295 lost presses (the sweep has power); 8f08115: 0 lost.
- `rv3_orders`: 2 reporters x 5 energise kinds x 7 tick positions x held/released = 140 orders: 0 broke a rule on 775d300.
  On 775d300 without the lead's `supBtnForced` (applyOutputs switched the commands off before the top of loop):
  30/140 broke (supervisor reporter, positions 1-3: no report at all) -> the lead change is necessary and correct.
- Engineer's `button_press_sweep` re-run: 0/3000 broke a rule; worst cut 106.8 ms, never later than the supervisor alone.
- `rv3_wrap` (millis() wrap): a press in a 700 ms stall starting 650 / 300 / 120 ms before the wrap is cut at the second
  LOW sample (71.6-91.5 ms after the press), one report, EV:A05 2999.5-2999.6 ms after the cut; a debounce-reported press
  held across the wrap with valve1 commanded on again after the E-STOP hold: cut 6.8 ms after the command and reported. PASS.
- Analytic: `supBtnForced` is set only while `supBtnCut` is pending and is consumed at the next top of loop (only the
  loop clears `supBtnCut`), so it cannot linger; emergencyStop() clears the commands before its applyOutputs() calls, so a
  stop by any other path never sets it. Guard 1 and `forced` cannot both be true for one cut (the 1.5 s E-STOP hold
  refuses energising, esccal start included). The tick reads `now` before its fuel check, so `btnPressMs = supBtnCutMs`
  is never in the future. E05 vs. the button at the 800 ms boundary behaves as in 8f08115.

## Item 1 - reports and 3 s hold

- Duplicate report (DEFECT, low, see new defects): the tick raises a fresh cut inside the pass in which the debounce
  accepts the press (before updateButton's accepting read, or a loop pass inside the tick), the debounce reports in that
  pass, then the loop's next top comes more than 200 ms later -> guard 1 (`now - btnPressMs <= 200`) has expired and
  `btnSupPress` is false -> a second `-> [BUTTON]` / EV:A03, SD row, the E-STOP hold restarted for 1.5 s, the purge
  decision repeated. Deterministic reproduction `rv3_dup`: stall 150 ms -> 1 report; 300 ms or 1000 ms -> 2 reports, at
  both tick positions. Sweep: 1 / 2 / 4 / 2 cases per seed, all this pattern. 8f08115: identical (pre-existing there);
  4d50432: 1 report (its gate prevented it), so 775d300 makes it reachable again. Nothing is energised, no ALL-OFF is
  cancelled. Candidate fix verified: replace both guards with
  `if ((btnStable == LOW || btnSupPress) && !forced && !fuelOn() && !ignCmd) return;` (drop the unused `now`):
  0 / 9000 sweep cases broken, rv3_dup, rv3_orders, rv3_wrap and all button_* / safety_button* / ser_deadlines /
  safety_estop_single_ev pass.
- Hold: timed from the supervisor's cut for the supervisor-reported press (rv3_wrap, button_hold); a new press after a
  release seen by the loop or by a supervisor sample is reported anew (button_hold, own sweep).
- Observation (documented trade-off, not a defect): the hold needs `raw == LOW` at the pass; a real >= 3 s hold released
  inside a stall that covers the 3 s mark gives no EV:A05 (4d50432 gave it at the stall end). Accepted (c) cases seen in
  the sweep: A05 after a release+press both unseen by the loop 34/49/32, debounce-merged 9/17/17 per seed.

## Item 1 - interference (W/interf.py, numpy model of the three sample schemes)

Spike trains, periods 20-300 us (0.5 us steps), 8 phases, drift 0 / 37 ppm, +-4 us jitter, read 1-3 us, 20 s:

| LOW duty | 775d300 LOW samples / configs that stop | 4d50432 sample | 8f08115 (1 read) |
|---|---|---|---|
| 10 % | 6 / 0 of 8976 | 1140 / 12 | 358817 / 2260 |
| 12.5 % | 19 / 0 | 2312 / 29 | 448713 / 2642 |
| 15 % | 34 / 0 | 4291 / 44 | 539746 / 3079 |

Pulse trains in step with the tick (accepted residual): configs that stop 607/4725 (narrowest LOW 176 us) vs 585 (180 us)
for the 4d50432 sample (whose gate blocked these while the loop ran) and 2018 (10 us) for 8f08115. The loop path is
unchanged, so 775d300 never stops more often than 8f08115 on the same input. Busy wait: up to 177 us only when the first
read is LOW (press or interference), in the only esp_timer callback on CPU0, same order as 4d50432's 180 us.

## Item 2

`loadConfigFromSd()` sets `otaUrlMigrate = urlInFile` around `validateConfig("SD")` and resets it; `validateConfig()`
clears only `if (otaUrlMigrate && otaUrlOldDefault(otaUrl))`; the NVS loader does the same. ota_url_typo
"set ota url <earlier default>, then loadcfg of a file without otaurl" passes on 775d300 and fails on 4d50432.
Mutants: migrate_condition_old, urlinfile_any_key, urlinfile_set_before_value killed by ota_url_typo;
**migrate_not_reset_sd survives** the repository scenarios (non-equivalent: after a loadcfg of a file that contains
otaurl, a later `set ota url <earlier default>` is silently emptied with "CFG(set): otaurl old repository default ->
empty"). Own scenario `rv3_url` kills it (PASS on 775d300, FAIL on the mutant). Code correct; test gap, low.

## Item 3

nohost, norepo, nourlwrite -> killed by ota_url_typo; println_pair (default) and println_pair_bench (bench flags) ->
killed by safety_estop_single_ev. The engineer's own mutant results (mut2_result.txt) agree.

## Tests

Mutants of my own for every changed line (34, W/muts.py + W/muts2.py, results W/mut_result.txt + W/mut2_result.txt):
32 killed by repository scenarios. Survivors:
- accept_clears_suppress (`btnSupPress = false` when the debounce accepts the supervisor-reported press): nearly
  equivalent - differs only when a re-energise is withdrawn in the same pass before applyOutputs() (or another stop clears
  the commands) after a new cut was raised; the mutant then adds a BUTTON report for an output that was never driven.
  No safety effect; not worth a test.
- migrate_not_reset_sd: see item 2 (test gap).
Killed (with the killing repository test): sup_high_not_set, clear_needs_both, no_loop_high_clear, hold_no_raw
(button_hold); sup_high_on_low, suppress_not_set, accept_reports_always (5 scenarios each); cutms_every_raise,
hold_from_cut_always, hold_not_backdated (safety_button_interference, button_hold); three_reads, one_read, offsets_short,
equal_spacing (interference scenarios); cumulative_delay, offsets_long (button_press_gaps, button_press_sweep); count1
(6 scenarios); rawcopy (3 scenarios); forced_any_pending, forced_not_cleared, forced_never_set, guard1_removed,
guard1_zero, guard1_3000 (button_race); the URL / println mutants above.

Blind spots of the engineer's sweep (button_press_sweep): one press per case; the tick never lands inside a loop pass
(the in-pass orders where the `supBtnForced` issue and the duplicate report live are only covered by button_race's
fixed orders, without a following stall); energise kind always "all"; when E05 trips first a missing button report is
not detected; a "not cut" case does not check whether the debounce should have accepted.

Host dependence: the plain repository sim (button_*, safety_button*, safety_estop_single_ev, ser_deadlines,
ota_url_typo) run 3 times and once with a concurrent CPU load job: all output byte-identical (md5 28f90ee1...),
all rc 0; button_press_sweep 2.7 s idle / 3.6 s loaded. The sweep is seeded, forks one child per case and reads a
fixed-size result through a pipe (a crashed child is a failed case). No wall-clock input.

## New defects

1. (low) Duplicate BUTTON E-STOP report after a >200 ms gap following an accept in the cut pass -
   `ECU_ManualV1.ino` `buttonSupervisorCut()` lines 2687-2695. Evidence and fix above (rv3_dup, sweeps, fixcand).
   Pre-existing on 8f08115, absent on 4d50432, reachable again on 775d300; violates 1b "exactly one report in every order".
2. (low, pre-existing, same in 8f08115) Two-core race: the tick (CPU0) lands between applyOutputs()'s
   `if (supTrip || supBtnCut)` check and its GPIO writes (or applyOutputs runs between the tick's pin writes and its flag
   write); the loop then writes valve/igniter HIGH again from the still-set commands until the next top of loop (rest of
   the pass, typically sub-ms on the board) or, if the button is still held, the next tick (50 ms); with the button
   released and a stall right after applyOutputs, up to the stall cut (~800 ms). Fix: in the tick raise the flag before
   the pin writes, and in applyOutputs re-check `supTrip || supBtnCut` immediately before the GPIO writes (force LOW).
3. (low, test gap) No repository test pins the reset of `otaUrlMigrate` after the SD import (mutant migrate_not_reset_sd).

## Files (W = fix/review2/work/reverify-r3-fw-main)

xb.py, rv3.inc, rv3_reg.txt (own scenarios rv3_sweep, rv3_orders, rv3_dup, rv3_wrap, rv3_url), interf.py / interf.txt,
muts.py, muts2.py, mut.py, mut2.py, mut_result.txt, mut2_result.txt, sweep_*.log, orders.log, full_new.log, hd_*.log,
runsh.log, sim_uart_all.log, compile_*.log, notes.md.
