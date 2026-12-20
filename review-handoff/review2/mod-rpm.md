# Review round 2 - dimension mod-rpm (RpmV2.h module + tests/host/rpm + P1 integration recipe)

Reviewed tree state: RpmV2.h sha256 86351d56217dad851009b560110cf3edf436856a626e59fe93f12e1474199d0b (untracked file).
Work dir: SCR/fix/review2/work/mod-rpm/ (private copies; repo untouched).

## Plan (checks to run)
- P0 baseline: author's tests/host/rpm/run.sh on the tree as is.
- P1 own harness (sim2.h): 1 us pin-level simulation with arbitrary pin(t) lambdas (exact edge patterns or an analog
  model + comparator), ESP32 CHANGE-ISR model (latency/service/coalescing), loop every 1 ms (stalls optional).
- E1 duty cycle 5..95 % (rising/falling), steady 42k/150k and ramp through the limit: VALID fraction, wrong values,
  E06 delay, E07.
- E2 steady tone at rest 2.5..3.3 kHz, ppr 1/2, limit 152k/160k, fuel off/on: state, value, E06, qualification, W07,
  A5 "rotation" (VALID && rpm > 1000).
- E3 tone + real start (crank, light-off, spool): wrong VALID, false E06/E07, W07 suppression.
- E4 tone + real over-speed: is E06 delayed/missed.
- E5 starter-field lock + fuel: phantom qualification -> E07 when the starter is cut.
- E6 accelerations 10k..100k RPM/s through limits 30k..200k, ppr 1/2, filter 20/250 (clamp), jitter, dropouts just
  before the crossing; trip delay / RPM overshoot at trip.
- E7 over-speed present at re-acquisition (after dropout, reset(), resetStats()).
- E8 shaft-synchronous bursts N = 2..7 per rev, M of them crossing; double edges (chatter) at one/both crossings.
- E9 every N-th pulse missing (from VALID and from acquisition), 2x/0.5x locks.
- E10 false E06/E07/W07: noise at rest with fuel on, merged edges after a stall, deceleration after fuel cut, fuel
  closed briefly and re-opened.
- E11 wraps: micros (71.6 min) and millis (49.7 d) wrap with the clocks started just before the wrap, combined with
  dropouts, reset(), resetStats(), W07 rate limit, qualification.
- E12 numeric extremes of configure()/update() inputs (ppr, filter, limit NaN/inf/neg/denormal, dt 0).
- E13 concurrency: snapshot under the critical section, empty hooks, ISR duration bound (target ELF), update() bound.
- E14 mutation check of the unit tests (>= 8 mutations).
- E15 every DEVIATION / OPEN issue in P1.md and the integration recipe (step by step) for hazards.

## Results
(filled in below as the checks run)

### P0 baseline
`bash tests/host/rpm/run.sh` -> "RESULT: 45 PASS, 0 FAIL, 3 INFO / ALL RPM HOST TESTS PASSED" (14.4 s). Private copies of the
header and tests in work/mod-rpm/ (sha256 identical); tests_rpm/ = author's tests with the include made configurable
(`#include RPMV2_HEADER`) for the mutation runs. Own harness: work/mod-rpm/sim2.h (pin(t) lambdas, 1 us, CHANGE-ISR model
latency 2 us / service 3 us / coalescing, loop 1 ms) and edges.h (explicit edge lists: jitter, dropouts, missing pulses).
Build line for every experiment: `g++ -std=gnu++17 -O2 -DRPMV2_HEADER='"RpmV2.h"' [-I.] -o X X.cpp && ./X` in work/mod-rpm.

### E9 / mod-rpm-1  0.5x VALID lock (ppr 2, unequal pulse widths) - over-speed hidden, SIG=OK
work/mod-rpm/e9d.cpp: ppr 2 configured, true signal 2 pulses/rev exactly 180 deg apart, pulse A 50 % of the half period,
pulse B wB of the half period, filter 20 us, limit 152k, fuel on, 60k for 2 s then ramp 30k RPM/s to 200k:
```
wB 0.25: VALID 599/599 of which 0.5x 0   | E06 5.09 true 152700           (correct)
wB 0.21: VALID 599/599 of which 0.5x 0   | E06 5.09 true 152700           (correct)
wB 0.19 (B = 95 us at 60k): VALID 599/599 of which 0.5x 599 | E06 NONE (true peak 200000) | qual Y E07 - W07 0
 t=0.2 VALID 60000 fl=100 | t=0.3 VALID 30000 fl=200 | t=0.4 VALID 30000 fl=200 | ...
wB 0.15 / 0.10: identical (VALID at exactly half speed for the whole run, E06 NONE)
```
Mechanism (RpmV2.h:221-225 floorFor(), :355 floorUs_ = floorFor(), :239 isrFloorUs_ = floorUs_): acquisition with the
configured floor (20 us) is correct (60000); the floor then becomes period_/5 = (T/2)/5 = 100 us > pulse B (95 us) -> the ISR
drops every B pulse -> intervals become T -> the next tracking evaluation (:328-331) takes median m = T, explains every
interval as k = 1 and reports 60e6/(T*2) = 30000, VALID, quality 100; period_ = T -> floor 200 us, pulse A (250 us) still
passes -> self-sustaining. The ramp to 200k reads 100k: E06 window path never sees rpm_ > 152k, fast path is never armed
(rpm_ < 0.85*limit). Analog variant e9_harm.cpp (v = sin 2th + a1 sin th + offset, comparator, ppr 2): 0.5x on 599/599 rows
for (a1,off) = (0.6,0.6), (0.9,0.3), (0.9,0.6), (1.2,0), (1.2,0.3), (1.2,0.6) - E06 NONE in all of them.
Same root cause, further symptom (e8t.cpp, ppr 1, 6000 RPM, one synchronous extra pulse per rev at 0.525 T):
VALID 12000 (2x) -> floor 1049 us -> next eval mixed window, quality 72 -> LOST -> floor 40 -> VALID 12000 again ...:
every VALID reading for 2 s is the wrong 2x value (alternating with LOST every 100 ms).

### E1 / mod-rpm-2  duty cycle outside ~20..80 % - E06 window path and E07 disabled, over-speed missed
work/mod-rpm/e1_duty.cpp (exact square wave, 1 us, CHANGE-ISR model):
```
42k / 150k, duty 5..18 % or 82..95 % (both edge settings): VALID 100/200 rows, STALE 100/200 (alternating every 100 ms),
   never qualified (E07 disarmed); 150k at 5 %/95 %: LOST 200/200.  20..80 %: VALID 200/200.
ramp 100k->200k at 25k RPM/s, limit 152k, filter 40, fuel on:
   duty 10 %: E06 NONE, E07 -, qual N      duty 90 %: E06 NONE, E07 -, qual N
   duty 15-20 % / 80-85 %: E06 50-150 ms after the crossing (fast path only)
requested filter 250 (clamped to 97 us, limit 160k), ramp 100k->200k:
   duty 22 %: E06 NONE, E07 4.40 s (crossing 3.40 s)   duty 25 %: E06 NONE, E07 5.20 s   duty >= 27 %: E06 +40 ms
```
Mechanism: while VALID the ISR floor is period_/5 (RpmV2.h:223) -> an active OR inactive run shorter than 20 % of the
period is "short" (:100-107), so with duty < 20 % (or > 80 %) no pulse qualifies after the first VALID evaluation ->
STALE (prev VALID, :344-350) -> floor back to minUs_ -> re-acquisition (:332-337) -> VALID ... . The window path needs two
consecutive VALID evaluations (:358) and qualification needs 2 s continuous VALID (:362-365), so both are structurally
disabled; only the fast path (armed for 30 ms after each VALID evaluation) remains, and it disappears completely once the
narrow run is also below the absolute floor (10 % duty: 0.1*395 us < 40 us at 152k). P1 OPEN 4 states only "duty >= ~25 %"
(one-sided) - E1c shows 25 % is not enough with the clamped filter, because the clamp rule assumes a 30 % run at 1.15 x limit.
Note: both mechanisms are inherited from the reference design (SCR/work/fw-rpm/rpmv2.h:16 relMinWidth 0.20 "high AND low
time >= 20 % of the predicted period"), so they are in the new tree but not new versus the reference; the 12/12 regression
scenarios never use a signal with unequal pulse widths or duty < 20 %.

### E2-E4 / mod-rpm-3  steady tone: what the module reports, which trips follow, A5 rotation
work/mod-rpm/e2_tone.cpp (rotor at rest, tone = 50 % square at f with 0.2 % jitter, fuel off / on from 1 s, 8 s):
```
ppr 1, limit 160k (firmware default): 2500 Hz -> VALID 150,0xx, 2580 Hz -> 154,8xx, 2650 Hz -> 159,0xx:
     fuel off: SIG OK, quality 100 (RNOISE CLEAN), A5 rotation (VALID && rpm>1000) true 55/55 samples
     fuel ON : NO E06, E07 qualification at 3.00 s (2 s after fuel on), W07 0 (suppressed: state VALID)
ppr 1, limit 160k: 2700/2980/3300 Hz -> 162k/179k/198k: fuel ON -> E06 at 1.02 s (20 ms after fuel on)
ppr 1, limit 152k: every tone >= 2.53 kHz -> E06 at 1.02 s with fuel on (pump prime) -> start impossible
ppr 2 (both limits): every tone 2.5-3.3 kHz -> VALID 75-99k, rotation true 55/55, qualified, W07 0, never E06
```
=> P1 OPEN 1 "ppr 1 -> VALID 150-198k (E06 trip with fuel = fail-safe)" is wrong for the lower tone cluster at the default
limit: the field sessions ECU252 (154.8-157.8k) and ECU257 (159.0-160.9k) sit below 160k -> phantom VALID, no E06, A5
interlock satisfied with a stationary rotor, W07 ("RPM unverified") never shown, E07 armed on a phantom.
e3_tone_run.cpp (author's analog model, tone added to a real shaft sine of amplitude 1, sigma 0.02):
```
E3 start (crank 5k, fuel at 3 s, 10k RPM/s to idle 45k): tone amp 0.10-0.30: LOST during crank, VALID correct at idle;
   amp >= 0.5: LOST all the way (never qualified, W07 every 5 s) - no wrong VALID value.
E4 over-speed ramp 100k->200k, limit 160k, tone 2500 Hz: amp 0.3 trip at true 163.0k; 0.5 -> 164.8k; 0.8 -> 167.5k;
   1.0 -> 171.8k (68 VALID rows at the tone value); amp 1.5 -> E06 NONE up to 200k, 109 VALID rows at ~150k.
```
So a tone that dominates the comparator input is reported as a VALID shaft speed and can hide a real over-speed;
a weaker tone delays E06 by up to ~0.5 s.
Proposed handling of the tone (neither hides a real over-speed nor makes the engine unstartable):
1. E06 keeps counting EVERY VALID value while fuel is on (unchanged; fail-safe). A tone above the limit with fuel on then
   trips at once - correct, because with such a tone no RPM protection is possible; but the operator must learn it BEFORE
   opening fuel (item 3), not from a trip during the prime.
2. New "trusted" attribute of a VALID episode in the module: trusted if it was acquired below a trust ceiling (e.g.
   60,000 RPM at the configured ppr: every observed tone is >= 75k at ppr 2 and >= 150k at ppr 1, a real spool-up always
   passes through idle 42k) or re-acquired within ~3 s after a trusted episode at a value reachable with the turbine's
   maximum dRPM/dt (e.g. <= 60k RPM/s x gap). An untrusted VALID: does NOT satisfy the A5 "rotation" test, does NOT count
   for E07 qualification, does NOT suppress W07, is shown as SIG=OK only with RNOISE=TONE (or a new SIG value), never CLEAN.
   A5 rotation becomes `startUs > ESC_SAFE_US || (VALID && trusted && rpm > 1000)`; the owner's sequence (starter first)
   is unaffected; a coast-down re-light keeps working because that episode is trusted.
3. Tone-at-rest warning: fuel off, starter off and an untrusted VALID > trust ceiling for >= 1 s -> `EV:W08|RPM_TONE|RPM=<n>`
   (rate limited) so the owner fixes M0-M3 before a run; with the tone above the limit the dashboard should say that a
   fuel-on will trip E06.
4. A tone that dominates a real signal while running (E4, amplitude >= shaft) cannot be detected by timing; it needs the
   hardware fix. The module could at least flag a VALID value that stays constant within +-1 % for > 5 s while the pump
   command changes by > 10 % (shaft must follow the throttle) - optional, not a substitute for M0-M3.

### E7  over-speed present at re-acquisition (e7_reacq.cpp; ramp 100k->200k, limit 152k, fuel on)
ppr 1 clean signal, dropout 0.3/1/3 s ending 0.1/0.3/1.0 s after the crossing: E06 50 ms after the signal returns (OK).
ppr 2 with unequal pulse widths (B = 15 % of the half period, filter 20): E06 NONE in all 9 cases (true up to 200k) - the
single correct VALID evaluation after re-acquisition (osWin_ = 1, fast path armed) is followed at the next 10 ms tick by
the raised floor; the fast path's newest 8 intervals are then full-rev intervals (0.5x) and osFast_ resets. => mod-rpm-1.

### E6  accelerations through the limit (e6_accel.cpp): limits 30k/60k/100k/152k/200k x ppr 1/2 x filter 20/250 (clamped)
x 10k/40k/100k RPM/s x jitter 0/3 % x dropout 0/0.2/0.5 s ending at the crossing (360 runs): E06 tripped in every run;
worst 130 ms after the crossing / +30 % RPM at the trip (limit 30k, 100k RPM/s) - within the spec rule (2 evaluations).
No finding.

### E5  starter-field lock with fuel (e5_starter.cpp, author's analog model): only the aS = 1.5 worst case locks
(N=7: VALID 7x, qualified at true 21k, false E06 at true ~23k = start impossible, fail-safe); aS 0.3-1.0 -> correct or
LOST (W07). Matches OPEN 2; the recipe contains nothing for it (accepted open issue, no new hazard found).

### E8  chatter / synchronous bursts (e8_burst.cpp): chatter (2..120 us segments, x2/x4) at rise/fall/both, 5k/42k/150k,
filter 40/97: only "chatter at the falling crossing >= floor at 5k" gives 9 rows (90 ms) of 2x after acquisition (OPEN 6).
Synchronous extra pulses (N 2..7, M 1..N, widths 20..600 us): only the N=4 M=3 / N=6 M=4 pattern with an extra pulse at
0.525 T -> VALID-2x / LOST alternation (evidence for mod-rpm-1). No over-speed relevance (starter off at speed).

### E9c / E13  missing pulses
Every N-th pulse missing (60k): N=2 -> VALID 30000 (inherent); N=3..9 from the start -> never VALID (strict acquisition);
N=3 after lock -> LOST (upper median b[n/2] = 2T, T intervals unexplained). Random loss p from t=4 s while qualified
(e13_loss.cpp): p <= 0.30 VALID, no E07; p = 0.35 -> E07 at 8.5 s (60k) / 9.6 s (100k); p >= 0.40 -> E07 6.4-7.2 s.
See mod-rpm-5. Amplitude fade with threshold offset 0/0.05/0.2: no wrong VALID, ends in STALE->NONE (E07 if qualified).

### E10  broadband rest noise with fuel on (e10_noise.cpp): sigma 0.05, fc 300..20000 Hz, hyst 0.01/0.002, ppr 1/2,
2 seeds x 20 s each (640 s): 0 VALID rows, 0 E06, 0 E07. No finding.

### E11  wraps (e11_wrap.cpp, clocks started just before the wrap): acquisition across the micros wrap, 2.5 s dropout
across the micros wrap / the millis wrap (E07 at 6.00 s, as without wrap), 1 s dropout across both, W07 rate limit across
the millis and micros wrap (3.1/8.1/13.1 s), STALE hold across the millis wrap, reset() and resetStats() at the wrap, over-
speed ramp with the micros wrap 0.32 s after the crossing: all correct. No finding (the "wrong" rows in case j are the
normal 100 ms hold of the evaluation value during the ramp).

### E12  numeric fuzz (e12_fuzz.cpp, -fsanitize=address,undefined): 1.2 M random API operations incl. configure(ppr 0..3,
minPulse 0..UINT32_MAX, maxRpm NaN/+-inf/0/denormal/FLT_MAX), arbitrary/backwards clocks, random edges: 0 sanitizer
reports, 0 non-finite or negative outputs, config always sanitised (20..250 us, ppr 1|2, 5k..250k). No finding.

### E13b  concurrency / target
- Target compile of a private copy of the author's check sketch (compile_fw.sh, core 3.3.11): OK, 278,812 bytes.
  objdump of rpmIsr() @0x40081174 (.iram0.text): 70 instructions, no loop, onEdge inlined, callees only
  esp_timer_get_time @0x40083378, xPortEnterCriticalTimeout @0x40088490, vPortExitCritical @0x4008859c (IRAM); object
  rpmV2 @0x3ffc1d4c (DRAM .bss). update()/evaluate()/median()/explain() are in flash (0x400d..../0x400f....), which is
  fine (loop context). Bound: ISR body ~70 instr + esp_timer_get_time + 2 portMUX calls ~ 1-2 us at 240 MHz; the
  Arduino dispatcher __onPinInterrupt is flash-resident (OPEN 3) and adds cache-miss risk. Critical section in
  takeSnapshot(): <= 49 word copies (~2 us). update(): <= 2 insertion sorts of 48 + 2 x 48 uint64 divisions + a few
  soft-double divisions -> well under 0.2 ms; no loop depends on the edge rate.
- Empty hooks: on this target the ISR and update() run on the same core (attachInterrupt from setup() on core 1), so the
  only effect is that the ISR can pre-empt the snapshot; the ISR writes slot h then increments head, the snapshot reads
  head then slots < head, so the copy stays consistent; reset() could mix one edge with the old polarity. Benign; the
  TSan negative control of the author detects it formally. No finding.

### E14  mutation check (work/mod-rpm/mut/: make_mutants.py, run_mutants.sh, results.txt; author's rpm_tests.cpp +
concurrency_test.cpp compiled against each mutant; 33 mutants, 7.5 min)
Caught: D1 stamp at run end (R09 only), D2 no inactive-run requirement (R09 only), D3 coalescing resets debouncer (R09
only), D4 floor period/2, F1 fast path 6 checks (A01b only), F2 fast path armed in any state, G2 tolerance 25 % (A01a only),
G5 no plausibility cap (A02 only), Q1 qualification kept after fuel off, Q3 STALE counted as lost, Q4 QUAL_MS 1000, Q5
LOSS_MS 1000, Q6 W07 while qualified (A06a only), S1 STALE hold 3 s, S3 LOST keeps rpm, T1 ageUs without clamp (C01 only),
T2 no 2 s ring expiry (A04c only), W1 window path needs 3 evaluations (A03 only), X1 no first-update re-baseline (A11b),
X2 clamp formula without ppr (A08a).
SURVIVED (no test fails):
- F3 fast path without the fuelOn condition                (spec: E06 only with fuelOn)
- W2 window path without the fuelOn condition              (spec: E06 only with fuelOn)
- F4 fast-path arming at 97 % instead of 85 % of the limit (spec 2.4(a) rule)
- G1 acquisition accepts 7 of 8 singles                    (DEVIATION 1 - the stated reason for it is not pinned)
- G3 tracking accepts 60 % explained instead of 80 %
- G4 tracking without the freshness check sinceLast <= 3 m (STALE entry)
- Q2 qualification start never reset (VALID >= 30k need not be continuous for 2 s; spec "for >= 2 s")
- S2 STALE value not capped by 60e6/(age*ppr)              (DEVIATION 5)
- T3 W07 rate-limit timer, T4 E07 loss timer, T5 qualification timer written non-wrap-safe (`now >= since + X`)
- T6 ISR run-length comparison written non-wrap-safe
- X3 reset() keeps trip latches (benign: safer than the original)
Impact check: my e11_wrap.cpp scenarios catch T3 (W07 at 3.1,3.2,...,3.9 s: one warning per evaluation across the millis
wrap) and T4 (E07 at 4.50 s instead of 6.00 s); the author's A04a has both wraps but no ms timer straddles them.
In addition no PASS/FAIL test exercises unequal pulse widths, duty < 20 % / > 80 %, or a tone below the limit (K02 is INFO
and uses 2.7 kHz > limit), which is why mod-rpm-1/-2/-3 pass the suite.

### E13 / mod-rpm-5  random pulse loss while qualified -> E07 on a running engine
e13_loss.cpp (fuel on, qualified at 2.1 s, random loss probability p from 4 s):
```
rpm 60000  p 0.30: VALID 399/549, E07 -      p 0.35: VALID 209/549, E07 8.50 s   p 0.40: E07 7.20 s   p 0.50: E07 5.70 s
rpm 100000 p 0.30: VALID 520/549, E07 -      p 0.35: VALID 330/549, E07 9.60 s   p 0.40: E07 6.40 s
```
wrong VALID values: 0. Every remaining interval is a 1..4 multiple of the true period (tracking tolerance), but one
evaluation that sees 3 consecutive missing pulses at its instant (sinceLast > 3*period, RpmV2.h:329/344) moves the state
to STALE, and from STALE the module requires the strict acquisition (8 newest intervals all singles, :332-337), whose
probability per evaluation is (1-p)^8 = 3 % at p = 0.35 -> LOST > 1.5 s -> E07 (:366-369). Deterministic 1-in-3 loss is
LOST even from tracking because median() returns the upper median b[n/2] (= 2T when half the intervals are 2T).

### E15  integration recipe (P1.md lines 188-262), step by step
- Step 1 (includes, portMUX macros before the include, IRAM wrapper, REG_READ(GPIO_IN1_REG) bit 1, esp_timer_get_time,
  portENTER/EXIT_CRITICAL_ISR on the same mux, static_assert): correct; confirmed in the ELF of a private compile.
- Step 2 (configure after config load, attachInterrupt CHANGE): correct.
- Step 3 (update every pass, latch after update, clearTrips on ack): correct for safety; the `&& !tripCode` gate means
  an E06/E07 that coincides with an already latched trip is never printed/logged (SPEC 1.3 "each ... is logged") -> mod-rpm-6.
- Step 4: A5 "rotation" = `state()==VALID && rpm()>1000` is satisfied by the tone with the rotor at rest -> mod-rpm-3.
  "SD CSV columns rpm,fRpm,rRpm = the same three values" contradicts SPEC 1.4 ("rpm/fRpm empty when not VALID/STALE") -> mod-rpm-6.
- Step 5: CONFIG_DATA RPM_FILTER left open ("requestedMinPulseUs() (or minPulseUs() ...) - document which"): the contract
  (SPEC 1.3) gets two possible meanings; the dashboard cannot know which -> mod-rpm-6. Rest of step 5/6 and the
  CONSTRAINTS list: correct (ppr/edge configure resets and clears latches - refused while live per SPEC 1.2).

## FINDINGS (summary)
| id | sev | conf | title |
|----|-----|------|-------|
| mod-rpm-1 | high | high (mechanism) / medium (field) | ppr 2 + unequal pulse widths -> self-made 0.5x VALID lock, E06 never trips (also when the over-speed is present at re-acquisition) |
| mod-rpm-2 | high | high / medium | duty outside 20..80 % (or narrow run < floor near the limit) -> VALID/STALE oscillation, E06 window path + E07 disabled, over-speed missed at 10 %/90 % and at 22-25 % with the clamped filter |
| mod-rpm-3 | high | high | steady tone: phantom VALID below the limit at ppr 1 (default 160k) and at ppr 2 -> A5 rotation satisfied at rest, W07 suppressed, E07 armed; tone > limit -> E06 at every fuel-on; dominant tone hides a real over-speed. P1 OPEN 1 "ppr 1 fail-safe" is wrong; recipe A5 rule unsafe |
| mod-rpm-4 | medium | high | unit tests: 12 harmful mutants survive (fuelOn gating of both E06 paths, 85 % arming, 80 % tracking, freshness/STALE entry, qualification continuity, STALE cap, millis-wrap timers, ISR wrap compare); no FAIL-able scenario for unequal widths, duty extremes or a tone below the limit |
| mod-rpm-5 | medium | high | random pulse loss >= 35 % on a qualified engine -> E07 fuel cut although every interval is explainable (STALE forces strict re-acquisition; upper median) |
| mod-rpm-6 | low | high | recipe vs contract: CSV rpm/fRpm not empty when not VALID/STALE; CONFIG_DATA RPM_FILTER meaning undecided; `!tripCode` gate drops logging of a concurrent E06/E07 |

Fix direction for 1/2 (common root cause = relative ISR floor period_/5 judged against the median of the window):
bound the relative floor by the shortest active AND inactive runs that formed the acquired train (ISR keeps per-window
minima), or drop it and rely on the clamped configured floor; reject a VALID value that jumps by ~2x/0.5x (or faster than
the turbine's max dRPM/dt) between evaluations; with fuel on and the last VALID >= 0.85 x limit, "pulses vanish while
edges continue" (short runs ~ edges) must trip (E06 or immediate E07), not wait for qualification; count VALID/STALE
alternation as loss for E07 and keep qualification robust to it; add e9d/e1 scenarios as FAIL-able tests.

### Addendum to mod-rpm-2 (e1w.cpp, honest mitigation check)
Ramp 100k->200k with duty 10 % / 90 %, limit 152k, fuel on for 8 s: E06 NONE, E07 -, qual N, W07 once at 3.10 s (i.e. every
5 s once fuel has been on 3 s, because half of the evaluations are STALE). So the operator does get "EV:W07|RPM_UNVERIFIED"
and SIG alternates OK/STALE; the over-speed itself is still never tripped. In mod-rpm-1 there is not even W07 (VALID 100 %,
quality 100, qualified). With the clamped 97 us filter (E1c, 22-25 % duty) the fuel IS cut, but by E07 1.0-1.8 s after the
crossing (+25..45k RPM at 25k RPM/s) instead of E06 within 2 evaluations.

### mod-rpm-4 (test gaps) - details
See E14. Harmful survivors: F3, W2 (E06 not gated by fuelOn on either path - a test with an over-speed signal and fuel OFF
must assert no trip, and the converse), F4 (no test pins the 85 % arming threshold of the fast path - a 0.86..0.97 x limit
step test), G1 (7-of-8 acquisition passes - DEVIATION 1's own rationale is untested), G3 (60 % tracking passes), G4 (removing
the freshness check sinceLast <= 3m passes - the VALID->STALE entry on a sudden stop is not pinned while tracking), Q2
(qualification need not be continuous), S2 (STALE cap), T3/T4/T5 (ms timers written `now >= since + X` pass although they
fail across the millis wrap - my e11_wrap.cpp catches T3 and T4), T6 (ISR run-length compare not wrap-safe passes). D1-D3
are caught only by R09 (one scenario). No PASS/FAIL test uses unequal pulse widths at ppr 2, duty < 20 %/> 80 %, or a tone
below the limit (K01/K02 are INFO only), which is why mod-rpm-1/-2/-3 are invisible to the suite.

### mod-rpm-6 (recipe vs contract) - details
1. P1.md:224 "SD CSV columns rpm,fRpm,rRpm = the same three values" -> rpm()=0 / rpmSmoothed()=0 in LOST/NONE are written as
   0, but SPEC 1.4 requires rpm/fRpm EMPTY when not VALID/STALE; a post-run analysis of a trip log cannot tell "0 RPM" from
   "no measurement" (the exact distinction the E07 investigation needs). Fix: write empty fields unless state is VALID/STALE.
2. P1.md:237-238 CONFIG_DATA RPM_FILTER = requestedMinPulseUs() "(or minPulseUs() ... - document which)": an undecided
   contract; with the clamp (limit 160k -> 97 us) the dashboard would show 250 while 97 is in force, or the reverse. Pick
   one (recommend: effective value, plus a separate key/flag for "clamped") and fix it in SPEC 1.3.
3. P1.md:217/219 `if (rpmV2.overspeedTrip() && !tripCode)`: the latch stays set, but if another trip (E02/E03/E05) latched
   first in the same pass/before, the E06/E07 line is never printed or logged (SPEC 1.3 "each ... is logged"); the outputs
   are already off, so no safety impact, only a lost diagnosis. Fix: log every newly latched module trip once (edge-detect
   the module latch) even when tripCode is already set.

## COVERAGE
Checked: every line of RpmV2.h (ISR debouncer, ring/snapshot, median/explain, acquisition/tracking/STALE/LOST, floor, both
E06 paths, E07/W07, configure/clamp/reset/resetStats); all 48 author tests (baseline 45 PASS / 3 INFO) and 33 mutants;
own experiments E1-E15 (duty, tone, starter field, accelerations x limits x ppr x filter x jitter x dropout (360 runs),
re-acquisition during over-speed, chatter/bursts, unequal widths/harmonics, missing pulses/random loss, broadband noise,
micros/millis wraps, numeric fuzz under ASan/UBSan, concurrency notes, target compile + objdump of the ISR placement);
every DEVIATION and OPEN item and the full integration recipe.
Not checked / limits: no real hardware or scope trace - the tone, starter-field, harmonic (1th/2th) and duty models are
assumptions built from HW_DECISIONS.md; the target build was compiled and disassembled but not run, ISR duration is an
estimate from the instruction count; flash-write deferral was reasoned from the core 3.3.11 sources (OPEN 3), not measured;
dual-core behaviour beyond "ISR and loop on core 1" was not exercised on silicon; the firmware integration (.ino) and the
dashboard are out of scope and were not reviewed.
