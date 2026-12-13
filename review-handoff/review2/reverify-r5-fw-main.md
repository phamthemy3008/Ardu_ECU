# Independent re-verification of the stop-button change (commit eab9704 vs eab9704~1 = 1c07dff, sketch == a6bb8ea)

Scope: `git diff eab9704~1 eab9704` = 5 files: `ECU_ManualV1.ino` +1 line (first statement of `buttonEstop()`:
`supBtnForced = false;`), `tests/host/sim/{scenarios_button.inc (+131), harness.cpp, shim/Arduino.h, README.md}`. The
sketch and tests/host/sim are the same at the branch tip e9db3b8 (only RpmV2.h differs there; not in this scope).
Work dir: `fix/review2/work/reverify-r5-fw-main/` (exports `new/` = eab9704, `old/` = eab9704~1; notes `notes.md`).
Nothing was written into the repository. I ran no git write commands. The dashboard harness and the server check were
not run (the lead's instruction).

Tools (mine): `mk5.py` = the previous verifier's `mk.py` adapted to the eab9704 test tree (its shim already has
`simSerAvailHook`; the previous verifier's `rv4.inc` and my `rv5.inc` added); `subs_new.json` (tick points
`RV4_TICK(1..9)`, unchanged from the previous verifier); `mut6.py` = mutants; `rv5.inc` = my experiments
(`rv5_fdup_vary`, `rv5_stall_vary`, `rv5_esccal_vary`, `rv5_newpress`, `rv5_one` = one sweep case with a per-pass trace).

## Verdicts

| item | verdict | short |
|---|---|---|
| R5-1 one report per press | FIXED | the line is correct in every interleaving I explored. All writers and readers are checked. Explorer: 0 duplicate and 0 missing button reports, 0 outputs on again (18,100 + 39,100 schedules). In the R5-1 grid the old sketch gives a duplicate in all 588 command variants and eab9704 in none |
| R5-2 stall-flag pin | FIXED | the sub-case passes on eab9704 and fails on V7. My 24 valid timing and hook-position variants: eab9704 0 bad, V7 24/24 bad |
| R5-3 guard pin `!fuelOn()` | FIXED | the sub-case passes on eab9704 and fails on V2. 11 timing variants: eab9704 0 bad; V2, G3 and G4 11/11 bad |
| R5-4 double E05 (A18 b) | RIGHTLY_REJECTED | no code change, as the lead decided. Counts are the same on both sketches: 22/48/42 and 11/24/21 with single switches, 46/98/88 and 19/54/43 with 700 random double switches |

## R5-1: writers and readers (code read of eab9704)

- `supBtnForced` (a loop-task-only static, not volatile; written and read only on the loop core):
  - set in `applyOutputs()` (l.1608) only while `supBtnCut` is pending and fuel or igniter is commanded;
  - read and cleared in `buttonSupervisorCut()` (l.2697-2698);
  - cleared by the new line in `buttonEstop()` (l.2666).
  Every `applyOutputs()` caller is on the loop task (commands, emergencyStop, allOff, tripEngine, escCal, end of `loop()`).
- `supBtnCut` (volatile): set by the tick (l.1903), and only when it passed its fuel check. It is cleared only at the loop
  top, after `buttonSupervisorCut()` (l.2751). So a mark set in pass N is always consumed at the top of pass N+1. When
  `updateButton()` runs in pass N, the only mark that can be pending is one set in that same pass, after its loop top.
- `btnSupPress`: set by `buttonSupervisorCut()` after its report; cleared in `updateButton()` on a raw HIGH or
  `supBtnHigh` (a HIGH supervisor sample).
- `buttonEstop()` has two callers:
  - `updateButton()`, when the debounce accepts a press (HIGH->LOW) with `btnSupPress` false. The new line acts only here.
  - `buttonSupervisorCut()`, which has already cleared the mark (no-op).
- After the new line, `emergencyStop()` switches the commands off before its `applyOutputs()` calls, so no mark can be set
  during the report.
- Nothing after `updateButton()` in that pass energises fuel or igniter: commands are read in `processSerialRx()` before
  it, and `updateEscCal()`, `updatePurge()` and `updateRamps()` cannot turn fuel or igniter on after `emergencyStop()`.
- Outputs: no output write reads `supBtnForced`. The line can neither lose nor delay a stop; it only affects the report
  guard.

The cases that must still be reported:

- (a) Energise again under a held, reported button: `btnStable` is LOW, so the debounce never accepts and the line never
  runs. Explorer setups 2 and 3 (held and reported by the debounce or by the supervisor, valve1 on again, 3 commands):
  0 report errors in 3,628 single-switch and 7,828 double-switch schedules.
- (b) A press only the supervisor saw: the debounce does not accept, so the line does not run (sweep "missing 0").
- (c) A new press after a release: `rv5_newpress`, 9/9 ok. Press 1 reported, release, fuel and igniter on again, press 2
  (accepted in the pass of the cut with `starter 1250` / `pump 1350` / `valve2 on`, or seen only by the supervisor, or
  normal): 2 reports, 2 EV lines, outputs off.

Explorer (previous verifier's `rv4_ileave`, rebuilt on eab9704 with `mk5.py` + `subs_new.json`):

| sketch | schedules | with a cut | outputs on again | report errors |
|---|---|---|---|---|
| eab9704, single switches | 18,100 | 13,288 | **0** | 112 = setup 9 only (double E05 22/48/42); setup 1 with `starter 1250` / `pump 1350`: 0 / 0 |
| a6bb8ea, setups 1/8/9 | 5,306 | 2,588 | 0 | setup 1 **104 / 80** duplicates, setup 9 22/48/42 |
| eab9704, + 700 random double switches | 39,100 | 28,320 | **0** | 232 = setup 9 only (46/98/88) |
| a6bb8ea, setups 8/9, + 700 random double switches | | | 0 | setup 9 46/98/88, setup 8 E05 after the report 19/54/43 (eab9704: same) |

These are the same as the numbers in the order (a6bb8ea 22/48/42, 11/24/21) and in the engineer's notes.

`rv4_fdup`: a6bb8ea (old sketch + new tests) gives 2 reports for each of the 7 commands; eab9704 gives 1. `rv4_silent`
(A16 d residual): byte-identical on both sketches. `rv4_stall_mid` and `rv4_esccal_between`: PASS on eab9704.

Sweep (`rv4_sweep`) on eab9704:

- Seeds 4242 and 99, 1000 cases each: 0 broke a rule (398/726/3 and 381/749/6, the same as the previous verifier's numbers).
- Extra seeds, 2000 cases each:

| seed | eab9704 | a6bb8ea |
|---|---|---|
| 1 | 0 | not run |
| 7 | 2 | 2 |
| 31337 | 1 | 1 |
| 2026 | 3 | 4 |

All of these breaks are pre-existing:
- "output on again 0.12 ms after the first cut" is the loop's HIGH write followed by its end-check LOW at the same
  instant. Pin log, valve 1: `8.373517 0` (cut), `8.373640 1`, `8.373640 0`. That is the A16 e accepted crossing, and it
  is the same on both sketches.
- Seed 2026, case 131 is the R5-1 duplicate; it is gone on eab9704.
- Seed 2026, case 1418 is a second report that is identical on both sketches (see "New defects", item 1).

## R5-1 sub-cases: fail-ability and timing (`rv5_fdup_vary`)

The repository sub-case was rebuilt with these values varied:

| parameter | values |
|---|---|
| first loop LOW read before t2 | 30.3, 30.5, 31, 35, 45, 49.5 ms |
| acceptance pass entered before t2 | 50 us, 120 us, 1 ms, 10 ms, 25 ms |
| tick at the n-th `Serial.available()` call | 1st, 3rd |
| hook advance past the tick | 200, 300, 2000 us |
| command | the 7 commands + `hb` |

That gives 84 variants per command. Results:
- eab9704: 672 variants, all accepted in the tick pass. Every one has exactly 1 `[BUTTON]`, 1 EV:A03/A04, 1 BUTTON row,
  EV:A02 only for `valve1 off`, and 1 ALL-OFF 2.95-3.1 s after the cut. (`hb` arms the link watchdog; its own later E04
  stop line is not counted.)
- R0 (the a6bb8ea sketch): **588 of 588** command variants have 2 reports (`hb` has 1).

The repository button_race on R0 fails exactly in the 7 new sub-cases (2 `[BUTTON]`, 2 EV:A03/A04, 2 rows). The
fail-ability does not depend on timing luck.

Observation: the "ALL-OFF 3 s after the cut" check does not tell R0 apart, because R0's second report goes through
`buttonSupervisorCut()`, which does not move `btnPressMs` (2999.7 ms on both). It is correct as written.

## R5-2 / R5-3 sub-cases: fail-ability and timing

- R5-2 (`rv5_stall_vary`):
  - Variants: stall age 820 / 849 ms; a loop pass after the supervisor's valve1 / valve2 / igniter / pump-ESC write;
    following stall 60 / 700 / 2000 ms.
  - eab9704: 24/24 ok (all outputs on 0.0 ms, pump 1000 us, one E05, no `[BUTTON]`).
  - V7: 24/24 BAD (valve 1 on for the whole stall; the igniter too at the igniter / pump positions).
  - Own S1 (stall flag between the valve 1 and valve 2 writes): 6/24 BAD. Own S2 (flag after the igniter write): 18/24 BAD.
  - The repository sub-case kills V7, S1 and S2 (button_race:666).
  - Age 801 ms is not a stall at that tick (`age > 800` in whole ms), so the hook never ran. That is a setup of mine, so
    I excluded it.
- R5-3 (`rv5_esccal_vary`):
  - Variants: last pass 10 / 100 / 240 us before the tick; next pass 180 us .. 45 ms later.
  - eab9704: 11/11 ok (reports 1 -> 2, calibration cancelled, pump and starter at 1000 us after the next pass).
  - V2: 11/11 BAD. Own G3 (guard without `!fuelOn()`) and G4 (guard with the valve commands only): 11/11 BAD.
  - The repository sub-case kills V2 (button_race:463/465), G3 and G4.

## Mutants (`mut6.py`, `mut6_a.out`, `mut6_b.out`; each runs button_race, its rv5 variant scenario, and the whole sim if it survives)

| id | mutation | result |
|---|---|---|
| R0 | line removed (= a6bb8ea) | KILLED (7 new sub-cases; rv5_fdup_vary 588 dup) |
| V1, V3, V4, V5, V6, V9 | previous verifier's | KILLED |
| V2 | guard `!tripFuelOn()` | KILLED (463/465) |
| V7 | stall flag after the four writes | KILLED (666) |
| V8 | end check only while commands on | survived, 118/118 - equivalent (as before) |
| S1 / S2 | stall flag between the writes | KILLED |
| G3 / G4 | guard without fuel / with valves only | KILLED |
| P1 | new line moved behind the report | survived 118/118 - equivalent (no mark can be set inside the report) |
| P2 | new line also clears `supBtnCut` | KILLED |
| P3 | mark cleared at every `updateButton()` pass | KILLED (412, the engineer's held-button pair) |
| P4 | mark cleared at every debounce acceptance, also for a supervisor-reported press | survived 118/118 (see below) |
| P5 | `buttonSupervisorCut()` no longer clears the mark | survived 118/118 - equivalent (its `buttonEstop()` clears; the early return only when the mark is false) |
| P6 | mark cleared in `emergencyStop()` | survived 118/118 - differs only when another stop runs in the pass (that stop prints its own EV line; A16 d class) |

P4 is not part of the commit. It differs from eab9704 only when an energise command is handled in the short window
between a supervisor report and the debounce acceptance of the same press. Inside the 1.5 s E-STOP hold that command is
refused (`refuseEnergise`). So P4 differs only after a loop stall of 1.5 s or more inside that window: a test gap for a
hypothetical wrong placement, no action needed.

The lead's own set (`verify_r5_mut`: N5, R0, V2, V7) is the same set as mine, and my results agree.

## Regression hunt: test-harness change

- The shim hook `simSerAvailHook` is declared `extern` in Arduino.h and defined in harness.cpp. Only scenarios_button.inc
  sets it, and it resets the hook to null in the same sub-case. No harness code calls `Serial.available()`.
- Per-scenario verbose outputs, a6bb8ea vs eab9704 (118 each): only button_race differs, with 0 lines removed and 300
  added (the 11 new sub-cases).
- button_race, 3 runs in the default build and 3 in the bench build: byte-identical (md5 6956bbac..., the same as the
  engineer's).
- The README states correctly that every scenario and every sub-case forks (`runOne()`, `subCase()`).
- Added lines contain no reference to rounds, reviews, findings or the scratchpad. The new comment says what the line does.

## Suites (my export of eab9704, own build dirs)

- CI-toolchain compile (core 3.3.11, `compile.sh`):
  - default: 1,228,563 B, 0 warnings, rc 0 (`fix/build/rv5-default`);
  - bench (`-DECU_ENABLE_ARDUINO_OTA=1` + placeholder password): 1,281,818 B (<= 1,290,000), 0 warnings, rc 0
    (`fix/build/rv5-bench`).
  - Both sizes match the engineer's numbers.
- `tests/host/run.sh`: "Host tests: 3 suite(s) passed (egt rpm sim)"; sim 118/118 default and 118/118 bench (`runsh.log`).
- `SIM_UART_ALL=1`: 115/118 in both builds. Exactly tel_help_cfg, cmd_deferred_nvs and rpm_rpmfilter_clamp fail.
- Dashboard harness and server check: not run (the lead's instruction).
- The lead's facts are confirmed: run.sh 3/3 and 118/118 in both builds; 0 warnings in both images; the lead's mutants
  killed.

## New defects

1. LOW, PRE-EXISTING (identical on a6bb8ea, not caused by eab9704): a second E-STOP report for one physical press, after
   a supervisor-reported press, when a supervisor sample falls in the release bounce.
   - Reproduction: `rv5_one`, sweep seed 2026, case 1418 (`SW_ONE=1957555428 DBG_FROM=8.25 DBG_TO=8.8 bin/inew rv5_one`).
   - Sequence:
     - The contact closes at 8.2977 s and opens at 8.7233 s, with bounce until 8.7288.
     - The loop stalls 8.273-8.582 s. The supervisor cuts at 8.374, and the loop top reports it at 8.582
       (`btnSupPress` = 1, the loop's first LOW read).
     - The next loop pass is at 8.7269, on a closed instant of the bounce. A supervisor sample in between saw the contact
       open (`supBtnHigh` = 1), so `btnSupPress` is cleared.
     - The debounce has two LOW reads 145 ms apart, so it accepts a "press" and prints a second `[BUTTON]` and EV:A03.
   - Effect: one extra report line, one extra SD row, the 1.5 s E-STOP hold restarted, and the purge decision taken again
     (it was already purging). No output can be energised. This follows the A16 a definition: a HIGH supervisor sample is
     a release.
   - Suggestion: accept it as a residual (A16 a class) and document it. Do NOT remedy it by treating the level
     `supBtnHigh` as a raw change in `updateButton()`: `supBtnHigh` stays set until the next cut, which comes only with
     fuel on, so that would block the debounce (no report, no 3 s ALL-OFF) while nothing is energised. A code remedy would
     need a one-shot edge from the supervisor.

No defect was introduced by eab9704.
