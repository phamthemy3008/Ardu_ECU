# Review round 2 - dimension mod-egt (EgtGuard.h module + tests/host/egt + P2 integration recipe)

Reviewer work dir: SCR/fix/review2/work/mod-egt/
Module under review: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h (sha256 c06c5c65...7184, copied to work/EgtGuard.orig.h)
Tests: tests/host/egt/** (copied to work/tests/egt). Notes: SCR/fix/notes/P2.md.

## 0. Check plan (written before running)
1. Baseline: run tests/host/egt/run.sh; read header line by line against SPEC 2.1/2.3, E02/E03, purge fail-closed, EGT_INVALID.
2. (a) Hidden over-temperature: own frame generator; ramps 50..2000 C/s through the absolute limit (PEGT disabled) and
   through the projection limit, with every k-th frame FAULT / INVALID / plausible-low, glitch exactly at the crossing,
   fuel switched on while already hot, read-period jitter 100..250 ms; measure worst detection delay (ms after the true
   temperature crosses the limit) and overshoot (true temperature at trip minus limit). Steepest real ramp from the logs.
3. (b) False E02/E03 from wrong-but-plausible data: 2-sample glitches, alternating glitches, 1/2-bit shifts both
   directions (whole-frame and mid-frame clock slip), DO stuck high/low, CS glitch (frozen data), read during update,
   slow CJ drift, CJ step after long invalid period / after MAX31855 power loss; CJ-check lock-out / recovery.
4. (c) ok == true with stale or frozen data.
5. (d) Restart-rule dead-locks during fast legitimate transients (light-off, flame-out cooling).
6. (e) Numerics: NaN/inf limits, millis() wrap, irregular spacing in LSQ, very long gaps, duplicate timestamps.
7. (f) Bit-bang read vs MAX31855 datasheet timing (tCSS, tCH/tCL, tDV, tDO, fSCK, edge, MSB first, idle levels);
   blocking time; recipe pin setup.
8. Own replay of every recorded log (own harness, own frame model) vs author claims (0 false E02/E03, 2 E03 in ECU019).
9. Mutation check of the unit tests (>= 8 mutations: decoder, glitch gate, restart rule, validity time-out, gradient,
   E02 evaluator, E03 timer, CJ check).
10. Integration recipe (P2.md steps 1-9) followed literally: cadence, boot, e03 per loop, purge decision/telemetry
    while invalid, order of egt.* update vs tripEngine(), pin setup.
11. Every DEVIATION / OPEN item in P2.md checked for hazards.

## 1. Results log (filled in as checks run)
All commands run from W=SCR/fix/review2/work/mod-egt. Experiments include the header
under test through `-DEGT_HDR='"../EgtGuard.<variant>.h"'` (orig = byte copy of the repo file, sha256
c06c5c6507efd8d07e3a4afab6e0bed30722e2da0524b2e0d485ce9758247184, re-checked unchanged at the end).
Build pattern: `cd $W/exp && g++ -std=gnu++17 -O2 -DEGT_HDR='"../EgtGuard.orig.h"' -o X X.cpp && ./X > X.out`.
Loop model (exp/sim.h): the recipe's step-5 updateEgt() literally - 5 ms loop, read when >= period (120 ms or jitter
100..250 ms), update() with fuelOn, then e03() every pass; "true" EGT is a function of time, frames are built bit-exact
(TC 0.25 C, CJ 0.0625 C, fault bits, D16), Gaussian read noise 0.09 C (calibrated from the logs).
Variants used to test the suggested fixes (not proposed as patches to the repo, only evidence):
- EgtGuard.2of3.h: E02 also trips when 2 of the last 3 accepted samples are hot (uint8_t history bits).
- EgtGuard.leaky.h: E03 as a leaky integrator (invalid time adds, valid time drains at half rate, dt capped at 200 ms,
  trips at 1000 ms, cleared with fuel off).
- EgtGuard.gradok.h: E03 counts while (!ok || gradient unknown), i.e. "a usable gradient" is part of validity.

### 1.1 Baseline
- `bash tests/host/egt/run.sh` -> 22 tests, 0 failed. egtReadRaw() is never called by any test.
- Header read line by line against SPEC 2.1/2.3, E02/E03, purge fail-closed, EGT_INVALID refusal: decoder order, gate,
  restart, ok window, gradient, PEGT, E02 run counter, E03 timer all match the P2 description; DEVIATIONS 1-8 match code.

### 1.2 Own replay of every log (exp/replay.cpp, independent of tests/host/egt/test_replay.cpp)
`./replay /home/user/Ardu_ECU` -> 109 runs with DATA rows, 52,608 rows, ~185,000 frames per model/seed.
HOLD and INTERP frame models x 3 seeds, read period jitter, e03 polled at loop rate:
  E02 0 | E03 false 0, legitimate 2 (ECU019, thermocouple unplugged) | max PEGT with fuel on 645.3 C (ECU261@62462,
  EGT 486, grad 53.1) -> ~95 C margin to 740. Matches the author's claims.
Same replay with the variants: 2of3 -> E02 0, E03 false 0; leaky -> E03 false 0 legit 2; gradok -> E02 0, E03 false 0,
legit 2 (exp/replay_2of3.out, replay_leaky.out, replay_gradok.out).
Steepest real ramp in the logs: 63 C/s (ECU250 near 200 C, fuel on; 58 C/s over 1 s). The 263 C/s in ECU222 is the
177.0 C glitch (pump off), not a ramp.
Log fault structure (python over LogFileFromSD/*.CSV, column egtC): 53,129 rows, 954 invalid, exactly 1 valid window of
<= 2 rows sandwiched between invalid rows (ECU048 row 210) - the burst pattern of mod-egt-1 is NOT seen in the logs.

### 1.3 (a) Hidden over-temperature (exp_ramp2.cpp, exp_ramp_fixed.cpp, exp_hide2.cpp, exp_e03flicker*.cpp,
exp_sparse.cpp, exp_randfault*.cpp, exp_fuelon.cpp)
Delay = trip time minus the instant the TRUE EGT crosses the limit (sensor/conversion lag ~<=135 ms not included).
| case (fixed 120 ms unless stated) | worst delay | overshoot |
|---|---|---|
| absolute only (PEGT off), clean, any rate 50..2000 C/s | +358 ms | 50 C/s +18 C, 300 C/s +107 C, 1000 C/s +355 C |
| absolute only, jitter 100..250 ms | ~+700 ms | |
| defaults 800/740, ramps <= 800 C/s | trips before 800 | |
| defaults, 2000 C/s | +25 ms | +50 C |
| every 2nd frame FAULT, absolute only | +640..718 ms | |
| FAULT 3 of 4, absolute only | +1.1..1.4 s | |
| FAULT 4 of 5 | E03 fires (fail-safe) | |
| FAULT or plausible-low glitch exactly at the crossing | +598 ms | |
| fuel switched on while already hot (DEVIATION 3) | E02 <= 232 ms after fuel on | |
| good pair every 0.96..1.56 s, rest FAULT (mod-egt-1) | +720..+2918 ms | up to +500 C (ramp cap) |
| every 2nd read plausible-low (mod-egt-2) | never / +4.7..122 s | true EGT ~985 C at trip |
| 1 good frame in 5 (mod-egt-4) | +880 ms (100 C/s), +1213 ms (300 C/s) | +88 / +364 C |
| random 50 % FAULT, 300 C/s | new +1053 ms vs old +1818 ms (new is better at >= 60 % too) | |

### 1.4 (b) False E02/E03
- Single-read glitch in steady state: no false E02 for any glitch < 100 C at 300..700 C (exp_restart_glitch.out col 1).
- Glitch as the 2nd frame after a 5-frame fault burst (restart path): false E02 at T=650 from +69 C, at T=700 from +31 C
  (mod-egt-3). 2-read glitch, no gap: false E02 from +74/57/49/41/32/24/16/7 C at T=300/400/450/500/550/600/650/700.
- Bit slips (exp_slip.cpp, every TC 20..1300 C in 7.25 C steps x all 32 slip positions, extra and missed SCK edge):
  the CJ check rejects every TC-corrupting slip for CJ >= 6 C (extra edge) / >= 10 C (missed edge); for CJ <= 4 C /
  <= 8 C ALL decodable slipped words pass with TC errors -1020..+672 C / -648..+255 C (mod-egt-6).
- DO stuck high -> ALL_ONES INVALID; DO stuck low -> ALL_ZERO INVALID; CS glitch (frozen word) undetectable (OPEN item).
- CJ drift 0.5 C/s: passes; CJ step after long invalid period: adopted after 3 frames (first ok after the 3rd);
  lock-out only if the reference is stale by > 4 C AND a corrupted frame arrives at least every 3rd good frame
  (permanent INVALID -> E03, fail-safe direction) (exp_cj.out).
- Replay: 0 false E02/E03 (1.2).

### 1.5 (c) ok == true with stale data
- 1 good frame in 5 (600 ms spacing): ok continuously true, the shown median reflects frames up to 1195 ms old,
  gradient always 0 (never 3 samples within 1 s) and dEGT is shown as 0.0 (mod-egt-4). 1 in 4: max age 955 ms, gradient
  correct. Frozen identical word: undetectable (OPEN, accepted).

### 1.6 (d) Restart dead-lock
- Restart needs 2 frames within 100 C: dead-locks only above ~833 C/s (DEVIATION 6) -> E03 1 s later (fail-safe). The
  steepest real ramp is 63 C/s, so no dead-lock in light-off or flame-out cooling. Confirmed by sweep 50..2000 C/s.

### 1.7 (e) Numerics
- NaN/inf egtMax/pegt -> fallback 800/740 (tested). millis() wrap: update/ok/e03/expire use unsigned differences;
  sweep across 0xFFFFFFFF with 120 ms reads and gaps: no behaviour change. Irregular spacing (100..250 ms) and
  duplicate timestamps: LSQ guarded by n >= 3 and span >= 100 ms, no div-by-zero; gaps of hours: restart path, fine.
  Only issue: the restart path's unfiltered sample (mod-egt-3).

### 1.8 (f) egtReadRaw vs MAX31855 datasheet (sketch/RecipeCheck, exp/test_readraw.cpp)
- Sequence: SCK low, CS low, delay, 32 x {SCK high, delay, sample DO, SCK low, delay}, CS high: mode 0, MSB first,
  sample in the high phase (data changes on the falling edge, tDO <= 40 ns), 32 clocks.
- Recipe steps 2/4/5 compiled for ESP32 (core 3.3.11, 275,644 bytes): `delayMicroseconds` matches EgtDelayUsFn.
  Disassembly: digitalWrite = perimanGetPinBus + gpio_set_level (atomic W1TS/W1TC); delayMicroseconds polls
  esp_timer_get_time, minimum ~2 timer reads -> each half period and tCSS >= ~300 ns > 100 ns required; fSCK << 5 MHz;
  frame ~100 us, blocking acceptable. First read after setupDelay(4000) -> MAX31855 power-up (200 ms) satisfied.
- Fake chip (bit-level, ns virtual time, 50 ns per pin call, delayUs 0.05..1 us): `./test_readraw` ->
  "0/20000 words wrong, 0 timing/protocol violations". Mutants: M26 sample after falling edge -> "DO sampled while SCK
  low"; M27 31 clocks -> "not exactly 32 clocks"; M28 CS low before SCK idle -> "CS fell while SCK high"; M29 no CS->SCK
  delay -> "tCSS < 100 ns". All four survive the repo suite (mod-egt-5).

### 1.9 Mutation check (mut/mutate.py -> mut/mutate.out): 31/40 killed
Survivors: M12b LSQ -> 2-point newest-oldest slope; M14b PEGT gate c>100 -> c>300; M16b run reset when fuel off
(near-equivalent, contradicts DEVIATION 3 but untested); M25 (equivalent no-op); M26-M29 egtReadRaw (no test);
M30 E03 fired latch removed (equivalent except after a 49.7-day difference wrap).

### 1.10 Recipe (P2.md steps 1-9) followed literally (fw_WIP_snapshot.ino, RecipeCheck sketch)
- Cadence, boot, pin setup, e03 every loop, purge decision `!egt.ok || egt.c > 80`, EGT_INVALID refusal: correct.
  The purge decision is never wrong because of the step-5 order (an E02 needs the previous sample hot too, so the
  previous pass's egt.c is > 80 or egt.ok is false).
- tripEngine(2) runs before egt.* is refreshed in the same pass -> its EV/WEB_DATA show the previous pass's EGT
  (possibly "ERR") while ERR:E02 carries the hot value (mod-egt-8, cosmetic).
- e03(nowMs, fuelOn()): fuelOn() includes pumpUs > SAFE; escCalBegin() sets pumpUs = ESC_MAX_US -> with no
  thermocouple fitted, ESC calibration is aborted by E03 after 1 s (mod-egt-7).

### 1.11 DEVIATIONS / OPEN
- D1 (CJ check): sound in principle, blind at CJ <= 4..8 C (mod-egt-6). D2: superset, fine. D3: E02 <= 232 ms after
  fuel on while hot; fine. D4, D6, D7: fine. D5 + D8 together: the restart's unfiltered newer frame enters the gradient
  with pre-gap history (mod-egt-3). OPEN 1: "50 % alternating glitches" is listed only as a median limit causing
  nuisance trips; the unsafe direction (E02 disabled) is not analysed (mod-egt-2). Its "+130 C at a cold engine"
  understates the 2-read nuisance threshold (+74 C at 300 C ... +7 C at 700 C). OPEN 2/3/4: accepted, not dangerous.

## 2. Findings

### mod-egt-1 (medium, confidence medium) Fault bursts with short valid windows defeat E03 and blind PEGT (regression)
File: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h:112-122 (E03 continuous timer), 143-153 (restart), 217-223.
Evidence: exp/exp_e03flicker.cpp. After priming, every N reads = 2 good frames + (N-2) SHORT_GND frames, ramp from
300 C, defaults 800/740:
  N=8 (pair every 960 ms): 50/100/300 C/s -> E02 +720/+1320/+1718 ms after the true EGT crosses 800, overshoot
  +36/+132/+500 C; EGT shown valid ~60 %; E03 0 of 192 cases.
  N=10: +1200/+1800/+2198 ms; N=13: +1920/+2520/+2918 ms (overshoot +500 C = ramp cap).
  Old firmware rule, same frames (exp_e03flicker_old.out): -2640..-52 ms (trips before 800).
Mechanism: each pair is a restart that yields ONE sample (DEVIATION 5); the previous sample is >= 960 ms old, so the
gradient never has 3 samples in 1 s -> PEGT == c; E02 needs 2 hot samples ~1 s apart; E03's continuous >= 1000 ms
timer is reset by every pair (each pair makes ok true for 600 ms). Not seen in the recorded logs (1 short window in
53k rows), but intermittent SCG/OC from a grounded junction or a loose cable under vibration is the documented field
fault class (P2 OPEN 4).
Fix (tested): leaky E03 (EgtGuard.leaky.h): E03 fires in 8/9 cases, mostly before 800 (N=10 300 C/s: +408 ms; N=8
300 C/s still E02 +1718); replay 0 false E03; 4 E03 checks in test_trips.cpp encode the continuous semantics and need
updating. gradok (EgtGuard.gradok.h, E03 while !ok || gradient unknown): E03 fires in 9/9 cases before 800
(-9600..-1267 ms), replay 0 E02 / 0 false E03, one test check (test_trips.cpp:239 "EGT recovers before 1000 ms") needs
updating. Untested alternative: put the older agreeing frame of a restart into the gradient history.

### mod-egt-2 (medium, confidence high for the mechanism, low for likelihood) Alternating plausible-low frames disable E02
File: EgtGuard.h:99-109 (`run = hot ? run+1 : 0`, trip at run >= 2) with the median at 157.
Evidence: exp/exp_hide2.cpp (exp_hide2_orig.out), starts after 4 s of clean frames, every 2nd read = true - X:
  PEGT off, true 780 C then +2/5/20 C/s: X=250 -> NOTRIP in 240/240 cases (true EGT reaches 1000 C, ok stays true);
  X=150 -> +75.2/+30.3/+7.7 s; X=60 -> +30.3/+12.3/+3.1 s. Old rule: +0.24..0.36 s.
  Defaults 800/740, true 720 then +2 C/s: X=150..250 -> +72.5..+122.4 s after the true EGT crosses 740 (true EGT
  ~985 C at the trip). Old rule: -10.8 s.
Mechanism: median of [L,H,L] = L and of [H,L,H] = H, so the accepted samples alternate hot/cold and the run counter is
reset every other sample. OPEN 1 lists "50 % alternating glitches" only as a median limit causing nuisance trips; it
misses that the unsafe direction disables over-temperature protection with ok == true. No known physical mechanism
produces strict alternation (hence low likelihood); random 30-50 % low reads also degrade (+1.6..4.0 s vs old
+0.7..1.5 s).
Fix (tested, EgtGuard.2of3.h): trip when 2 of the last 3 accepted samples are hot (keep the 2-consecutive rule as a
subset): all alternating cases -> +600..720 ms (PEGT off), before 740 with defaults; 22/22 repo tests pass (t_2of3.out);
replay 0 E02.

### mod-egt-3 (low, confidence high) Restart path passes one unfiltered frame into c and the gradient
File: EgtGuard.h:143-153 (`out = f.tcC; // newer`), 157-160, 217-230.
Evidence: exp/exp_restart_glitch.out. Steady 600 C, fuel on, 5-frame FAULT burst, then good frames 600, 660, 600...:
grad +65.8 (proj 857 > 740), next +26.3, then -250 C/s (proj -150), -150, -100. Minimum single-read glitch for a
false E02 when it is the 2nd frame after the burst: +69 C at 650 C, +31 C at 700 C (steady state: none < 100 C).
The -250 C/s gradient also hides PEGT for ~3 samples and shows a nonsense dEGT. DEVIATIONS 5 and 8 are accepted
individually; their combination is not analysed.
Fix: after a restart, treat the first sample as provisional (exclude it from the gradient until a 3rd frame confirms
it, or use the median of the 2 agreeing frames plus the newest pre-gap filtered value if < 1 s old); also correct OPEN
1's "+130 C" threshold.

### mod-egt-4 (low, confidence high) Sparse good frames: ok == true with 1.2 s old data, gradient silently 0
File: EgtGuard.h:166 (ok), 223 (`n < 3 -> 0.0f`); recipe step 6 prints dEGT=0.0.
Evidence: exp/exp_sparse.out. 1 good frame in 5 (600 ms apart): ok true all the time, the shown value reflects frames
up to 1195 ms old, gradient 0 always, E02 +880 ms / +88 C (100 C/s), +1213 ms / +364 C (300 C/s), E03 never.
1 in 4: max age 955 ms, gradient correct. Not a regression (old firmware never trips here) and conformant to SPEC's ok
definition. gradok variant: E03 fires in all 1-in-5 cases (exp_sparse_gradok.out), no false E03 in the replay.
Fix: report "gradient unknown" (NaN / flag) instead of 0.0 and count it toward E03 (gradok), or require >= 3 good
frames in the last 1 s for ok while fuel is on.

### mod-egt-5 (low, confidence high) Test gaps: egtReadRaw untested; 9 of 40 mutants survive
File: tests/host/egt/* ; EgtGuard.h:80-96, 99-109, 217-230.
Evidence: mut/mutate.out 31/40 killed. Survivors: M26-M29 (egtReadRaw: sampling after the falling edge, 31 clocks,
CS low before SCK idle, no tCSS delay), M12b (LSQ -> 2-point slope), M14b (PEGT gate c>100 -> c>300), M16b (run reset
when fuel off, contradicts DEVIATION 3), M30 (fired latch), M25 (equivalent). exp/test_readraw.cpp (fake MAX31855 with
datasheet timing checks) kills M26-M29.
Fix: add a bit-level egtReadRaw test (exp/test_readraw.cpp can be adapted), a noisy-ramp LSQ vs 2-point test, a PEGT
test at c = 150..300 C, and a "fuel off -> on while hot" E02 test (DEVIATION 3).

### mod-egt-6 (low, confidence high) The CJ continuity check is blind at cold ambient (CJ <= 4..8 C)
File: EgtGuard.h:20-21 (claim "A frame whose cold junction jumps > 4 C ... is rejected (bit-shifted frame)"), 196-208.
Evidence: exp/exp_slip.out. A 1-bit slip changes CJ by CJ (extra edge, x2) or CJ/2 (missed edge, /2) -> within the
4 C tolerance when CJ <= 4 C / <= 8 C. Then every decodable slipped word passes as GOOD: TC errors -1020..+672 C
(extra edge) and -648..+255 C (missed edge). At CJ >= 10 C, 0 TC-corrupting slips pass. Winter flying (board at
0..8 C) is realistic. A single slip is still removed by the median; two consecutive slips (the case DEVIATION 1 was
added for) are not. Lock-out: reference stale by > 4 C AND a corrupted frame at least every 3rd good frame ->
permanent INVALID (fail-safe via E03).
Fix: make the tolerance relative/absolute (e.g. reject if |cj - ref| > min(4, 0.25*|ref|+0.5)), or additionally check
that TC changes by less than a physical rate bound when CJ jumps; correct the comment.

### mod-egt-7 (low, confidence medium) Recipe: E03 aborts ESC calibration when no thermocouple is fitted
File: P2.md recipe step 5 (`egtGuard.e03(nowMs, fuelOn())`); WIP firmware fuelOn() / escCalBegin().
Evidence: fw_WIP_snapshot.ino: fuelOn() = pumpUs > SAFE || pumpTargetUs > SAFE || valve1Cmd || valve2Cmd;
escCalBegin() sets pumpUs = ESC_MAX_US. With the TC unplugged (ok false) E03 fires 1 s into the calibration ->
tripEngine(3) -> emergencyStop, latched trip, calibration aborted. Whether this is desired depends on whether the pump
can move fuel during calibration (if the ESC is powered it runs at full throttle, and E03 is then correct).
Fix: decide explicitly; if calibration is a bench procedure with valves closed, gate E03 on the valves or on a
"fuel can flow" predicate, and document it.

### mod-egt-8 (low, confidence high) Recipe: tripEngine(2) runs before egt.* is refreshed
File: P2.md recipe step 5 (tripEngine(2) inside the read block, egt.ok/egt.c assigned afterwards).
Evidence: tripEngine() (WIP line ~1679) calls emergencyStop() and sendWebStatus(), which read egt.*: the EV/WEB_DATA
lines show the previous pass's EGT (e.g. "ERR" right after a restart) while ERR:E02 shows the hot value. The purge
decision stays correct (1.10). Cosmetic, but confusing in post-trip logs.
Fix: assign egt.* before evaluating the E02 event (move the 4 egt.* lines into the read block before the trip, and
keep the per-loop refresh).

### mod-egt-9 (low, confidence low) Unused IRAM_ATTR fallback
File: EgtGuard.h:31-33. EgtGuard.h defines an empty IRAM_ATTR if none exists and never uses it. If the header is ever
included before Arduino.h/esp_attr.h in a .cpp, RpmV2.h's ISR (onEdge, IRAM_ATTR) would silently lose IRAM
placement. Not reachable from the .ino (Arduino.h first). Fix: delete the fallback.

## 3. Coverage / limits
Not done: real hardware timing (oscilloscope) and real MAX31855 behaviour under slips; datasheet numbers from
knowledge (not fetched); ECU_ManualV1.ino integration out of scope (recipe checked against a private snapshot).
