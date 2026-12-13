# Lead change on top of work order r3-fw-main (same commit)

## What the lead found when reading the delivered sketch
`buttonSupervisorCut()` (delivered):

    if (btnStable == LOW && now - btnPressMs <= 200) return;   // already reported by updateButton()
    if (btnSupPress && !fuelOn() && !ignCmd) return;          // this press already reported (cut flag raised again)
    buttonEstop(); btnSupPress = true;

The second guard was added by the engineer for the re-raise race (the supervisor tick reads "fuel on" just before the loop's
E-STOP clears the commands and raises its cut flag just after the loop cleared it): no second report for the same press.

It is also true in a different situation: the supervisor tick lands INSIDE a loop pass (after the pass handled the flag at
its top, before `applyOutputs()`), which is the usual case on the hardware. `applyOutputs()` then switches the commands
off because the cut flag is pending, and the next loop top finds "nothing energised" and returns silently. With a button
that is still held since a supervisor report (`btnSupPress`), something energised again is therefore cut by the
supervisor (within one tick - fine) but:
- no `EV:A0x` / `-> [BUTTON]` report, no SD row, no E-STOP hold, the purge that the fuel command handed over is not armed
  again;
- `esccal start` (after the ALL-OFF of the 3 s hold): calibration keeps running, the pump ESC output toggles 2000 / 1000 us
  at every tick until a tick happens to fall between two passes (then it is reported) or the 5 s limit.
The delivered scenario "valve1 commanded on again ... cut again and reported" passed because in the simulation timers fire
between loop passes unless a hook says otherwise.

Reproduced in a scratch copy (read hook that advances the time over the next supervisor tick inside `updateButton()`'s
`digitalRead()`): `reports before 1, after 300 ms 1`.

## The change (ECU_ManualV1.ino, 3 places)
- `static bool supBtnForced` - "applyOutputs() switched commands off for a pending supervisor button cut";
- `applyOutputs()`: `if (supBtnCut && (fuelOn() || ignCmd)) supBtnForced = true;` before the forced-off block;
- `buttonSupervisorCut()`: reads and clears the flag first; the second guard is now
  `if (btnSupPress && !forced && !fuelOn() && !ignCmd) return;`.
Nothing in `supervisorTick()` changed: the cut itself is untouched. The change can only add an E-STOP report
(`emergencyStop("BUTTON")`: commands off, E-STOP hold, purge decision) where the delivered code returned silently.

## Tests added (tests/host/sim/scenarios_button.inc, scenario `button_race`)
- hook `btnMidPassHook`: the next supervisor tick runs inside the loop pass, at `updateButton()`'s button read;
- "button held (reported by the debounce | supervisor), valve1 on again, the supervisor tick falls inside a loop pass: cut
  and reported" - the supervisor variant FAILS on the delivered sketch (1 report instead of 2);
- "button held since a supervisor report, after its ALL-OFF: esccal start is cancelled by the next supervisor tick (inside
  a loop pass) and reported" - checked in the pass right after the tick; FAILS on the delivered sketch (calibration still
  active, no report);
- white-box check `!supBtnForced` after each: kills the mutant "flag never cleared".
Not testable in this simulation: the mutant "flag set whenever the cut flag is pending, also with nothing energised"
(needs a tick that raises the flag in the middle of a pass after the commands were cleared in that pass by something else).

## Race re-raise still silent
`button_race` a / b / c (delivered) pass unchanged: in the re-raise the commands were cleared by the loop's own E-STOP
before the flag came back, so `applyOutputs()` never sees "pending cut + something on".
