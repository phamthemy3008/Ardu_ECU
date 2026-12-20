# Round 4 (lead): stop-button report guard, order of the two cores at a cut, one test pin  — commit a6bb8ea

Work order: `fix/orders/order-r4-lead.md`. Scratch copy the work was done in: `lead_r4/` (export of 775d300 + the 6 files).
Mutation tooling: `lead_r4_mut/` (`mut.py`, `all.py`, results `all.out`; the previous verifier's scenarios adapted in
`lead_r4_mut/rv/`).

## Sketch changes (ECU_ManualV1.ino, 3 places, +13 / -6 lines)

1. `buttonSupervisorCut()` — one guard instead of two:

       const bool forced = supBtnForced; supBtnForced = false;
       if ((btnStable == LOW || btnSupPress) && !forced && !fuelOn() && !ignCmd) return;
       buttonEstop(); btnSupPress = true;

   "This press is already reported" = the debounced state is LOW (reported by `updateButton()` when it accepted the
   press) or the supervisor-press mark is set (reported here). The 200 ms window (`now - btnPressMs <= 200`) is gone.
   The second half ("nothing energised since that report") is unchanged from round 3.
2. `supervisorTick()` — the flag (`supTrip` / `supBtnCut`, with `supStallMs` / `supBtnCutMs` / `supBtnHigh`) is raised
   BEFORE the four output writes (valve 1, valve 2, igniter LOW, pump ESC safe). Conditions and values unchanged.
3. `applyOutputs()` — after its own writes: `if (supTrip || supBtnCut) {` valve 1, valve 2, igniter LOW, pump ESC safe `}`.

Why 2 + 3 close every order (reasoning; the tests below cover the orders that hooks can reach):
- all of the loop's regular writes happen before its end check. End check sees no flag -> the tick's flag was raised
  after it -> all of the tick's writes come after all of the loop's writes -> off.
- end check sees a flag -> the loop writes off after it; the tick's writes are off as well -> off in every interleaving.
  Pump ESC (two calls of ledcWrite on one channel from two cores): the loop's last duty write is the safe value and
  nothing writes another value after it, so the latched duty is the safe value whichever update comes last.
- a flag consumed by the loop top between the tick's flag write and its output writes: the loop top either reports
  (commands off) or returns silently only when the commands are already off -> the loop's later writes are off.
No critical section: `ledcWrite` may take a lock; the supervisor already called it from the timer task before this round.
Accepted: a cut output can carry a pulse of about a microsecond when the loop's write and the cut cross.

Accepted residual of the guard (by reading, no test - no hook point between the loop top and processSerialRx()):
button held and already reported, something energised again, cut by the supervisor in a tick that falls inside a loop
pass BEFORE that pass handles the operator's own off command for it: the commands are off before `applyOutputs()` ->
no forced mark -> no E-STOP report for that cut. State = the operator's own off. On 775d300 the same corner existed
for presses reported by the supervisor; it now also applies to presses reported by the debounce (SPEC A16 d).

## Tests (tests/host/sim)
- shim: `simPwmWriteHook(pin, written)` called in `ledcWrite()` before and after the duty is stored.
- `button_race` (scenarios_button.inc), new or changed sub-cases:
  - d (white box): cut flag raised again right after the loop reported the cut and switched the commands off: one
    report, hold timed from a cut. (The flag is set by the test itself: the state "flag raised between the tick's fuel
    check and the loop's handling" has no hook point.)
  - commanded on again under a held button: valve 1 and igniter variants x (reported by debounce | supervisor);
  - supervisor cut inside the pass in which the debounce accepts the press, next pass 300 / 1000 ms later: one report;
  - tick inside applyOutputs() (after its flag look, at its igniter write) and loop pass while the supervisor writes
    its outputs, x (debounce | supervisor), button released, loop stalled 700 ms: valve 1 stays off;
  - pump ramping, cut inside applyOutputs() before its pump ESC write lands: pump ESC stays at the safe value, valves
    and igniter off;
  - held button, pump on again, a loop pass with a new pump command right after the supervisor's pump ESC write: safe;
  - loop pass blocked 0.85 s, the stall cut falls inside its applyOutputs(): valve 1 stays off, E05.
- `ota_url_typo`: loadcfg of a file with another otaurl, then `set ota url <earlier default>`: the URL is kept.

## Results
- new sub-cases on the 775d300 sketch: duplicate-report sub-cases FAIL (2 reports at 300 and 1000 ms); tick inside
  applyOutputs() FAIL (valve 1 on for 700.0 ms after the cut; stall variant 40.0 ms); with the change: PASS,
  output identical over 3 runs.
- mutants of the changed lines: 19, all killed (guard: no `btnStable == LOW ||`, no `|| btnSupPress`, no `!forced`,
  no fuel/igniter terms, no guard, no `!ignCmd`, no `!fuelOn()`; applyOutputs(): no end check, no pump write, no
  valve 1 / valve 2 / igniter write, only one of the two flags (x2); tick: old order, pins before the flag, pump
  before the flag; config: SD reset of the migrate flag removed (ota_url_typo), NVS reset removed (tel_cfg_repair)).
- the previous verifier's scenarios on the new sketch: rv3_dup PASS (FAIL on 775d300), rv3_url PASS, rv3_wrap PASS,
  rv3_orders 140 orders 0 broke a rule, rv3_sweep 3 seeds x 3000 cases: 0 broke a rule, 0 lost, fuel output HIGH again
  after a button cut: longest 0.00 ms (775d300, same seeds: 4 / 1 / 5 cases broke a rule, HIGH again up to 342.45 ms).
  Note: `rv3.inc` decides "fresh cut" from the write order; adapted with `-DRV_NEW_ORDER=1` (flag and time compare).
- clean clone 71bb7e6 + the 6 files: tests/host/run.sh 3/3 (sim 118/118 in both builds), default image 1,228,547 B,
  bench image 1,281,802 B, 0 warnings, SIM_UART_ALL=1 115/118 (the three known failures) in both builds.
