# Independent re-verification of round 4 by the lead (commit a6bb8ea; 6 files vs 71bb7e6)

Verifier experiments: `fix/review2/work/reverify-r4-lead/` (exports `new/` = a6bb8ea, `old/` = 775d300; `mk.py` builds a
sim binary from the a6bb8ea test tree + `rv4.inc` (my scenarios, registered from `rv4_reg.txt`) with any sketch copy and
substitutions; `subs_new.json` / `subs_old.json` insert tick hook points `RV4_TICK(n)` into a sketch copy; `mymut.py` own
mutants; outputs `*.out`). Nothing was written into the repository; no git write command was used.

What I added to MY copies only (never to the repository):
- shim: `simSerAvailHook` called in `HardwareSerial::available()` (tick inside `processSerialRx()`, as the r3 verifier did);
- sketch copy (explorer builds `inew`/`iold`/`iR1` only): `RV4_TICK(n)` calls in `supervisorTick()`:
  1 after the button sample, 2 after the fuel check, 8 / 9 inside the stall / button flag branch just before the flag
  store, 3 after the flag block, 4 / 5 / 6 after the valve 1 / valve 2 / igniter writes, 7 after the pump ESC write
  (old sketch: same points, its own order).

## Verdicts

| item | verdict | short |
|---|---|---|
| 1 one report per press | FIX_INTRODUCED_DEFECT (low) | late-pass duplicate fixed; the level guard lets a stale forced mark produce a second report in a case 775d300 handled with one |
| 2 order of the two cores | FIXED | 0 bad of 39,100 + 18,100 explored interleavings (real code, coroutines), own sweep 2,000 cases 0 bad; LEDC and memw checked; test gap for the stall flag order (below) |
| 3 test gap otaUrlMigrate | FIXED | U1 killed by the new sub-case (`ota_url_typo:232`); U2 killed by `tel_cfg_repair` |

## 1. Safety of the new order (attack focus 1)

### Interleaving explorer (`rv4_ileave`, real sketch code)
The supervisor tick (`supervisorTick(nullptr)`) and one loop pass (`loopOnce()`) run as two ucontext coroutines; the
supervisor timer is held off in the window, so the explored tick is the only one. Switch points: tick = the RV4_TICK
points above; loop = every GPIO write (after), LEDC write (before and after the duty store), `Serial.available()` and
button read (before). Schedules: both whole orders, every single switch each way (T->n, L->k, T->end and L->k, T->n,
L->end for all n, k), and (x700 run) random double switches (T n1, L k1, T n2, L k2, ...). After the window the button
is released 5 ms later and the loop stalls 700 ms (nothing else would switch an output off), then 300 ms normal.
Rule: if the tick passed its fuel check (a cut), valves / igniter LOW and pump ESC = 1000 us from the window end
through the stall. Setups: fresh press with a 62 ms loop gap; fresh press whose acceptance pass is the explored one;
held + reported (debounce / supervisor) + valve1 on again; loop stall 820 ms (E05); fresh press with the pump ramping;
button flag pending over a 120 ms stall; esccal under a held reported button; button flag pending in a 1 s stall
(stall tick); stall trip pending + press in the stall. Each x 3 commands in RX ('', `starter 1250`, `pump 1350`).

| sketch | schedules | with a cut | cut outputs on again after the window |
|---|---|---|---|
| 775d300 (`iold`) | 9,520 + 3,974 | 8,146 + 1,729 | 1,809 + 273 (up to 700 ms) |
| a6bb8ea (`inew`), single switches | 12,864 + 5,354 | 10,959 + 2,329 | **0** |
| a6bb8ea, + 700 random double switches per setup/command | 39,100 | 28,320 | **0** |

(`ileave_iold.out`, `ileave_inew.out`, `ileave_inew_x700.out`.) Covered explicitly: tick at every write of
applyOutputs() and before it in the pass; a loop pass (top handling of the flags, applyOutputs()) at every point of the
tick; the flag consumed by the loop top between the tick's flag store and its output writes (schedules T3 -> L ...);
stall trip and button cut in the same sequence; esccal; pump ramp. No order leaves valve 1, valve 2, igniter or the pump
ESC on after a cut; no stop is later (the tick's writes move by two byte stores; the loop gains writes).

### Own random sweep (`rv4_sweep`)
One press per case (60-600 ms or 3.2-3.8 s, bounce in/out), loop passes 0.25 ms .. 2 s (four profiles incl.
log-uniform up to 2 s), dashboard-like traffic (`pump 13xx`, `starter 11xx-12xx`, `pump 1350`), tick injected inside a
pass at a random loop event (1..30) or a whole pass inside the tick at a random tick point. Rules: exactly one
`[BUTTON]` when cut or accepted (none otherwise; with E05 at most one), no fuel/igniter HIGH and no pump > 1000 us after
the first cut/report, no ALL-OFF for presses < 2.9 s. a6bb8ea: seeds 4242 and 99, 2 x 1000 cases, **0 broke a rule**;
775d300 seed 4242: 1 case output on again (`sw_*.out`).

### LEDC write from two cores (core 3.3.11)
`ledcWrite()` (cores/esp32/esp32-hal-ledc.c:337) = `perimanGetPinBus()` (no lock) + `ledc_set_duty()` +
`ledc_update_duty()`. From the IDF library (`libesp_driver_ledc.a`, disassembly + relocations): both take
`ledc_spinlock` (`xPortEnterCriticalTimeout` / `vPortExitCritical`) separately; `ledc_set_duty` also calls
`_ledc_fade_hw_acquire`, which takes a semaphore only when a fade is installed (`s_ledc_fade_rec`; the sketch never
calls a fade function, the core installs fades only in `ledcFade*`). So: no long block of the esp_timer task (a spin of
a few register writes at most); interleaving is at whole set/update granularity. The only wrong latch is
Ts(S) Ls(X) Tu / Lu -> X; then the loop's end check (which must see the flag: the flag store precedes Ts) writes S
again, or the flag store came after the end check and every tick write follows the loop's last write -> S last. The
safe value is never lost. Precision of the accepted residual (A16 e): for the pump ESC the "pulse of about a
microsecond" is at most one 50 Hz frame carrying the pre-cut pulse width (if a period boundary falls between Tu/Lu and
the end-check write) - informational, not a defect.
Hardware ordering: in the built ELF (`fix/build/rv4-default`) the flag store in `supervisorTick` is preceded by `memw`
and followed by the `__digitalWrite` calls; in `applyOutputs()` the end-check loads of `supTrip` / `supBtnCut` are each
preceded by `memw` after the three `__digitalWrite` calls (GCC `-mserialize-volatile` default), so the order the
reasoning needs holds on the target.

## 2. Reports (attack focus 2)

### NEW: duplicate report from a stale forced mark (a6bb8ea only at short pass times)
Sequence: the supervisor's second LOW sample falls inside `processSerialRx()` of the loop pass in which the debounce
accepts the press, and that pass handles a command that calls `applyOutputs()` while fuel/igniter are on
(`starter <us>`, `pump <us>`, `valve2 on`, `ign off`, `valve1 off`, `starter off` ...). `applyOutputs()` sets
`supBtnForced` (commands off), then `updateButton()` accepts the press and reports it (`buttonEstop()`), and the next
loop top handles the pending flag: `forced` is true, so the new guard reports again (second `-> [BUTTON]`, second EV:A03,
E-STOP hold and purge decision restarted). 775d300 returned silently here (its 200 ms window guard came first) unless
the next pass came > 200 ms later.
Reproduction: `bin/new rv4_fdup` (mk.py, sketch a6bb8ea): 7 commands -> 2 reports each; `hb` (no applyOutputs) -> 1;
`bin/old rv4_fdup` (775d300): 1 report each. Explorer: setup "debounce accepts in the pass" with `starter 1250` / `pump
1350`: 104 / 80 of 722 / 626 single-switch schedules give 2 reports (276 / 219 of 1422 / 1326 with double switches); no
command: 0. Probability: needs a loop gap of >= 20 ms at the press, the second sample in the acceptance pass before the
command's applyOutputs(), and a command in that pass - rare, same class as item 1 (low).
Candidate repair verified (`subs_r1.json`, build `mR1` / `iR1`): `supBtnForced = false;` at the start of
`buttonEstop()` (the debounce's own report covers a forced switch-off of the same pass). Result: `rv4_fdup` 1 report in
every command variant (the `valve1 off` variant's second EV is the command's own EV:A02), button_press_gaps /
press_sweep / hold / race / interference / residual, safety_supervisor_stall / _quiet, safety_estop_hold all PASS,
explorer 18,100 schedules: 0 output-bad, report-bad only the pre-existing double E05 below. (A repair inside the guard,
`(!forced || btnStable == LOW)` = my V9, is wrong: killed by button_race:367 - the re-energised cut under a
debounce-reported press must be reported.) A sub-case for button_race: the r4 "acceptance pass" sub-case with
`sendRaw("starter 1250")` queued and the tick at `Serial.available()`.

### Original item-1 defect
Fixed: explorer setup "debounce accepts in the pass", no command, loop stalled 700 ms after the window: 775d300 130 of
306 schedules give 2 reports, a6bb8ea 0 of 466 (also 0 of 1166 with double switches). The lead's late-pass sub-cases
(300 / 1000 ms) fail with mutant G1 (guard without `btnStable == LOW`).

### Accepted residual A16 d - verified, and other silent cases
`rv4_silent`: held + reported, `valve1 on` again, tick inside the pass at `processSerialRx()`, operator `valve1 off`
handled in that pass: a6bb8ea silent for debounce- and supervisor-reported presses; 775d300 reported the
debounce-reported one (`[BUTTON]` 1 -> 2) and was silent for the supervisor-reported one. Exactly as A16 d states.
Other silent cases searched: (a) any other stop in that pass (`estop`/`coolstop`/`stop` commands, link loss E04, EGT /
RPM trips): `emergencyStop()` sets the commands off before its `applyOutputs()`, so no forced mark - the cut is not
reported as BUTTON but the same pass prints that stop's own EV line (state off); (b) ramps cannot switch fuel off
(`pump` with target <= 1000 sets pumpUs at once; a ramp keeps pumpTargetUs > 1000); (c) esccal 5 s end: unreachable
under a held button (the next tick cuts esccal and it is reported - my setup could not reach the end). No silent case
without any EV report found.

### Other report checks
- stale `btnStable == LOW` / stale `btnSupPress`, release + new press around stalls, several cuts per press, wrap:
  explorer setups + own sweep (2,000 cases): no missing report, no duplicate other than the forced one. The guard has no
  time arithmetic any more (wrap-neutral). EV:A05: `supBtnCutMs` handling unchanged (written at each new raise, now
  before the outputs in the same tick, same `now`); sweep rule "no ALL-OFF for a press < 2.9 s": 0 violations.
- Pre-existing, reduced by the new order (not caused by this round): stall-trip flag re-raised after the loop consumed
  it (tick's fuel check before the loop's E05 handling, flag store after it) -> ERR:E05 printed twice / second
  emergencyStop (explorer "stall trip pending + press": a6bb8ea 22/48/42 schedules, 775d300 66/144/126); and E05 in
  addition to the button report when the stall tick reads `supBtnCut` after the loop cleared it (a6bb8ea 11/24/21,
  775d300 55/120/105). Both need the esp_timer task preempted between two adjacent statements.

## 3. Tests (attack focus 3)

### Own mutants (`mymut.py`, `mymut.out`; scenarios: button_* and safety_supervisor_stall/_quiet)
| id | mutation | result |
|---|---|---|
| V1 | guard `btnStable == LOW && btnSupPress` | killed (button_race:315) |
| V2 | guard `!tripFuelOn()` instead of `!fuelOn()` | **SURVIVED** - non-equivalent: `rv4_esccal_between` (tick between passes, esccal under a held reported button): no report, calibration stays active, starter 2000 us |
| V3 | loop's valve 1 write removed | killed |
| V4 | end check writes `pumpUs` instead of the safe value | killed (button_race:483) |
| V5 | end check moved before the GPIO writes | killed (button_race:456) |
| V6 | end check moved before the ESC writes | killed (button_race:456) |
| V7 | stall flag (`supTrip`) back after the output writes, button flag kept first | **SURVIVED** - non-equivalent: `rv4_stall_mid` (stall tick, one loop pass at its valve 1 write, loop stalled 700 ms): valve 1 HIGH 700 ms (a6bb8ea: 0 ms) |
| V8 | end check only while commands are on | survived - equivalent (when the commands are off at the end check, the GPIO writes just made were LOW and the loop's last pump write is 1000 us) |
| V9 | guard `(!forced || btnStable == LOW)` | killed (button_race:367) |
The lead's mutants T1/T1a/T1b move both flags together, so the stall flag's position alone is not pinned: none of the
repository's sub-cases runs a loop pass inside a stall tick between its writes and its flag. Same for V2: the esccal
sub-case only covers the tick inside a pass (forced path).

### New sub-cases
- every new / changed button_race sub-case can fail: lead's all.out (A1..A7, T1.., G1..G7) and my G1 / G2 runs: the
  late-pass sub-cases fail with G1; white-box sub-case d fails with G2 (guard without `btnSupPress`).
- sub-case d (the test sets the flag): reachable on the target - it needs the esp_timer task (priority 22, CPU0)
  preempted between its fuel check and its flag store for as long as the loop's report takes (e.g. by the WiFi task,
  priority 23 on CPU0, or interrupts). My explorer reaches the same state with real code (setup "flag pending", schedules
  T2/T9 -> L whole -> T end): one report in every order. d pins one report and an ALL-OFF 3.00-3.15 s after the first
  LOW sample; it does not separate "hold from the first cut" from "hold from the re-raised flag" (both in the window) -
  consistent with its title "hold from a cut".
- host dependence: button_race 3 runs + 1 run under a CPU busy loop: byte-identical output (md5 9b95db78...); whole sim
  118/118 three times (run.sh, under load, again). Sub-cases fork (`subCase`), hooks are reset in each.
- shim hook `simPwmWriteHook`: only scenarios_button.inc sets it (and resets it); the 775d300 test tree with the a6bb8ea
  sketch vs the a6bb8ea test tree: full sim outputs differ only in button_race (`full_oldtests.out` / `full_newtests.out`).
- item 3: `ota_url_typo` new sub-case fails with U1 (line 232), U2 fails `tel_cfg_repair` (lines 566 / 100) - the lead's
  all.out shows U2 "SURVIVED" only because that run used ota_url_typo + tel_help_cfg.
- rv3 adaptation (`-DRV_NEW_ORDER=1`): "fresh" = `supBtnCut && supBtnCutMs == millis()` at the tick's valve-1 write.
  With the new order the flag is set before that write; supBtnCutMs is written only at a new raise with the tick's own
  `now` (no time passes between `now` and the write in the tick), an earlier pending flag carries a time >= 50 ms older.
  So it marks exactly the raises the old `!supBtnCut` marked; it is used only for button cuts. Not blinding. rv3's sweep
  has commands only after releases, which is why it cannot see the forced duplicate above.

## 4. Suites (export of a6bb8ea, own build dirs)
- firmware (core 3.3.11, compile.sh): default 1,228,547 B, bench 1,281,802 B (<= 1,290,000), 0 warnings
  (`compile_default.log`, `compile_bench.log`; build dirs `fix/build/rv4-default`, `fix/build/rv4-bench`).
- tests/host/run.sh: 3/3 (egt, rpm, sim 118/118 default + 118/118 bench) (`runsh.log`).
- SIM_UART_ALL=1: 115/118 default and bench, failures exactly tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp.
- dashboard harness: not run (instruction of the lead); server check: not in scope of this work order.

## New defects (summary)
1. LOW - item 1 regression: stale `supBtnForced` after the debounce's own report in the same pass -> second
   `[BUTTON]` report (hold and purge decision restarted). Repro `rv4_fdup`. Fix: clear `supBtnForced` in `buttonEstop()`.
2. MEDIUM (test coverage, safety property) - the stall flag's order in `supervisorTick()` is not pinned: mutant V7
   (stall flag after the writes) passes the whole button/safety suite, while it leaves valve 1 on for 700 ms after a
   stall cut (`rv4_stall_mid`). Add a sub-case: stall tick, one loop pass at its valve 1 write, loop stalled 700 ms.
3. LOW (test coverage) - guard `!fuelOn()` -> `!tripFuelOn()` (V2) survives: esccal under a held, reported button with
   the tick between passes is not covered (`rv4_esccal_between`: no report, calibration continues, starter 2000 us).
4. LOW, pre-existing (reduced by this round) - double ERR:E05 / extra E05 after a button report when the esp_timer task
   is preempted between its fuel check and its flag store (explorer setups 8 and 9).
