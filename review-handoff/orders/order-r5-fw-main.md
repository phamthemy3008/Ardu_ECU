# WORK ORDER r5-fw-main  (round 5, sketch: stop-button report + three test pins)

Source: the independent verification of a6bb8ea: `fix/review2/reverify-r4-lead.md` (sections "NEW: duplicate report
from a stale forced mark", "Own mutants", "New defects"), structured result `fix/notes/reverify-r4-lead.result.json`,
experiments in `fix/review2/work/reverify-r4-lead/` (`rv4.inc` = scenarios rv4_fdup, rv4_stall_mid, rv4_esccal_between,
rv4_silent, rv4_sweep, rv4_ileave; `mk.py` = builds the sim from a sketch copy with the extra hook points; `mymut.py` =
mutants V1-V9; `subs.py`). The lead's mutants of round 4: `SCR/lead_r4_mut/` (A1-A7, G1-G7, T1, T1a, T1b, U1, U2).
SPEC addenda A16 (round 4) and A18 (this round) are binding.

FILES YOU MAY CHANGE: `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino` (item R5-1 only) and
`tests/host/sim/**`. Nothing else.
WHERE YOU WORK: NOT in the repository working tree (another engineer is editing other files there right now, and the
sim suite compiles those files). Export the branch tip into your own directory and do everything there:
`mkdir -p SCR/fix/work-r5-fw-main && git -C <repo> archive fe5930d | tar -x -C SCR/fix/work-r5-fw-main/tree`
(the sketch and tests/host/sim there are the state of a6bb8ea). DELIVERY: copy every file you changed or added to
`SCR/fix/work-r5-fw-main/deliver/<path relative to the repository root>` and write
`SCR/fix/work-r5-fw-main/deliver.sha256` (sha256sum of each delivered file, paths relative to the repository root).
The lead applies the delivery to a clean clone, re-runs the suites and commits.

## Items

R5-1 (low, introduced by round 4) - one E-STOP report per press also when a command of the same loop pass was
  switched off by the supervisor's cut before the debounce accepts the press. Sequence and numbers: report section
  "NEW: duplicate report ...". LEAD DECISION: `supBtnForced = false;` as the first statement of `buttonEstop()` (the
  debounce's own report covers a forced switch-off made earlier in the same pass) - the verifier's candidate, which it
  ran through all button scenarios and 18,100 explorer schedules. Before you accept it, read every writer and reader
  of `supBtnForced`, `supBtnCut`, `btnSupPress` and convince yourself that no cut of something energised AFTER that
  report can lose its report through the new line (the report must still come for: energise again under a held,
  reported button - button_race:367; a press that only the supervisor saw; a new press after a release). Do NOT
  change the guard of `buttonSupervisorCut()` (`(!forced || btnStable == LOW)` is wrong: it fails button_race:367).
  If you find the candidate wrong or insufficient, say why with a reproduction and propose the smallest alternative.
  Test (repository suite, FAIL-able: 2 reports on the sketch of a6bb8ea, 1 with the change): a button_race sub-case
  "the debounce accepts the press in a pass that also handles a command; the supervisor's second LOW sample falls
  inside that pass before the command is handled", for each of `starter 1250`, `pump 1350`, `valve2 on`, `ign off`,
  `valve1 off`, `starter off` and the remaining variant of rv4_fdup: exactly one `-> [BUTTON]` line and one E-STOP
  event for the press (the `valve1 off` variant also prints the command's own EV:A02), ALL-OFF 3 s after the press and
  not later because of a restarted hold. It needs a hook at `Serial.available()` in the shim: add it the way
  `simPwmWriteHook` was added (reset in every sub-case; no other scenario may change: compare the full sim output of
  the unchanged scenarios before / after).

R5-2 (medium, test gap, safety property) - pin the position of the stall flag: in `supervisorTick()` the flag
  (`supTrip`) is raised BEFORE the output writes also in the stall branch. Mutant V7 (stall flag after the four
  writes, button flag kept first) passes the whole suite today. Add the sub-case of `rv4_stall_mid`: loop stalled
  820 ms with fuel on, button not pressed; at the supervisor's valve-1 LOW write in the stall tick one loop pass runs
  (simPinWriteHook), then the loop stalls 700 ms: valve 1, valve 2 and igniter LOW and pump ESC 1000 us all the time;
  exactly one ERR:E05 afterwards. Must FAIL with V7 (valve 1 HIGH 700 ms).

R5-3 (low, test gap) - pin `!fuelOn()` in the guard of `buttonSupervisorCut()` against `!tripFuelOn()` (mutant V2):
  sub-case of `rv4_esccal_between`: ALL-OFF done, hold over, button still held and reported, `esccal start`, the
  supervisor tick BETWEEN two loop passes: the next pass reports the cut (second `-> [BUTTON]`), the calibration is
  cancelled and the starter ESC is at 1000 us. Must FAIL with V2 (no report, calibration active, starter 2000 us).

R5-4 (low, older than round 4; NO CODE CHANGE - lead decision A18 b) - ERR:E05 can be printed twice for one stall, or
  E05 can follow a button report after a stall of more than 800 ms, when the timer task is preempted between its
  fuel check and its flag store (explorer setups 8 and 9). The second emergency stop finds everything off; a second
  report line is harmless. Nothing to do except: confirm with the explorer that R5-1 does not raise these counts
  (a6bb8ea: 22 / 48 / 42 and 11 / 24 / 21 schedules) and say so in your notes.

## Acceptance (numbers into your notes and the structured result)

 a. rv4_fdup on the sketch of a6bb8ea: 2 reports for each of the 7 command variants (reproduce first); with R5-1: 1.
 b. The three new sub-cases pass; each FAILS on the right mutant: "R5-1 line removed" (= sketch of a6bb8ea), V7, V2.
 c. Mutants: the lead's 19 (A1-A7, G1-G7, T1, T1a, T1b, U1, U2 - note that U2 is killed by tel_cfg_repair, not by
    ota_url_typo) and the verifier's V1-V9 on the new sketch + new tests: every one killed except V8 (equivalent: the
    end check when the commands are already off); add mutants of your own for the new line (e.g. the reset moved
    behind the report; the reset placed in `updateButton()` after the call; the reset also clearing `supBtnCut`) and
    report each result.
 d. The verifier's explorer and sweep on the new sketch (build with its `mk.py`): rv4_ileave all setups incl. the
    700 ms stall variants: 0 schedules with a cut output on again, no duplicate and no missing button report;
    rv4_sweep 2,000 cases (seeds 4242 and 99): 0 rule breaks; rv4_silent unchanged (SPEC A16 d residual).
 e. Complete `tests/host/run.sh` in your export: 3 / 3 suites, sim 118 / 118 in both builds (say so if you added
    scenarios instead of sub-cases; prefer sub-cases); `SIM_UART_ALL=1`: 115 / 118 with exactly tel_help_cfg,
    cmd_deferred_nvs, rpm_rpmfilter_clamp failing, in both builds; button_race three runs byte-identical.
 f. CI-toolchain compile of the sketch from your export, default and bench build: 0 warnings, sizes (a6bb8ea:
    1,228,547 B and 1,281,802 B; the bench build must stay <= 1,290,000 B).
 g. `tests/host/sim/README.md` describes the new hook; the comment at the new line says what the code does - no
    references to rounds, reports or findings anywhere in delivered files.

SHARED MACHINE (4 CPUs; a browser test harness with tight timing is running for another group): `nice -n 10` for every
compile, build, test run and loop; never more than 2 jobs in parallel. No git write commands, no version bump.
Notes file: `fix/notes/X-r5-fw-main.md` (status log first, keep it current).
