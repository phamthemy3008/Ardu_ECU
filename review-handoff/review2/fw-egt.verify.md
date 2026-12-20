# fw-egt verification (independent verifier, final round)

Scope: findings fw-egt-1..4 from fix/review2/fw-egt.md plus a search for what that review missed in the EGT chain
(EgtGuard.h + integration in ECU_ManualV1.ino).
Work dir: SCR/fix/review2/work/fw-egt-v/ . The repo was only read.
Header under test: a copy of the repo EgtGuard.h (`EgtGuard.repo.h`, byte-identical to the repo).

## Method
- I read EgtGuard.h completely, and in the .ino: updateEgt / egtRefresh (524-611), emergencyStop / allOff / tripEngine /
  updatePurge (1383-1497), refusals (1500-1530), telemetry (1754-1760), the SD row (1228-1240), the fuel command handlers
  (2150-2230), setupDelay and the loop order.
- I read SPEC 2.2, 2.3 and 8 (A12, A13), curated-mod-egt.md and the F2 notes (rules, deviations, OPEN items).
- I rebuilt every reviewer experiment I relied on from source against the repo header copy:
  - exp_one, exp_pat, exp_cjgap, exp_false, exp_restart_glitch, exp_lock and myreplay.
  - exp_hide2, exp_sparse, exp_e03flicker and exp_slip2. Their outputs are byte-identical to the reviewer's r_*.out.
- I rebuilt the whole-firmware sim from a fresh copy of the repo (tree/ + the reviewer's three scenarios + two of my own)
  and re-ran the reviewer's mutation script from my own directory.
- New experiments:
  - exp_bursts: E03 sensitivity to periodic isolated bursts.
  - exp_single: the smallest single burst that trips E03.
  - exp_flaprand: replica of the unit test's random bursty model.
  - exp_gapstep: the cost of the fw-egt-2 fix.
  - Fix candidates fix1 (the reviewer's), alt, fix2 and N2, run through all of the above, the replay, the unit tests and
    the full sim.

## Verdicts

| id | verdict | severity (corrected) | proof |
|---|---|---|---|
| fw-egt-1 | CONFIRMED | medium | Reproduced exactly (see below). The suggested fix1 is NOT side-effect free; a better tested fix exists (fix2). |
| fw-egt-2 | CONFIRMED | low | exp_cjgap and sim r_cold_cj_slip reproduce the false E02. The first suggested fix (allowance ~830 C/s x gap) would NOT catch the measured case; deleting `!gapSeen_` (N2) fixes it (tested). |
| fw-egt-3 | CONFIRMED | medium (raised) | Sim r_unplugged_estop reproduces the 60.1 s spin at 1300 us. Worse than stated: an ALREADY running starter is kept at its own setting (1600 us measured) for 60 s with an invalid EGT, and for 5 s with a valid cold EGT (V1 below). |
| fw-egt-4 | CONFIRMED | low | mut.py re-run from my dir: 19/30 killed, the same 11 survivors. N12/N21/N29 are equivalent by code reading, so 8 behaviour-changing survivors remain. |

### fw-egt-1: hidden over-temperature (CONFIRMED, medium)

**Code.**
- EgtGuard.h:154-165: after a gap of more than 600 ms, frames are paired; a frame more than 100 C off restarts the pairing.
- :161: the pair yields a provisional sample, `confirmed=false`.
- :114: `return fuelOn && confirmed && over && n >= 2` means a provisional sample can never complete E02.
- :148 and :128: E03 counts only FAULT/INVALID reads (>= 13 of 24) or 1000 ms of continuous `!ok`.
- Effect: a cycle "4-5 fault reads, then good frames in which the first agreeing pair is the last pair" yields exactly one
  provisional sample per cycle and never a confirmed one.

**Reproduced, module (exp_one, 5 ms / 4-10 ms / 8-17 ms loop, 100 and 300 C/s ramps to 1000 C).**

| pattern | runs without a trip | EGT shown valid | max bad reads /24 |
|---|---|---|---|
| FFFFFHLHLHH | 57 of 66 | 42-45 % | 12 |
| FFFFHLHH | 26 of 48 | about 60 % (invalid only about 40 %) | 12 |
| FFFFHLHLHH | 35 of 60 | | |
| FFFFHLHLHLHH | 27 of 72 | | |

- FFFFFHLHLHH shows values up to 1000 C; the longest invalid stretch is 720-798 ms.
- The FFFFHLHH case shows the hole is not only the A13(a) invalid-time wording. It is the "provisional can never
  complete" rule: the samples are over, but none is ever confirmed.

**Reproduced, whole firmware (own sim build, r_hidden_overtemp).**
- 18/40 WEB_DATA lines valid, 17 of them above 800 C (max 1032.0).
- 0 ERR:E0x, pump 1300 us, valve1 on, for 20 s.

**Likelihood.** It needs a periodic structure: gaps of more than 480-600 ms plus good frames that disagree by more than
100 C in a specific order. Random bursty faults never produced it (the reviewer's exp_rand). Field likelihood is low;
the consequence is loss of the automatic over-temperature cut while fuel flows. Medium is kept.

**The reviewer's fix1 has a hazard the report understates.** fix1 counts unconfirmed restart frames as bad reads.

| check | current firmware | fix1 |
|---|---|---|
| exp_bursts (k fault reads, m good reads, repeated, steady 600 C): 5-6 fault reads (one restart each) | trips only for m <= 4 | trips for m <= 12, i.e. a 600-720 ms OPEN burst every ~2 s while the EGT is invalid only ~7-12 % of the time |
| exp_flaprand (replica of the unit test's random bursty model, 300 cases) | identical to the reference model | trips in 14 cases where the reference never trips, and earlier in 136 cases |
| exp_single (smallest isolated burst that trips) | 12 reads at a 120 ms period | 11 reads |
| unit test "E03: flapping sensor" | passes | fails with 150 mismatches |

- The reviewer says fix1 only needs the test adapted because of power-up priming; that is wrong. The random model
  primes 2 s before fuel. The mismatches are the higher sensitivity.
- fix1 is still a defensible policy, but it changes the E03 threshold. It is no longer ">= 13 of 24 bad reads" as the
  header, F2 and A13 describe, so the lead must decide it explicitly.

**Recommended fix (fix2, tested): E03 also fires when, with fuel on, no CONFIRMED sample has been accepted for >= 1800 ms.**
EgtGuard.fix2.h, 4 lines:
- In update(): `if (confirmed) { ...; confMs_ = nowMs; haveConf_ = true; }`
- In e03():
  ```
  if (!fuelOn || !fuelWas_) fuelSinceMs_ = nowMs; fuelWas_ = fuelOn;
  bool noConf = fuelOn && nowMs - fuelSinceMs_ >= 1800 && (!haveConf_ || nowMs - confMs_ >= 1800);
  ```
  and pass `noConf ? 24 : bad` to poll().

fix2 results:

| check | fix2 result |
|---|---|
| exp_one: the 5 patterns above | 0 runs without a trip; E03 within ~1.8 s of the pattern start |
| exp_bursts table | identical to the current firmware |
| exp_flaprand | identical to the current firmware (0 extra, 0 earlier) |
| exp_single (period 120/125/130/135 ms) | 12/11/11/10 reads, identical to the current firmware |
| unit tests | 28/0, no test change |
| own replay (HOLD/NEAR/STRS x 3 seeds) | 0 E02, E03 only the 2 legitimate ECU019 events at identical timestamps |
| full sim with fix2 + N2 | 94 PASS; only the 2 review scenarios that assert the defects now "fail", i.e. the defects are gone: r_hidden_overtemp ends with `ERR:E03|EGT_INVALID|FAULT=OPEN` at 9.73 s, r_cold_cj_slip has no E02 |

- First version caveat: my first fix2 draft initialised `fuelSinceMs_` only when fuel was seen off. It falsely tripped
  replay files that start with fuel already on. The `fuelWas_` edge above is required; test it.
- Residual with fix2: exp_pat (HLF, length <= 9, DL 400) still finds patterns with "LL", e.g. FHLLHHFFF and FFFFLLHH.
  - These need 2 agreeing wrong frames per cycle: the documented median-of-3 limit, F2 OPEN item.
  - fix1 closes them too, at the sensitivity cost above. fix1 and fix2 can be combined if the lead accepts that cost.
- Alternative "alt" (let a provisional sample complete E02 when n >= 2):
  - It also closes all 5 patterns and leaves the replay at 0 E02.
  - But it breaks 2 unit tests that pin D4's strict reading.
  - Votes have no time expiry, so a single +100 C glitch in a restart pair plus an old over vote can trip a near-limit
    engine.
  - exp_false at 720 C: false-E02 patterns at a 62 % fault share instead of 75 %; E03 races them anyway.
  - Not recommended.
- Must be tested for any fix: the full replay, exp_single (isolated-burst threshold unchanged), the flapping unit
  test's reference model, fuel-on edge handling, and a new unit test for the "no confirmed sample" rule.

### fw-egt-2: cold-junction blind zone after a gap (CONFIRMED, low)

**Code.** EgtGuard.h:225 `tcBad = fabsf(ref) < 3.0f && haveGood_ && !gapSeen_ && ...`. Line 222's tolerance lets a <<1
word through at |CJ| <= 0.5 C and a >>1 word at |CJ| <= 2 C.

**Reproduced.**
- exp_cjgap:
  - <<1 at CJ 0.25/0.5 C and true 450/600 C: shown 900/1200, E02.
  - >>1 at CJ <= 2 C and true 300-600 C: shown halved, then E02 through the projection (2 E02 per case).
- Sim r_cold_cj_slip: `EV:A03|EGT=900.0`, then `ERR:E02|PEGT=900.0|EGT=900.0` at a true 450 C.
- Conditions: a cold board (CJ 0-2 C), a fault burst longer than 600 ms, then 2 consecutive slipped words.
  Low likelihood; the consequence is a nuisance E02 (flame-out). Low.

**Fix guidance correction.**
- The reviewer's first option ("allowance ~830 C/s x gap duration") does not catch the measured case. At a 720 ms gap
  the allowance is about 600 C, more than the 450 C slip step.
- The minimal fix is to delete `!gapSeen_ &&` (exactly the surviving mutant N2). Tested:

| check | N2 result |
|---|---|
| exp_cjgap | 0 E02 in every row whose true EGT is below the limit; value never shown wrong |
| replay | 0 E02, 2 legitimate E03 |
| exp_lock, 300k prefixes | never stuck; worst recovery 619 ms (current firmware 750 ms); worst wrong-but-valid time unchanged (491 ms) |
| unit tests | pass unchanged |

- Cost (exp_gapstep): at |CJ| < 3 C, if the real TC moved more than 100 C during the gap, 2 frames are rejected
  (counted as bad reads) and recovery takes 360 ms instead of 120 ms.
- That moves the single-burst E03 threshold from about 12 to about 10 reads in that narrow case. It is fail-safe, but
  it must be stated and tested.
- Add a unit test that pins it.

### fw-egt-3: E-STOP with an invalid EGT moves the starter (CONFIRMED, raised to medium; owner decision for question g)

**Code.** ECU_ManualV1.ino:1402-1413:
- If the starter target is above 1000, the starter is left as it is.
- Else, if `!egt.ok || egt.c > 80`, the starter target becomes 1300.
- updatePurge (1474-1497) ends the purge after 5 s of valid EGT < 80 C. Otherwise it ends at 60 s (EGT never valid)
  or 120 s.
- This is exactly SPEC 2.2 (fail-closed purge, "if the starter is already running leave its setting").

**Reproduced.** r_unplugged_estop: TC unplugged, nothing ever on, a 60 ms button press. Result `EV:A03|EGT=ERR`,
starter pad 1300 us, `EV:A06|COOL_TIMEOUT` after 60.1 s.

**Worse than stated (my scenario V1, scenarios_review.inc in my tree).** Bench starter test `starter 1600`, then
`estop`:
- TC unplugged: `EV:A03|START=1600`. The starter stays at 1600 us for 60.0 s and ends with `EV:A06|COOL_TIMEOUT`.
- Valid cold EGT (25 C): the starter stays at 1600 us for 5.0 s and ends with `EV:A06|COOL_DONE|EGT=25.0`.

So E-STOP never stops a running starter at once. With an invalid EGT it keeps it at the operator's speed (up to 2000 us)
for a minute.

**Small correction.** Not only `alloff` / the 3 s button hold end it. Any operator `starter ...` command also takes over
(SPEC 2.2).

**Fix guidance (owner decision).**
- Purge on an invalid EGT only if fuel or the igniter was on recently, or the last valid EGT was above 80 C. Otherwise
  print EV:A04 and stop the starter.
- Decide separately whether E-STOP should stop an already running starter when no fuel was used.
- Hazard of the fix: a RAM "was live" flag is lost on a reboot at speed (brownout/WDT). After a reboot whose reset
  reason is not POWERON, keep the fail-closed purge, or keep the flag in RTC no-init memory.
- Must be tested:
  - TC fails mid-run, then E-STOP: must purge.
  - TC unplugged, never fueled, then E-STOP: no motion.
  - Reboot at speed with a failed TC: must purge.

### fw-egt-4: test gaps (CONFIRMED, low)

**Re-run.** 30 mutants, 19 killed. Survivors: N2, N3, N4, N5, N10, N12, N20, N21, N28, N29, N30.
- N21 is equivalent: expire() runs first in e03(), so `hasSample_ == ok()`.
- N29 is equivalent: lsqSlope filters by age; the in-window set is the same suffix of the newest 5.
- N12 is equivalent for any read period of 100 ms or more: 3 samples span at least 200 ms.
- The 8 behaviour-changing survivors are real gaps.

**Tests to add.**
- A test for whichever fix of fw-egt-2 is chosen; N2 itself becomes the fix, so the test must pin the new behaviour.
- A test for the fw-egt-1 fix ("no confirmed sample" rule).
- A flapping case built from INVALID words (pins N20).
- An N3/N28 case: cold-CJ step adoption followed by tracking.

## Missed by the reviewer (new)

**V1 (medium): E-STOP keeps an already running starter at its commanded speed.** See fw-egt-3 above. The reviewer
tested only the "starter off" branch that moves to 1300 us. The `startTargetUs > ESC_SAFE_US` branch (ino:1402-1403)
keeps any operator starter setting:
- 60 s with an invalid EGT (the EGT-dependent PURGE_MAX_NO_EGT_MS);
- 5 s even with a valid cold EGT.

Measured in the sim (1600 us). This belongs to the owner decision on question (g).

**Fix-guidance errors in the report (not code defects, but acting on them would be harmful or ineffective).**
- fw-egt-1 fix1: the side-effect claim is wrong. fix1 raises the E03 sensitivity to periodic 600 ms bursts and changes
  14/300 + 136/300 random cases. Prefer fix2.
- fw-egt-2: the allowance option is ineffective at the gap lengths that cause the defect. Use N2.

**Checked, nothing new found.**
- Frame decode: bit layout vs the datasheet (D31..D18 TC, D17/D3 reserved, D16 fault vs D2..D0, CJ D15..D4), ranges,
  and that the 0x0 / 0xFFFFFFFF words are rejected.
- Bit-bang: mode 0, sampling while SCK is high, CS-to-SCK and SCK phases of at least 1 us, 32 clocks, CS raised at the
  end.
- Cadence: `millis()-lastReadMs >= 120` only from updateEgt; setupDelay also goes through updateEgt.
- Pins: egtPinsInit sets lastReadMs, so the first read comes one full period later; DO has INPUT_PULLUP.
- Snapshot freshness: every consumer of egt.* (purge, refusals, OTA confirm, telemetry, SD row) runs after egtRefresh()
  in loop context.
- Trip wiring: A12 (tripFuelOn for E03, fuelOn for E02), D6 (E02 detail from the trip sample), the E03 latch, and fuel
  refusals (pump up, valve1/valve2 on).
- Telemetry when invalid: `EGT=ERR(..)`, `PEGT=-`, dEGT 0.0 (accepted by A13c), empty SD columns.
- Replay: the F2 "max 4 bad reads" margin claim holds only for windows that contain a good read. ECU003@339491 has
  10/24, but that is a valve test with no thermocouple, the fuel was on for under 1 s, and the new firmware refuses it
  (EGT_INVALID). Not a false-trip risk.
- Note for fw-proto (lead question a), not a finding here: a loop stall of more than about 480-600 ms forces an EGT
  restart, and every stall costs at least one confirmed sample (about 360 ms of E02 delay). Stalls above 800 ms with
  fuel on are cut by the supervisor.
