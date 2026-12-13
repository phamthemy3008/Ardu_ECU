# X-r5-fw-main notes (round 5, sketch: stop-button report + three test pins)

## Status log
- [start] export of fe5930d in fix/work-r5-fw-main/tree (sketch + tests/host/sim == a6bb8ea, diff empty).
- [a] reproduced: verifier's rv4_fdup rebuilt from the pristine export copy (exp/mk.py, exp/base = untouched export):
  sketch a6bb8ea -> 2 reports for each of the 7 command variants (starter 1250, pump 1350, valve2 on, ign off, valve1 off,
  pump 1300, starter off), 'hb' 1; with `supBtnForced = false;` first in buttonEstop() -> 1 report for all 8.
- [R5-1..R5-3 written in the export] sketch line added; shim hook simSerAvailHook (Arduino.h + harness.cpp); button_race
  sub-cases: 7 x "supervisor cut inside the pass in which the debounce accepts the press, before that pass handles '<cmd>'",
  "esccal ... (between two loop passes)", "loop stalled 820 ms ... loop pass runs while the supervisor writes its stall cut".
  Helpers btnSerHook / btnOutOnUs. button_race PASS on the new sketch.
- [b] fail-ability (exp/mut5.py, sketch copies + export tests): R0 (line removed = a6bb8ea) KILLED (2 [BUTTON], 2 EV:A03/A04
  for all 7 variants); V7 KILLED (valve1 HIGH 700.0 ms); V2 KILLED (no report, calibration active, pump/starter 2000 us).
- [c, running] full mutant list exp/mut5.py -> exp/mut_all.out (2 workers; survivors also run through the full sim).
  Own mutants of the new line: N1 reset moved behind the report: SURVIVED (equivalent: after emergencyStop() the commands
  are off, its applyOutputs() calls cannot set the mark); N2 reset in updateButton() after the call: SURVIVED (equivalent,
  same reason); N3 reset also clears supBtnCut: KILLED (button_race, cut flag pending checks); N4 reset in updateButton()
  before the call: SURVIVED (equivalent to the fix by construction); N5 reset at every updateButton() pass: SURVIVED but
  NOT equivalent (loses the report when, under a held reported button with something energised again, the tick falls at
  the serial read before a command that writes the outputs) -> added sub-case pair "button held (reported by the
  debounce/supervisor), valve1 on again, the supervisor tick falls inside a loop pass before it handles 'starter 1250':
  cut and reported" (tests only; must kill N5 - to verify).
- [c done] mut_all.out + mut_rerun.out (final tests): R0 KILLED (button_race, 7 new sub-cases: 2 [BUTTON]/2 EV:A03/A04);
  G1-G7, A1-A7, T1, T1a, T1b KILLED (button_race); U1 KILLED (ota_url_typo:232); U2 KILLED (tel_cfg_repair:566/100);
  V1-V7, V9 KILLED (V3 by 8 scenarios, others button_race; V7 by the new stall sub-case: valve1 700.0 ms; V2 by the new
  esccal-between sub-case: no report, cal active, pump/starter 2000 us); V8 SURVIVED full sim 118/118 (equivalent, as
  the verifier found). Own: N1, N2, N4 SURVIVED full sim (equivalent), N3 KILLED, N5 KILLED by the added held-button
  sub-case pair (button_race:412 "the cut is reported (1 [BUTTON] lines)").
- [e partial] full sim outputs base vs new, default and bench: 118/118 each; per-scenario blocks identical except
  button_race (only 11 lines added = the 11 new sub-case ok-lines, 0 removed) -> no other scenario changed by the hook.
- [d] explorer (exp/mk.py on the pristine export tests + rv4.inc; inew5 = new sketch + tick points, iold5 = a6bb8ea):
  inew5 all setups (kinds 0-9, single switches): 18,100 schedules, 13,288 with a cut, outputs bad 0, reports bad 112 =
  only setup 9 double E05 (22/48/42), setup 8 E05 after the button report 11/24/21 (allowed by the rule);
  kind 1 'debounce accepts in the pass' with starter 1250 / pump 1350: 0 report-bad (a6bb8ea 104/80).
  iold5 kinds 8,9: 11/24/21 and 22/48/42 -> R5-4 counts unchanged by R5-1.
  sweep inew5 SW_N=1000: seed 4242 0 broke a rule (cut 398, debounce 726, E05 3); seed 99 0 broke (381 / 749 / 6).
  rv4_silent: inew5 output identical to iold5 (A16 d residual unchanged). rv4_fdup / rv4_stall_mid / rv4_esccal_between PASS.
- [f] compile (core 3.3.11, --jobs 1): default 1,228,563 B, bench 1,281,818 B (<= 1,290,000), 0 warnings each
  (exp/compile_default.log, exp/compile_bench.log; build dirs fix/build/r5-default, r5-bench).
- [d x700] inew5 RX_EXTRA=700, all setups: 39,100 schedules, 28,320 with a cut, outputs bad 0, reports bad 232 = only
  setup 9 double E05 46/98/88; setup 8 E05-after-report 19/54/43 (allowed). iold5 (a6bb8ea) kinds 8,9 x700: identical
  counts (46/98/88, 19/54/43) -> R5-4 not raised by R5-1.
- [e] tests/host/run.sh in the export (TMPDIR in exp/tmp): 3/3 suites (egt 30/30, rpm all passed, sim 118/118 default +
  118/118 bench) -> exp/runsh.log. SIM_UART_ALL=1: 115/118 in both builds, failing exactly tel_help_cfg,
  cmd_deferred_nvs, rpm_rpmfilter_clamp. button_race 3 runs default + 3 runs bench: byte-identical (md5 6956bbac...).
  New sub-cases are sub-cases of button_race (no new scenario; count stays 118).
- [g] README: simSerAvailHook (and the existing simPwmWriteHook) described, fork isolation of hooks, serial-read order in
  Limits, coverage row extended. Grep of all added lines: no round/review/finding/scratchpad references.
- [DELIVERED] fix/work-r5-fw-main/deliver/ (5 files) + deliver.sha256 (sha256sum -c OK). Files unchanged between fe5930d
  and HEAD 1c07dff and not modified in the working tree (only RpmV2.h is) -> apply cleanly.
- DONE.

## R5-1 analysis (writers / readers)
supBtnForced: set only in applyOutputs() (pending supBtnCut + fuel/igniter commanded); read+cleared in
buttonSupervisorCut() (loop top, every pass with a pending flag); new: cleared first in buttonEstop().
buttonEstop() callers: updateButton() on the debounce's HIGH->LOW acceptance when the press is not the supervisor-reported
one (btnSupPress false), and buttonSupervisorCut() (already cleared there -> new line is a no-op on that path).
So the line only acts in the debounce acceptance pass, and only on a mark set earlier in that same pass (the loop top of
every pass consumes a pending flag + mark). That mark records a cut that happened BEFORE the debounce report, and the
report (emergencyStop: commands off, EV line, [BUTTON]) follows it -> the cut is reported. After the line,
emergencyStop() switches the commands off before its applyOutputs() calls, so no new mark can be set inside buttonEstop();
nothing after updateButton() in the pass energises fuel/igniter (commands are read in processSerialRx() before it).
Cases that must still report: (1) energise again under a held, reported button: btnStable already LOW -> updateButton()
never calls buttonEstop() -> mark kept -> reported by buttonSupervisorCut() (button_race:321/343 sub-cases pass);
(2) press only the supervisor saw: debounce never accepts -> line never runs; (3) new press after a release: the
release clears btnSupPress, the new cut is reported by whichever comes first (loop top or debounce); a mark set before
the debounce's report in the same pass is covered by that report. The guard of buttonSupervisorCut() is unchanged.

## Decisions / deviations
- R5-1 candidate accepted unchanged (analysis above); the guard of buttonSupervisorCut() untouched.
- Extra (tests only): sub-case pair for the held-button cut with the tick at the serial read before 'starter 1250',
  added because own mutant N5 (mark cleared at every updateButton() pass) survived the suite without it and is not
  equivalent (loses the report of a cut of something energised again under a held, reported button).
- R5-2 sub-case reuses the existing btnRaceHook (loop pass at the supervisor's valve-1 LOW write, as the existing
  sub-cases do); V7 is killed with it (valve1 HIGH 700.0 ms). Outputs are measured from the end of the tick through the
  700 ms stall for valve 1, valve 2, igniter and pump ESC (new helper btnOutOnUs()).
- R5-3: the starter ESC is checked at 1000 us right after the reporting pass (the cooling purge ramps it afterwards).

## Evidence
