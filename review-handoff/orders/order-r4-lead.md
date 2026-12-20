# Work order r4-lead — fourth pass, main sketch (carried out by the lead; three LOW findings of the re-verification of 775d300)

Files: `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`, `tests/host/sim/**`.
State before: commit `775d300` for these files (commit `71bb7e6` in between touches only the server).
State after: commit `a6bb8ea` (`git diff 71bb7e6 a6bb8ea` = exactly this work order, 6 files).
Source of the items: `fix/review2/reverify-r3-fw-main.md` + `fix/notes/reverify-r3-fw-main.result.json` (new_defects),
experiments of that verifier in `fix/review2/work/reverify-r3-fw-main/` (`rv3.inc`, `xb.py`).
Binding text: SPEC `fix/SPEC.md` addendum A16 (a-c unchanged; d and e are new and describe this work).

## Items

1. ONE REPORT PER PRESS AT ANY LOOP TIMING. On 775d300 a press gave two `-> [BUTTON]` E-STOP reports when the supervisor
   tick raised its cut inside the loop pass in which the loop debounce accepted the press and the next loop top came
   more than 200 ms later (`buttonSupervisorCut()` recognised "already reported by updateButton()" by a 200 ms window).
   A second emergencyStop() restarts the E-STOP hold and the purge decision.
   Required: one report per physical press whatever the time between loop passes; still one more report for every cut
   of something that was energised again while the button stays pressed (A16 c); no press without a report.
2. ORDER OF THE TWO CORES AT A CUT. On 775d300 (and before) the supervisor wrote the outputs off and raised its flag
   afterwards, and `applyOutputs()` looked at the flags once, before its own writes. A tick between that look and the
   loop's writes left valve / igniter / pump ESC written on again by the loop until the next loop top (pass time), the
   next tick (button still LOW) or the stall cut (button released, loop stalled: up to 800 ms).
   Required: after a cut by the supervisor the cut outputs END off in every order of the two cores' writes, without a
   critical section around the LEDC write; a stop is never later than on 775d300.
3. TEST GAP. Nothing failed when the line that ends the one-time clean-up of the update URL after the SD import
   (`otaUrlMigrate = false`) was removed. Required: a sub-case that fails without it.

## Acceptance
- new sub-cases fail on the 775d300 sketch (items 1, 2) and pass on the new one; a mutant per changed line is killed;
- the previous verifier's own scenarios (`rv3_dup`, `rv3_orders`, `rv3_sweep`, `rv3_url`, `rv3_wrap`) pass on the new sketch;
- `tests/host/run.sh` 3/3, sim 118/118 in both builds, `SIM_UART_ALL=1` exactly the three known failures
  (tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp), default and bench image build with 0 warnings, bench <= 1,290,000 B.
