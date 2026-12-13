# Review round 2 - dimension fw-rpm (RpmV2.h + integration in ECU_ManualV1.ino + tests/host/rpm, sim RPM scenarios)

Work dir: SCR/fix/review2/work/fw-rpm (WD below). Repository read-only.

## Planned checks
- C1 curated items mod-rpm-1..6, M1..M3: re-run the reviewer/verifier programs against the final header, read code.
- C2 signal fuzzer (edges.h harness copy): random signal families vs ground truth -> wrong VALID with SIG=OK, missed or
  late over-speed with fuel on, false E06/E07 on clean/realistic signals.
- C3 targeted constructions: ppr-2 second pulse outside 30..70 % (CHATTER misclass -> 0.5x), ppr-1 chatter at 10..15 %
  of the period (AMBIG -> half-limit E06), step-reference chain lock after a dropout, storm guard on EMI bursts,
  re-acquisition after dropout/reset/configure.
- C4 integration: ISR/callees IRAM + data DRAM in the compiled ELF/map (core 3.3.11), spinlock use, attach once/CHANGE,
  gpio_intr_disable/enable semantics in core 3.3.11, update cadence vs 10 ms fast path, telemetry/CSV/CONFIG mapping,
  commands (rpmdetail, rpmreset, set ppr/rpmfilter/rpmedge/maxrpm live), trip consumption/TRIP2, A5 rotation.
- C5 old pipeline (450 us filter, ceilings, PWM model, learning, rest guard) completely gone.
- C6 own mutants against tests/host/rpm and tests/host/sim (rules not covered by mutate.sh).
- C7 lead question (d): every host-load / wall-clock dependent check in tests/host/**, dashboard harness, server check.

## Results
(filled in below as the checks run)

### fw-rpm-1 (HIGH, confidence high) Two pulses per revolution with unequal spacing (>= ~9 deg off 180 deg): no RPM reading AND no over-speed protection at any speed; fuel stays on to 220k with limit 152k
Mechanism (RpmV2.h): every candidate (measurement, fitAcq of train a / b, fitTrack, fitAnchor) needs single
periods within +-15 % of the (upper) median (explain() :433-447, fitAcq :451-461). A train whose consecutive intervals
alternate s*T / (1-s)*T with s <= 0.45 is never self-consistent (0.45/0.55 = 0.82 < 0.85), the relative floor does not
remove either pulse (both are wide), so train (b) = train (a). Result in evaluate(): e.ok false, ea/eb not ok ->
cand = 0 (:632-636) -> `ambig = shape_ == SH_AMBIG && cand > 0` false (:637) -> state LOST_NOISY with RNOISE=NOISY
(:673-676) and e06v_ = 0 (:691-697) -> the E06 window path (:705) and the fast path (fastArmed_ false) never run.
The engine never becomes VALID, so it is never qualified -> no E07 either (:719-726). Only EV:W07 every 5 s.
The pair sum (A->A interval = one revolution) is perfectly consistent but no rule looks at it.
Evidence:
- WD/x4.cpp (module, same ISR model as edges.h; ramp 60k -> 220k at 30k RPM/s, limit 152k, filter 20, fuel on,
  pulses A [0, 0.22T) and B [s*T, (s+0.22)*T)):
  `ppr 2 spacing 0.50: E06 at true 152700 | 0.46: E06 at true 156000 | 0.44 / 0.40 / 0.30: VALID 0/90, E06 never, E07 never`
  `ppr 1 spacing 0.50: E06 at true 76800 (2x, accepted) | 0.44 / 0.40: VALID 0/90, E06 never, E07 never`.
  The reviewed pre-F3A header behaves the same (pre-existing hole, not fixed by F3A).
- Whole firmware (WD/tests/host/sim copy, new scenarios x_a2_44, x_a2_40, x_a1_44, x_a1_40 in scenarios_rpm.inc:
  start with starter/valve/pump/ign, starter off, ramp to 220k): `ppr 2 spacing 0.44/0.56: trip=NONE | fuelOn=1 true now
  220000 | W07 lines 2 | last frame SIG=LOST RNOISE=NOISY RPM=0` (same for 0.40 and for ppr 1). x_a2_46: E06 at a true
  160,334 (+5.5 %).
- Field plausibility (WD/x3.cpp `analog`, WD/pulses.py): the owner's AMR sensor model v = b1 sin th + b2 sin(2 th + phi)
  through a comparator. With a 1-theta asymmetry and a phase phi between the components the comparator gives two
  NEAR-EQUAL pulses per revolution with unequal spacing, e.g. ppr 2 b1 0.52 phi 60: widths 0.245/0.275, spacing
  0.543/0.457; b1 0.35 phi 120: 0.548/0.452; ppr 1 b2 1.0 phi 30: 0.554/0.446. All of these: VALID 0/85, E06 never
  (ramp to 220k, limit 152k). The P7 guidance ("choose ppr 2 when a scope shows two near-equal pulses per revolution")
  leads the owner exactly into this configuration.
- The lead's accepted item (1) assumes an ambiguous two-pulse train trips E06 at about half the limit; that is only
  true when the two pulses are within ~0.455/0.545 of symmetric. Otherwise the real behaviour is "never trips".
- Test gap: P02a ("ppr 2, pulse B at 40..60 %: never CHATTER, never under-read") passes although B at 40..45 % /
  55..60 % gives no E06 at all; P02c ("never VALID") does not check E06 either.
Operator view: SIG=LOST, RPM=0, RNOISE=NOISY (not AMBIG), W07 every 5 s; A5 passes because the starter is on during
the normal start; nothing says that over-speed protection is off.
Fix (bounded): add a pair candidate: when the a- (or b-) intervals alternate, use sums of consecutive pairs
d[i]+d[i+1] (one revolution at ppr 1 with a second pulse, one revolution at ppr 2) - they are single periods and pass
fitAcq/fitTrack; for E06 use the conservative per-pulse value 2*60e6/(pairSum*ppr) (= true speed at ppr 2, 2x at
ppr 1, matching accepted item 1). Report the state AMBIG (RNOISE=AMBIG) whenever such a candidate exists. As a last
resort with fuel on and edges continuing: E06 on the train-(a) pulse rate (pulsesPerSec*60/ppr, over-reads -> fail-safe).
Add FAIL-able tests: spacing 0.40/0.44 at ppr 1 and 2 must trip E06 (P02a must assert E06, not only "not under-read").

### fw-rpm-2 (MEDIUM, confidence high for the mechanism / medium for field likelihood) Chatter at one crossing is no longer runnable: above ~112k RPM (floor 40) any bounce that survives the ISR floor is AMBIG -> no VALID -> E07 fuel cut; the reviewed pre-F3A header ran it VALID
Mechanism (RpmV2.h classify :543-561): an extra structure is CHATTER only when its far end lies within 15 % of T of an
edge (:555), or at ppr 1 within 12 % (:554/:561). A bounce that reaches classify() has both segments >= the configured
floor (shorter ones are removed in the ISR), so its far end is >= 2 x floor from the edge. With the default floor 40 us,
2 x 40 = 80 us > 0.15 T as soon as T < 533 us, i.e. above 112.5k RPM at ppr 1 (56k at ppr 2): the CHATTER class is
unreachable there by construction, every recorded bounce is AMBIG -> state LOST_NOISY (:671-672), never VALID; a qualified
engine then gets the fast E07 (last VALID >= 0.85 x limit) or the 1.5 s E07 rule. P1 of the curated list asks that the
"chatter at one crossing" signal stays runnable ("within about 15-20 % of the period").
Evidence: WD/tests/host/rpm/x2.cpp (runner.h, same ISR model as edges.h; ppr 1, floor 40, limit 160k, fuel on from 1 s,
qualified at 42k at 4.4 s, ramp 5-8 s to the target, a bounce active a / inactive a us on EVERY revolution from 8.5 s):
```
                         old (reviewed pre-F3A)      new (final)
rise a=42 tgt 120k       VALID 34/34, no trip        VALID 0/34 AMBIG 34, E07 10.20 s
rise a=50 tgt 100k       VALID 34/34, no trip        VALID 0/34 AMBIG 34, E07 10.20 s
rise a=70 tgt  80k       VALID 34/34, no trip        VALID 0/34 AMBIG 34, E07 10.20 s
rise a=42 tgt 150k       VALID 34/34, no trip        VALID 0/34 AMBIG 34, E07  8.70 s (fast E07, 0.2 s after onset)
fall a=42 tgt 100k       VALID 34/34, no trip        VALID 0/34 AMBIG 34, E07 10.20 s
fall a=50 tgt  80k       VALID 34/34, no trip        VALID 0/34 AMBIG 34, E07 10.20 s
```
(a=42 at 80k/100k rise: both VALID; a=70 at >= 136k: both fail. Random bounce on 30-50 % of revolutions fails in both
headers - pre-existing.) A physical source that produces such long segments needs a slow crossing: sine shaft signal +
ESC-PWM ripple through a comparator without hysteresis (WD/tests/host/rpm/x5.cpp): ripple 8 kHz at 50-70 % of the sensor
amplitude -> new AMBIG 26/26 at 80k-120k (old VALID 26/26 correct); at <= 30 % ripple both headers are VALID. Realistic
random analog noise (x1, sim.h model) did not trigger it. So the field likelihood is low-to-medium; the consequence is a
false fuel cut at high speed (fail-safe direction) and no RPM reading.
Fix: make the hug window aware of the floor at ppr 1 (train (b) cannot under-read at ppr 1, :561):
near = max(12 % T, 2 x minUs_ + 10 us) capped at ~25 % T, keeping the 30-70 % mid exclusion so a ppr-2 pulse B at
40-60 % can never be CHATTER. Add a FAIL-able test: ppr 1, floor 40, deterministic single bounce of floor+2 us per
segment on every revolution at 120k..limit -> VALID within 5 % and no E07.

### fw-rpm-3 (LOW, confidence high for the mechanism, low field likelihood) A short dropout (< ~0.4 s, inside the STALE hold) followed by a speed >= 37.5 % lower never re-acquires while the train is continuous
Mechanism (RpmV2.h :640-645, :699-704): during a dropout shorter than STALE_HOLD_MS + one evaluation the state goes
VALID -> STALE only, so no NO_SIGNAL evaluation ends chain_. When the train returns at 0.40..0.625 x the reference, the
step check marks it AMBIG with mul 2 and the chain extends refV_ = 2 x cand; at the next evaluation cand / refV_ is again
~0.5 -> AMBIG forever while edges continue (RELOCK_MS never expires because the reference is refreshed every 100 ms).
Evidence: WD/tests/host/rpm/x6.cpp (edges.h runEdges, ppr 1 and 2, floor 40, limit 160k; 100k steady, dropout D, return at
r2 steady for 6 s):
`fuel 0 D 0.3 r2 60000 / 45000: VALID 0/60, end LOST` (both ppr); `fuel 1 D 0.3 r2 60000: VALID 0/60, E07 at 8.83 s`;
D 1.0 s -> VALID after +1.00 s (chain ended by NO_SIGNAL, reference expires after 2 s); D >= 2.5 s -> VALID +0.10 s;
r2 30k (ratio 0.3) and 15k -> VALID +0.1/0.2 s. Same lock when the starter's EMI storm windows (no chain end) cover the
change. Not covered by the lead's accepted list (F3A's H7 covers a persistent half-rate train, not a real speed change).
Physical likelihood is low (needs >= ~95k RPM/s at 100k, or ~10k RPM/s at 10k). Consequence: no RPM display for the
rest of the run, E06 at ~half the limit on the x2 candidate (not qualified) or E07 (qualified) - fail-safe.
Fix: end the chain also after STALE (only a VALID evaluation, not a STALE gap, may carry the reference across a gap), or
require the chained ambiguous candidate to stay continuous with the edges for > N evaluations before it is extended;
add a test "D 0.3 s, return at 0.6 x -> VALID within RELOCK_MS + 0.2 s".

## Curated items (final header)
| id | verdict | proof |
|---|---|---|
| mod-rpm-1 | PARTLY | The 0.5x VALID self-lock is gone: the ISR floor no longer follows the period (ISR at the configured floor only, relative floor applied loop-side); P01a/P02a/P03 pass; x4 ppr 2 spacing 0.50/0.46 trips E06 at true 152.7k/156.0k. NOT fixed for the same analog family when the two pulses are not ~180 deg apart: no VALID and NO over-speed protection (fw-rpm-1). |
| mod-rpm-2 | FIXED | P05/P05b pass; sim f3_duty10 passes; duty 10-90 % keeps the window path. Remaining "pulses vanish below 0.85 x limit -> 1.5 s E07" is accepted item 4. |
| mod-rpm-3 | FIXED | x3 tone 2500/2580/2650 Hz, ppr 1/2, 20 s (fuel from 10 s): never CLEAN, rotationProven 0, never qualified, W07 2, W08 4, no E06. Dominant tone during a run = accepted item 3. |
| mod-rpm-4 | PARTLY | F3A mutate.sh: 56 killed, 1 accepted (V_S1) - not re-run here. But of my 19 extra mutants 10 survive, two with proven harm (Y25: silent 0.5x VALID lock, no E06 = the mod-rpm-1 class; Y02: no re-acquisition) -> fw-rpm-4. P02a/P02c do not assert E06 (fw-rpm-1). |
| mod-rpm-5 | FIXED | x3 loss: random loss 0.20/0.35/0.45 at 42k/60k/100k on a qualified engine -> no E07, no wrong VALID. |
| mod-rpm-6 | FIXED | ECU_ManualV1.ino :1234 CSV rpm/fRpm empty unless VALID/STALE; :1825 RPM_FILTER = minPulseUs() (effective clamped floor); :1441-1452 TRIP2 once per code per latch episode. |
| M1 | FIXED | mutate.sh V_Q1 (E07 ignores LOST_NOISY) and V_D3/V_D4 (relative floor removed / halved) are in the killed set of F3A; my Y-mutants see "Mutation check". |
| M2 | FIXED | widthsAlternate() -> AMBIG for the 2-theta ppr-1 case (no 2x VALID lock); header lines 37-38 document the ppr choice. Note: for 2-theta + 1-theta mixes with a phase the result is fw-rpm-1, not "E06 at half the limit". |
| M3 | FIXED | Storm guard :333-340 (> 60k edges/s -> gpio_intr_disable until the next evaluation), P09a/P09b pass; CHANGE kept (needed for run lengths). ISR cost on silicon not measured (accepted item 7). |

## Integration (C4/C5) - no defects found
- ELF (core 3.3.11 build in WD/build): rpmIsr 0x400813c0 in .iram0.text; callees esp_timer_get_time 0x40083a74,
  esp_timer_impl_get_counter_reg 0x40083a30, xPortEnterCriticalTimeout 0x4008e654, vPortExitCritical 0x4008e760 all IRAM;
  rpmV2 0x3ffc47b4 (.dram0.bss), rpmMux 0x3ffbdd34 (.dram0.data); GPIO_IN1_REG read before the timestamp; no division /
  float in the ISR. Dispatch via the non-IRAM GPIO ISR service (__onPinInterrupt in flash) - consistent, since that
  service is masked during flash operations. gpio_intr_enable/disable only from loop().
- rpmService() twice per loop pass; E06/E07 edge-detected -> tripEngine(6|7); TRIP2 rule; ack refused while fuel on;
  A5 refuseNoRotation; telemetry/CSV/CONFIG mapping; rpmreset/rpmdetail/set ppr|rpmfilter|rpmedge refused while live;
  set maxrpm live keeps the measurement. Old pipeline (450 us filter, ceilings, PWM model, learning, rest guard)
  completely gone (only comments and the ALEARN=0/0 compatibility key remain). No ESP32Servo.

### fw-rpm-1 addendum (broader evidence)
WD/x3_ppr2pos.out (final header, ppr 2, A at 0, B at phase pB, widths 7-30 %, floors 20/40, ramp 60k -> 200k, limit 152k,
fuel on): 132 parameter sets print "VALID 0/65 ... E06 -1.00" (no reading, no over-speed trip) for pB = 0.20, 0.22, 0.25,
0.28, 0.30, 0.35, 0.40, 0.60, 0.65, 0.70, 0.72, 0.75, 0.78, 0.80, 0.82. Only B within ~0.455-0.545 of the period trips.

## Mutation check (C6) - WD/tests/host/rpm/mutate_y.sh (mutate.sh with 19 own mutants), WD/mut_y.out
Killed: Y06 (A04c), Y20 (P08g A03), Y23 (P07b), Y26 (P04c P05c), Y27 (P08b), Y28 (P06c), Y29, Y30, Y31.
SURVIVED: Y02 NO_SIGNAL never ends the step chain; Y03 fast path with 3 explained intervals; Y04 fast path without the
plausibility cap; Y05 storm minimum span 200 us; Y07 edgesGo ignores the edge-rate collapse; Y08 hold 5 s; Y10
plausible-step margin 30 %; Y16 configure keeps a relative floor below the new floor; Y24 hug window 10 %; Y25 hug 25 %.

### fw-rpm-4 (MEDIUM, confidence high) Surviving mutants with proven harm: widening the chatter window to 25 % creates a silent 0.5x VALID lock with no over-speed trip; removing the NO_SIGNAL chain end prevents re-acquisition - the suite stays green
- Y25 (hug window 15 % -> 25 %, RpmV2.h :555): WD/m_Y25/x3 ppr2pos: ppr 2, B at 78-82 % of the period (i.e. 18-22 %
  before A), floor 20: `VALID 65/65 (correct 0, under-read 65) ... E06 -1.00` in 7 parameter sets (final header: 0
  under-read rows). That is a 0.5x reading with SIG=OK and no over-speed protection (questions a+b). rpm_tests and
  policy_tests both pass with this mutant. Any later tuning of the chatter window (the natural fix for fw-rpm-2) can
  re-introduce mod-rpm-1 silently.
- Y02 (RpmV2.h :704 removed): WD/m_Y02/x6: after a 1.0 s dropout at 100k the signal returns at 60k/45k -> VALID 0/60
  for 6 s, `end LOST`, E07 at 8.83 s with fuel (final header: VALID after +1.00 s). Suite green.
- Y24 (hug 10 %): chatter at 10-15 % of T becomes AMBIG -> no VALID / E07 on a qualified engine; suite green (the
  boundary the spec asks for, "about 15-20 %", is not pinned).
- Y03/Y04 weaken the fast-path guards (false E06 risk on noise) and Y10 lets a jump of up to 30 % keep trust; Y05, Y07,
  Y08, Y16 unquantified. Harm not measured for these.
Fix: add FAIL-able tests: (1) ppr 2, B at 15-25 % and 75-85 % of the period, widths down to the floor -> never VALID
below 0.75 x truth (kills Y25); (2) ppr 1, single bounce whose far end is at 12/14 % of T -> VALID (kills Y24); (3) dropout
1.0 s then return at 0.6 x -> VALID within RELOCK_MS + 0.2 s (kills Y02); (4) fast path with exactly 3-4 explained
intervals above the limit -> no trip, implausible > PLAUSIBLE_MAX_RPM fast value -> no trip (Y03/Y04); (5) 25 % jump
inside the re-lock window -> new episode, untrusted (Y10). Add Y02..Y31 to mutate.sh.

### fw-rpm-5 (LOW, confidence medium) Broadband comparator noise (fc 100 kHz, sigma 0.3) costs 20-33 % of the VALID rows at 42k where the old header had none
WD/x1.cpp (sim.h analog model): `fc 100000 sigma 0.30 tgt 60000 s1: idle VALID 100/150 ... hold VALID 360/380 LOST 20`
(s2: 120/150, 370/380); old header 150/150 and 380/380. No trip, qualification time unchanged (4.3-4.4 s). Display
flicker and a slower W07 clear only. Fix: none required; keep as a regression baseline.

## fw-rpm-6 (LOW, confidence high) = lead question (d): checks whose result depends on host load or wall-clock time (+ robust replacement)
tests/host/**
1. rpm/rpm_tests.cpp:270-287 A02 "update() bounded": worstNs < 2e6 from CLOCK_THREAD_CPUTIME_ID (sim.h:108-111).
   Thread CPU time removes preemption, but the bound still depends on CPU speed / sanitizer / emulation. Replace with an
   operation counter (records scanned, sort steps) compiled in under a test macro, asserted against a fixed budget; keep
   the microseconds as INFO.
2. rpm/concurrency_test.cpp C01: interleaving of the ISR thread and update() is left to the OS scheduler (yield every
   16 edges); `samplesAfter >= evals/2` and VALID >= 99 % depend on how often the main thread runs. Measured robust here
   (3,750 calls in 8/8 runs, also pinned to 1 CPU with 2 busy loops), but not guaranteed. Replace the value checks with a
   seeded lock-step variant (ISR thread waits on a semaphore every N edges, N from a seeded RNG); keep the free run only
   for ThreadSanitizer.
3. rpm/mutate.sh:121-128: timeout=600 s per test binary, and a timeout counts as KILLED; jobs = cpu_count. On a loaded
   host a surviving mutant can be reported killed. Count a timeout as INCONCLUSIVE (exit non-zero, re-run serially) or
   cap simulated work inside the binaries.
4. tests/host/run.sh and sim/run.sh: no time limit at all (a hang blocks CI for the job default). Wrap each suite in
   `timeout` with a generous budget and report "TIMEOUT" separately from FAIL.
   (sim harness and egt tests use simulated time only - no wall-clock dependence found.)
Dashboard harness (fix/web/harness)
5. run_all.js:15 spawnSync timeout 300 s per script; lib.js:480 waitForTimeout(settleMs 400); lib.js:489-490
   waitForFunction 5 s.
6. s02:10-17 sleep(4000) then "hb >= 6 in 4 s"; s02:42/47 sleeps before reads.
7. s03:64-80 latency checks (<= 5 ms write call, <= 5 ms after the in-flight frame, <= WRITE_DELAY+12 / 2*WRITE_DELAY+15
   ms net, raw <= 120 ms), "backlog >= 10" (depends on timer cadence), "no fuel command within 1.5 s".
8. s04:16-109 "retries spaced 250..450 ms", exactly 6 writes after sleep(2600)/(4000), "Space < 2 s after ALL-OFF".
9. s05:11-57 sleep(2300) resync window, 1.5 s hold window.
10. s06:27-66 hb median 400..600 ms and max gap < 800 ms (normal, hidden tab, CSP fallback, file://).
11. s09:17/28 telemetry age < 300 ms. 12. s15:48 "no CONFIG_DATA within 3 s" toast after a sleep. 13. s18:31 "1000
    appends < 150 ms". 14. s01:42/50-51 waitForTimeout(80), click timeouts 2 s.
   Replacement: Playwright page.clock (install + runFor/fastForward: fake Date, performance.now, setTimeout/Interval) for
   cadence/retry/hold/toast checks (s02, s04, s05, s06 main-thread path, s09, s15); for the Web-Worker heartbeat inject a
   controllable tick source into the worker or assert the 500 ms interval parameter and count ticks per fake second;
   s03: assert frame ORDER (estop is the next frame after the in-flight one, nothing in between - already present) and
   the number of frames written, keep ms values as INFO; s18: count DOM nodes touched per append instead of time;
   replace every sleep(n)-then-read with waitForFunction(condition).
Server check script (fix/server/check.sh)
15. :42 start(): server must log "running on" within 10 s; :87 `sleep 0.3` after starting the mock (no readiness check).
16. :220-243, :344-363, :453, :467 rate-limit sequences and floods (exact "120 x 200 then 429", "10 x 200, 11th 429",
    "5 x 401 then 429", {"200":120,"429":10180}, {"401":10005,"429":295}) assume every request of a sequence lands in
    the same 60 s fixed window (server.js:87-123, windowMs 60_000, sweep every window). A slow host that crosses the window
    edge changes the counts. Replace with an injectable window (test-only env such as RATE_WINDOW_MS=600000) or a
    test clock, and fail as INCONCLUSIVE when a sequence took longer than the window.
17. :320-334 "401/413 immediately": regex '^4xx (0|1)\.' on curl time_total (< 2 s; check_run1.txt has a failure
    "413 24.413131"). Replace with "server answered before the body was sent": curl %{size_upload} < 5 MB (or the
    server closed the request early), independent of time.
18. :339-341, :464-466 RSS growth < 30 / 40 MB after `sleep 0.5` (GC timing). Replace with table-size counters from a
    test-only endpoint, or node --expose-gc + forced GC before reading memory.
19. :305-317 atomic-replace check can pass vacuously when the 8 uploads finish before the 60 downloads overlap them;
    assert that overlap happened (rate-limit the uploads, count downloads that started while an upload was in flight).
20. :532 (--slow) "primary hangs -> timeout 45 s then fallback" regex '^200 4[5-9]\.' fails above 50 s on a loaded
    host; make the AI timeout configurable for the test instance (e.g. 2 s) and assert the fallback, not the duration.
21. req()/curl -m 30 / -m 60 per request: generous, but wall-clock.

## Coverage / not checked
Checked: whole RpmV2.h (740 lines) and its integration in ECU_ManualV1.ino; tests/host/rpm run.sh (39 PASS + rpm_tests,
ALL PASSED, 41.6 s); ELF/map of a core 3.3.11 build; experiments x1 (analog noise old vs new), x2 (bounce), x3 (curated
spot checks, ppr-2 position sweep, analog AMR model, tone, loss), x4 (spacing), x5 (ESC ripple), x6 (dropout / re-lock),
whole-firmware sim scenarios x_a2_44/40, x_a1_44/40, x_a2_46; 19 own mutants (+ two harm proofs).
Not checked: ISR timing on silicon (accepted item 7); dashboard rendering of RNOISE=NOISY vs AMBIG; full mutate.sh not
re-run (F3A's 56/57 taken from its notes); TSAN run of C01 not repeated; ppr-2 falling-edge chatter beyond H9.
