# F3A - RPM module hardening (RpmV2.h + tests/host/rpm)

Owned and changed: `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h`, `tests/host/rpm/**`. Nothing else touched, no git
writes, no version bump. Scratch work (not in the repo): `SCR/fix/build/f3a/` (`before/RpmV2.h` = the reviewed header,
`exp/` = the reviewer/verifier experiments re-run before (`out_before`) and after (`out_final2`), `rpmprobe/` = target
probe sketch, `probe_build/` = its ESP32 build, `isrpath.py` = worst-case ISR path from the ELF, `mut_all.txt` /
`mut_all2.txt` = first / final full mutation run, `run_final.log` = final run.sh output). SCR = SCR.

Result: every curated item (mod-rpm-1..6, M1..M3) handled by implementing P1..P9. Clean signal unchanged (E06 worst
delay A03 = 233 ms, as before; A07 accuracy unchanged; all old R/V/A cases pass). run.sh: 47 + 39 PASS, 2 INFO, ~24 s.

## 1. Final design in short (RpmV2.h)
- ISR `onEdge()` (RpmV2.h:132-156): run-length debouncer at the CONFIGURED (clamped) floor only. Every run >= floor is one
  record in a 256-entry ring: start (32 bit) + 16-bit word {bit15 level, bit14 pulse flag, bits0-13 length saturated at
  16383 us}. Pulse = active run after an inactive run (same rule as before). No dependence on the measured period any more
  (the feedback "ISR floor = period/5" behind mod-rpm-1/-2 is gone). Integer only, no loop, no call.
- Loop `update()` (:160-179): copy new records (critical section, <= 256), storm guard, every 10 ms fast path, every
  100 ms `evaluate()` (:587-737).
- Two trains from the same records (`buildTrains()` :344-394): (a) = pulse-flag records (configured floor), with each
  pulse's width and preceding gap; (b) = the records re-debounced at the relative floor
  F = max(minPulseUs, min(p80(a-intervals)/5, capRuns(active runs), capRuns(inactive runs))) (:369-381), capRuns =
  half the 75th percentile of the newest <= 32 runs that are >= rel/2 (:424-431), F <= 16382 us.
- `classify()` (:500-563) over the newest <= 24 b-intervals of the window: SAME / SPORADIC / CHATTER / DUTY / AMBIG (+ STEP
  from the step check, STORM from the guard), see P1.
- Fits: acquisition `fitAcq()` (:451-461) newest 8 intervals within 500 ms all singles +-15 % of their median, newest pulse
  <= 3 medians old; tracking `fitTrack()` (:463-472) >= 80 % of the window explained as 1..4 x median, >= 3, fresh <= 3 m;
  anchored `fitAnchor()` (:474-482) >= 80 % explained as 1..4 x the last period, >= 50 % singles, n >= 4, fresh <= 3 periods.
  Window: acquisition 400 ms, tracking 6 periods clamped to 100..400 ms (:600-604).
- Step reference (:638-648, :698-704), trust (:649-660, :679-686), E06 value (:690-697), E06 window path (:705-710),
  E07 (:712-727), W07 (:728-731), W08 (:732-736), storm guard (`stormGuard()` :333-340).

## 2. Per finding: what was wrong, what changed, proof (before = reviewed header, after = final header)
Proof sources: `exp/out_before` vs `exp/out_final2` (verifier/reviewer programs v1..v13, fx, unchanged, run against both
headers), policy tests P01..P11 (tests/host/rpm/policy_tests.cpp), mutation run (section 6).

### mod-rpm-1 (high) ppr 2 unequal widths -> self-made 0.5x VALID, E06 never trips
- Wrong: before RpmV2.h:221-225/239 pushed floor = period_/5 into the ISR; pulse B narrower than that became a short run,
  the full-revolution intervals fitted k=1 -> 0.5x VALID, which raised the floor further (self-locking).
- Changed: ISR floor is the configured floor only (:138); relative floor applied on the loop side to a copy of the same
  records, capped by the observed runs (:369-381); trains (a)/(b) classified (:500-563); a train whose extra pulses are not
  chatter is AMBIG (never VALID) and E06 runs on the HIGHER self-consistent candidate (:631-636, :690-697); a 0.40..0.625 x
  step against the reference is AMBIG with E06 on 2 x (:644).
- Before -> after:
  - v1 (ppr 2, A 25 %, B = wB of the half period, ramp to 200k, limit 152k, filter 20/40, both edges): wB <= 0.20:
    VALID 80/80 with 60-79 rows at 0.5x, E06 NONE, qualified -> after: 0 half rows in all 24 cases, E06 at a true
    152.7k-153.9k in all 24 cases.
  - v1b A 0.25/B 0.072: VALID 90/90 (89 half), E06 NONE, qual 2.60 -> after: VALID 0/90 (AMBIG), E06 at 6.09 s (true
    152.7k). A 0.165/B 0.072: before correct VALID 152,964 and 161,943 above the limit without a trip -> after E06 at
    6.09 s.
  - fx S1 (ppr 2 A.25/B.095): VALID 78/78 all wrong, E06 NONE -> VALID 0/78, E06 YES.
  - v13 ppr 2 a2 0.56/0.60: 0.5x on 89/90, E06 NONE -> E06 at a true 153k (AMBIG). a2 0.30/0.52 unchanged (0.5x): there
    the comparator makes ONE pulse per revolution, i.e. ppr 2 is a misconfiguration (analytically single-pulse); see P7.
  - Tests: P01a, P02a (569 cases ppr 2 B at 40-60 %, 5k..250k, never CHATTER, never under-read), P03a/b/c. Mutants V_D3,
    V_D4, N05, N25, N26 (relative-floor/discriminator damage) are killed.

### mod-rpm-2 (medium) duty outside ~20..80 % -> VALID/STALE oscillation, E06 window path and E07 disabled
- Wrong: same floor feedback; with the pulses rejected at period/5 the state alternated VALID/STALE, which reset osWin_
  and the qualification run; with the clamped filter the E06 became a 1-2 s late E07.
- Changed: no floor feedback; DUTY class (b collapsed to <= 1/4 of the a-pulses while (a) is >= 80 % regular -> measure on
  (a), :506-509); a non-VALID evaluation while edges continue keeps osWin_ and qualRun_ for <= 500 ms (:688, :710, :718);
  fast E07 for a qualified engine whose last VALID was >= 0.85 x limit (:723-726).
- Before -> after:
  - v2 steady 42k/150k duty 5-19 %/81-95 %: before VALID 15 / STALE 15 of 30 (verifier) -> after VALID 30/30 whenever the
    narrow run is above the configured floor (150k duty 5 % = 20 us < 40 us floor: LOST 30/30, no fabricated value).
  - v2c (filter 20, duty 0.18..0.08 at 152k): E06 +30..+197 ms, E07 2.2-4.0 s late at 220k -> E06 +27..+30 ms in every
    case down to duty 0.08.
  - fx S2 (duty 30 % -> 12 %, 60k RPM/s): E06 NONE -> YES; fx S3 (42k duty 10 %): VALID 19/38 -> 38/38.
  - P05: trusted, qualified engine, ramp 100k -> 200k at 25k RPM/s: duty 10/22/90 % (filter 40), 10/90 % (filter 20),
    filter 250 clamped to 97 us at 25/35 %: fuel cut (E06, or the fast E07 when the pulses vanish) within -3..+5 % of the
    limit. 22 % with the clamped filter is an INFO row (hazard H6). P05b: steady duty 5..95 % never cycles.
  - P1.md OPEN 4 restated (for the docs): the measurement needs both runs of the pulse >= the EFFECTIVE (clamped) floor at
    1.15 x limit; below that the pulses vanish -> fast E07 (qualified, last VALID >= 0.85 x limit) or the 1.5 s rule.

### mod-rpm-3 (high) 2.5-3.3 kHz tone: phantom VALID at rest unlocks A5, qualifies E07, suppresses W07
- Wrong: acquisition accepted any periodic train; every VALID counted as rotation/qualification.
- Changed: trust attribute (:649-660): a new episode is trusted only when acquired <= 25,000 RPM; continuation needs the
  re-lock window plus a plausible step (150,000 RPM/s + 3 %). Rest check (:679-686): fuel AND drive off, value >= 95 %
  of the value 2 s earlier -> untrusted. Untrusted VALID: RNOISE=UNTRUSTED (:190), rotationProven() false (:200), no
  qualification (:714), W07 not suppressed (:730), W08 rate-limited (:732-736). E06 still counts every VALID (:692).
- Before -> after:
  - v3 ppr 1, limits 160k/152k, tones 2500..3300 Hz, duty 0.5/0.3: before CLEAN, qual Y, W07 0 in all 24 cases -> after
    CLEAN 0, qual N, W07 shown, E06 only where the tone reads above the limit (unchanged).
  - P04a (35 s at rest, ppr 1/2, 2.5..3.0 kHz): UNTRUSTED, no rotation proof, never CLEAN, W08 once per 30 s.
  - P04b (tone, fuel on): never qualified, W07 shown, W08 every 5 s, E06 only above the limit. K02/K02b (2.7 kHz, pump on)
    now PASS/FAIL.
  - P04c: steady 24k at rest untrusted within 2.5 s; with the starter on it stays trusted. P04e: real spool trusted,
    rotation proven, qualified; coast-down stays trusted. P04d: reboot at 60k = untrusted (documented hazard H2).
  - Dominant tone during a run (v3b amp >= 1.5 at 2500 Hz: E06 NONE before and after): not separable by timing; P11 INFO
    (hazard H5, hardware fix).

### mod-rpm-4 (medium) tests miss safety mutations
- Changed: new FAIL-able suite policy_tests.cpp (39 checks + 1 INFO, section 5), K02/K02b PASS/FAIL, mutation script
  tests/host/rpm/mutate.sh (57 mutants: the reviewers' F3, W2, F4, G1, G3, G4, Q2, S2, T3-T6, X3, the verifier's V_*, and
  36 mutants of the new rules). Results in section 6.

### mod-rpm-5 (medium) random pulse loss >= 35 % -> false E07
- Wrong: from STALE/LOST only the strict 8-singles acquisition (probability (1-p)^8); upper median hid T under 2T.
- Changed: anchored re-lock within RELOCK_MS = 2000 ms of the last VALID (:606, :625-627), also as tracking fallback
  (:622-624): >= 80 % of the intervals explained as 1..4 x the last period, >= 50 % singles, n >= 4, newest pulse <= 3
  periods old. A 0.5x train is refused by the step check (:644): 0.40..0.625 x the reference -> AMBIG, E06 on 2x.
- Before -> after:
  - v5 (verifier): E07 in every seed at p >= 0.35 (42k/60k/100k) -> after: 42k p 0.35: VALID 94-98 of 100, never LOST
    long enough; P06a: random loss 10..35 % on a qualified engine at 42k/60k/100k, 3 seeds: no E07, >= 85 % VALID, never
    a wrong VALID up to 50 %.
  - v11 every 3rd pulse lost: LOST + E07 4.70 s -> VALID 28/28 correct; every 2nd lost: VALID 28/28 at HALF speed ->
    never VALID (AMBIG). P06b (qualified 60k): every 2nd -> never VALID at half speed, E07 after 1.5 s; 3rd..5th -> VALID.
  - P06c: 1 s dropout at 100k, returning at 97k: VALID within 210 ms, trusted, no E07; returning with every 2nd pulse
    missing: no VALID before E07, never trusted.

### mod-rpm-6 (low) recipe contradictions
- Fixed in the recipe below (section 9): CSV rpm/fRpm empty unless VALID/STALE; CONFIG_DATA RPM_FILTER = minPulseUs()
  (effective, clamped); module latches edge-detected, each newly latched E06/E07 logged once (`EV:TRIP2|<code>` + SD EVENT
  row) when another trip is already latched, tripEngine() first-wins, no re-run of side effects.

### M1 (verifier) more surviving mutants (V_Q1, V_D3, V_D4, V_G4, V_T2)
- All five killed now (section 6). V_Q1 by P07a (noisy loss of a qualified engine -> E07 1.5..2.1 s after the noise),
  V_D3/V_D4 by P01/P02/P03, V_G4 by P03c, V_T2 by P10 (millis wrap inside the fuel-on 3 s timer).
- fx S4-S6 before -> after: S4 chatter at 5k/42k (rise/fall/both, 45/80 us): before VALID 0/38 in 9 of the 12 cases,
  37/38 with 2 wrong rows in 2, 38/38 in 1 -> after 38/38 correct in all 12; at 150k the 45/80 us segments are 30-53 % of
  the period: never VALID, never wrong, before and after (P01d). S5 (ppr 1 + 2nd harmonic) a2 >= 0.65: 28/28 wrong (2x)
  VALID -> 0 VALID (AMBIG; E06 at 120k where 2x reads above the limit, as before); a2 0.55 at 42k: before 28/28 correct
  -> now AMBIG (P1 requirement 3, hazard H1). S6 (one extra pulse per revolution): 0.525 T was VALID 28/28 correct only
  because the old floor happened to remove it (2x with V_D3) -> AMBIG now (mid-period = second-pulse signature);
  0.30 T/0.03 T: before 0/28 -> CHATTER, 28/28 correct; 0.30 T/0.08 T and 0.70 T: 0 VALID before and after.

### M2 (verifier) ppr guidance
- Header comment RpmV2.h:37-38 (P7). v13 ppr 1 a2 >= 0.56 (2-theta hump): before 2x VALID (a2 >= 0.64) -> now AMBIG,
  never VALID, E06 at about half the limit (true 77-79k, limit 152k) = the documented fail-safe over-read.

### M3 (verifier) interrupt storm
- Storm guard (:333-340, :595-597), P6. P09a: 150k edges/s storm -> masked per window, LOST_NOISY, ISR count bounded,
  never VALID; clean 60k afterwards re-acquires. P09b: never engages at 250k ppr 2, clean or with 2x edge chatter.

## 3. Policy items P1..P9: implementation and exact parameters
- P1 two candidates: trains (a)/(b) as in section 1. Classification (:500-563), for the b-intervals [r0, r1) of the window
  (<= NCLS 24): an a-pulse at r0 belongs to r0; an a-pulse within 15 % T before r1 belongs to r1 when r1 is no a-pulse;
  every other a-pulse is an EXTRA; its structure = pulse + preceding gap, each part only when shorter than F.
  - SAME: no extras (ppr 1 and even/odd a-widths differ >= 1.3 x over >= 4+4 pulses -> AMBIG, :485-497) -> measure (b).
  - DUTY: nB * 4 <= nA and >= 80 % of the a-intervals explained as 1..4 x their median -> measure (a).
  - SPORADIC: extras * 4 <= b-intervals -> measure (b).
  - CHATTER: every extra structure within 15 % T of r0, of the (b) fall or of r1 AND its phase outside 30..70 % T; at ppr
    1 also: every structure within 12 % T of one of those edges -> measure (b); RNOISE WARN (CLEAN needs SAME).
  - AMBIG: anything else (> 10 a-pulses in one b-interval counts as AMBIG): state LOST_NOISY, rpm 0, ambiguous() true,
    RNOISE AMBIG; no A5, no qualification, W07 not suppressed.
  - Proof: P02a (1) 569 cases ppr 2, B at 40..60 %, any width >= floor, 5k..250k, jitter 0.2 %, loop jitter 2.5 ms: never
    CHATTER, never under-read. P02b (2) 284 cases, 1..3 bounce pairs within 10 % T of the rising/falling edge (ppr 1) or
    the rising edge (ppr 2), duty 12..88 %: VALID correct, never AMBIG (ppr 2 falling edge: deviation D2). P02d: SPORADIC
    boundary (extras on 1/3 of the revolutions AMBIG, 1/6 VALID). P02c (3) 30 cases ppr 1 2-theta
    hump a2 0.55..1.5, 5k..120k: never VALID, AMBIG telemetry LOST/0/AMBIG.
  - Architecture: the recommended one with records of RUNS instead of edges (deviation D1).
- P2 E06 on the higher candidate: E06 value (:690-697) = rpm() while VALID; else (not stormed) max(mul x candidate,
  self-consistent fitAcq of (a), of (b)), each <= PLAUSIBLE_MAX_RPM 400,000; mul = 2 after a 0.40..0.625 x down-step.
  Window path (:705-710): e06Rpm() > limit on 2 consecutive evaluations, fuel on. Fast path (:568-584): armed when the
  E06 value >= 0.85 x limit with fuel on, runs on the train/multiplier that gave the value (fastOnA_, fastMul_), median
  of the newest <= 8 intervals within 50 ms (n >= 5, >= 5 explained), > limit and <= 400,000 on 3 consecutive 10 ms
  checks. Trip report RPM = tripRpm() = the candidate that tripped. Header comment :30-35 states the half-limit consequence.
- P3 duty / vanishing pulses: DUTY class; hold of osWin_/qualRun_ for <= HOLD_MS 500 ms while edgesGo (edges >= 40/s and
  >= 1/4 of the rate at the last VALID, or a storm window) (:688, :710, :718); fast E07 (:723-726): qualified, fuel on,
  state != VALID, edgesGo, lastValidRpm() >= 0.85 x limit, 2 consecutive evaluations; edges stopped -> LOSS_MS 1500 rule.
  P07b: E07 <= 0.45 s after the event at 140k (limit 160k) for noise or vanished pulses (measured +0.20 s); cable break
  -> 1.5 s rule; ONE non-VALID evaluation (120 ms mask, or a 40 ms pulse hole with edges continuing) -> no E07. P08g:
  the E06 window count survives one non-VALID evaluation.
- P4 trust: TRUST_MAX_RPM 25,000 (every recorded tone >= 150k at ppr 1 / >= 75k at ppr 2; a real start passes the
  starter range, the firmware's own starter ceiling is 15-20k, idle ~42k). DRPM_MAX 150,000 RPM/s + 3 % (a 150k turbine
  spools at most ~35k RPM/s by the firmware's own notes; 4x margin). Rest check REST_MS 2000, ratio 0.95, fuel and drive
  off. W08: VALID && untrusted, first at once, then >= W08_GAP_FUEL_MS 5000 (fuel on) / W08_GAP_REST_MS 30000 (fuel off)
  after the last W08; token RPM_UNTRUSTED via takeW08()/w08Rpm(). New input update(..., driveOn).
- P5 re-lock: RELOCK_MS 2000, fitAnchor (80 % explained k 1..4 of the last period +-15 %, >= 50 % singles, n >= 4, fresh
  <= 3 periods). 0.5x guard: step reference = last VALID, extended by ambiguous evaluations while the train continues
  (NO_SIGNAL ends the chain), <= 2000 ms old; candidate 0.40..0.625 x -> AMBIG + E06 on 2x; candidate 1.6..2.5 x and faster
  than STEP2X_RPM_PS 20,000 RPM/s -> AMBIG (extra pulse), reference not extended. A jump outside 150k RPM/s starts a new
  episode (trusted only <= 25k): P04f (trusted 20k, tone at 162k 0.5 s after the stop -> untrusted).
- P6 storm guard: STORM_EDGES_PS 60,000; checked in every update(): edges since the window start x 1e6 > 60,000 x
  max(elapsed us, 2000) -> RPMV2_IRQ_DISABLE(), stormCount()++; RPMV2_IRQ_ENABLE() at the next evaluation; that window =
  LOST_NOISY, shape STORM, no E06 candidate from it. Clean maximum 250k x 2 ppr = 16,667 edges/s (33k with 2x chatter).
- P7 ppr guidance: header :37-38 ("ppr 1 errs on over-read (false E06 = fail-safe), ppr 2 on under-read; choose ppr 2
  only when a scope shows two near-equal pulses per revolution at several speeds").
- P8 tests: section 5; mutation script section 6.
- P9: header-only, `<stdint.h>/<stddef.h>/<string.h>` only, timestamps passed in, ISR integer-only and loop-free,
  every time difference unsigned 32-bit (P10 wraps). API changes: section 9.4.

## 4. Measurements
- Target (ESP32 Arduino core 3.3.11, probe sketch `SCR/fix/build/f3a/rpmprobe/rpmprobe.ino` = recipe ISR + hooks, built
  with toolchain/compile_fw.sh into `SCR/fix/build/f3a/probe_build`; the main sketch was NOT built): compiles, 0
  warnings from RpmV2.h. `rpmIsr()` at 0x40081174 in .iram0.text (0x40080404..0x4008f86f), 206 bytes, onEdge() inlined.
  Calls only esp_timer_get_time 0x4008332c, xPortEnterCriticalTimeout 0x40088444, vPortExitCritical 0x40088550 (all IRAM);
  its literals are in the IRAM literal pool (GPIO 0x3ff44040, mux 0x3ffbdb60 .dram0.data, rpmV2 0x3ffc1d50 .dram0.bss);
  no flash tables or strings. Worst-case executed path (isrpath.py over the ELF): 68 instructions incl. the 3 calls'
  call sites (before: 76; static size 79 instructions, before 100). Per-edge cost <= before.
- RAM: sizeof(RpmV2) 4376 B (was 640 B): +3736 B .bss (256-record ring + its loop mirror 3 KB, train buffers 1 KB).
- Stack (-fstack-usage, loop task): worst chain evaluate 352 + classify 656 + widthsAlternate 240 + sortIns 32 = 1280 B
  (buildTrains 496); the Arduino loop task has 8 KB.
- Loop critical section: copies <= 256 records (typically <= 20 per 1 ms loop pass at 250k ppr 2); estimate <= ~11 us at
  240 MHz in the worst case (loop stalled >= 15 ms at the maximum rate). Not measured on silicon.
- update() cost (host, callgrind, x86 instructions): evaluation 31k-47k per 100 ms; fast path ~13k per 10 ms, only while
  armed (fuel on and E06 value >= 0.85 x limit). Estimated well below 1 ms per evaluation on the ESP32 (not measured).
- Clean signal: E06 worst delay A03 = 233 ms (before 233 ms); A07 accuracy unchanged; all old R/V/A cases pass.
- Range: P05c 1150/1500/2500 RPM, ppr 1/2, duty 10/50/90 %, starter on: VALID, trusted, within 1 % from 1 s (the old
  header failed most 1150-1500 cases at duty 10/90 %); P02a/P09b up to 250k at ppr 2.
- run.sh: ~24 s wall (4 cores), limit 120 s.

## 5. Tests (tests/host/rpm)
- New `policy_tests.cpp` (event-driven harness `edges.h`: explicit pin edges -> CHANGE ISR model with latency/service time
  and IRQ masking -> loop with optional jitter): P01a-f (fx S1-S6), P02a-c (discriminator 1-3), P03a-c (v1/v1b/v13),
  P02d (SPORADIC boundary: mid-period extra pulse on 1/3 of the revolutions AMBIG, on 1/6 VALID), P04a-g (tones, rest
  check, reboot at speed, spool/coast-down, implausible re-lock, implausible 2x up-step), P05/P05b/P05c (duty ramps,
  steady duty, low end), P06a-c (random/periodic loss, re-lock), P07a/b (noisy loss -> E07, fast E07, cable break, ONE
  missed evaluation by masking or by a 40 ms pulse hole -> no E07), P08a-h (fuel gating of all E06 paths and of the
  ambiguous candidate, arming at 0.86/0.80 x and on 2x of a half-rate train, 7-of-8 acquisition, 70/86 % tracking + 6T
  gaps, sudden stop/STALE cap, interrupted qualification, E06 window count held across one non-VALID evaluation,
  reset() = power-up state), P09a/b (storm guard), P10 (11 millis and 5 micros wrap offsets inside every timer:
  identical timeline), P11 INFO (dominant tone in a run). P02b covers duty 12/30/50/88 %.
- Changed existing tests (and why):
  - rpm_tests V3 (weakcrank): "wrong VALID" now means not within 15 % of the truth at ANY lag 0..250 ms. The old header
    never acquired on that noisy signal (so V3 passed without a VALID row); the new one does, and an 8-period value held
    100 ms lags a 150 %/s crank ramp. The old header shows the same 11 lagging rows on a CLEAN 0 -> 5k/1 s ramp, so this
    is the normal measurement lag, not an error (hazard H8).
  - rpm_tests K02/K02b: INFO -> PASS/FAIL (2.7 kHz tone at rest with the pump on: VALID but untrusted, no rotation, no
    CLEAN, no qualification, W07 >= 2, W08 >= 5 s apart, E06 at ppr 1 only).
  - sim.h: update() cost measured in thread CPU time (A02 failed under host load with wall-clock time; the bound is
    unchanged); IRQ hook probe; Ctl.drive and update(..., fuel, starterField || drive).
  - run.sh builds/runs policy_tests too (optional thread count) and mentions mutate.sh; same conventions (temp dir,
    table, non-zero exit).

## 6. Mutation results (tests/host/rpm/mutate.sh [ids], not run by run.sh; ~15 min on 4 cores)
Final run (`SCR/fix/build/f3a/mut_all2.txt`, exit 0): 57 mutants, 56 killed, 1 accepted survivor, 0 invalid.
Reviewers' survivors: F3, W2, F4, G1, G3, G4, Q2, S2, T3, T4, T5, T6, X3 (reviewer) and V_Q1, V_D3, V_D4, V_G2, V_G3,
V_G4, V_T2 (verifier) are all KILLED now; V_S1 (verifier) is the one accepted survivor.

First full run on the same header (`mut_all.txt`): 44 killed, 10 survived, 3 invalid. Handled as follows:
- F3, N29 were equivalent as written (update() also gates the fast-path train rebuild on fuel; for an untrusted VALID the
  candidate branch gave the same value): mutants corrected to remove every gate / to really skip untrusted VALIDs -> killed
  by P08a / K02, P04b, P08a and others.
- T4 (E07 loss timer, millis wrap): P10 had no wrap >= 2 evaluations after the loss run started -> offset 8.7 s added.
- N12 (fast E07 on ONE evaluation): P07b's masked case stops the edge count, so the fast rule never ran -> new case: a
  40 ms pulse hole across one evaluation while edges continue (exactly 1 non-VALID evaluation, no E07).
- N18 (E06 window count hold) -> P08g; N22 (implausible 2x up-step) -> P04g; N27 (fast path x2) -> P08b half-rate case;
  N35 (SPORADIC bound) -> P02d; X3 (reset keeps latches, benign) -> P08h; N25 (caps of the relative floor) -> P02b with
  duty 12/88 % bounces.
- N07, N25, N36 did not build (-Werror) -> mutants corrected.
- V_S1 accepted: re-acquisition from STALE with the tracking rule instead of the anchored/strict rule only matters during
  the <= 300 ms STALE hold, and any value it produces still passes the 0.5x/2x step check, the plausibility/trust rules and
  E06 on the higher candidate; no policy item distinguishes the two (it re-acquires a few evaluations sooner).

```
ID     RESULT    MUTANT                                                         FAILING CHECKS
F3     KILLED    fast path not gated by fuelOn (all gates)                      P08a
W2     KILLED    window path not gated by fuelOn (both gates)                   P04a P08a P08g
F4     KILLED    fast-path arming at 97 % instead of 85 %                       P08b P10
G1     KILLED    acquisition accepts 7 of 8 singles                             P05b P06a P08c P08d V2
G3     KILLED    tracking accepts 60 % explained                                P08d
G4     KILLED    tracking without the freshness check                           P07b P08e P08g
Q2     KILLED    qualification run never reset                                  P08f
S2     KILLED    STALE value not capped by 60e6/(age*ppr)                       P08e
T3     KILLED    W07 gap timer not wrap-safe                                    P10
T4     KILLED    E07 loss timer not wrap-safe                                   P10
T5     KILLED    qualification timer not wrap-safe                              P10
T6     KILLED    ISR run-length compare not wrap-safe                           P10
X3     KILLED    reset() keeps the trip latches                                 P08h
V_Q1   KILLED    E07 ignores LOST_NOISY                                         P06b P06c P07a
V_D3   KILLED    relative floor removed (train b = train a)                     P01d P02b P02d P03a
V_D4   KILLED    relative floor = interval/10                                   P01d P02b P03a
V_G2   KILLED    tracking freshness 6 periods                                   P08e P08g
V_G3   KILLED    intervals explained up to k = 8                                P08d
V_G4   KILLED    lower median                                                   P03c
V_S1   ACCEPTED  STALE re-acquires with the tracking rule                       only inside the <= 300 ms STALE hold; the value still passes the step, plausibility and trust checks
V_T2   KILLED    fuel-on 3 s timer not wrap-safe                                P10
N01    KILLED    trust ceiling 250k instead of 25k                              P04a P04b P04d P04f P06c P10 K02 K02b
N02    KILLED    rest check never untrusts                                      P04c P10
N03    KILLED    untrusted VALID qualifies the engine                           P04b P04d P04f K02 K02b
N04    KILLED    W08 every 5 s also with fuel off                               P04a P04d
N05    KILLED    unclear train classed CHATTER instead of AMBIG                 P01a P02a P02c P02d P03a P03b P03c
N06    KILLED    ppr-1 'near' chatter rule also at ppr 2                        P02a
N07    KILLED    mid-period extra pulses not excluded from CHATTER              P02a P02c P03c
N08    KILLED    down-step (0.4..0.625 x) not flagged                           P03a P03c P06b P06c P08b
N09    KILLED    E06 not on the higher candidate                                P01a P03a P03b P03c P04g P06b P08a P08b
N10    KILLED    no x2 after a halving                                          P03a P03c P06b P08b A02
N11    KILLED    fast E07 rule disabled                                         P05 P07b
N12    KILLED    fast E07 on a single evaluation                                P07b
N13    KILLED    fast E07 from 30 % of the limit                                P06a P06b P06c P07a
N14    KILLED    storm guard disabled                                           P09a
N15    KILLED    storm guard at 20k edges/s                                     P09b
N16    KILLED    interrupt never re-enabled after a storm                       P09a
N17    KILLED    no neutral hold for the qualification run                      P08f
N18    KILLED    no neutral hold for the E06 window count                       P08g
N19    KILLED    DUTY rule disabled                                             P05 P05b P05c
N20    KILLED    re-lock disabled                                               P04c P04e P04g P05 P06a P06b P06c P07a P07b P08f P08g P08h P10 A04a A06a A06d A06f A06g
N21    KILLED    trust kept without the plausibility check                      P04f
N22    KILLED    implausible ~2x up-step accepted                               P04g
N23    KILLED    ambiguous evaluations never extend the step reference          P03a P03c P06b
N24    KILLED    ppr-1 width alternation ignored                                P01e P02c P03c
N25    KILLED    relative floor not capped by the run lengths                   P02b
N26    KILLED    relative floor from the median instead of the 80th percentile  P02b
N27    KILLED    fast path ignores the x2 multiplier                            P08b
N28    KILLED    ISR records runs below the configured floor                    P07b R09
N29    KILLED    E06 ignores untrusted VALID                                    P01b P03a P03b P03c P04b P08a P08b P10 A01b A03 A08b K02
N30    KILLED    rotation proof ignores trust                                   P04a P04b P04c P04d K02 K02b
N31    KILLED    W07 suppressed by an untrusted VALID                           P04b P04d K02 K02b
N32    KILLED    RNOISE CLEAN/WARN for an untrusted VALID                       P04a P04d K02 K02b
N33    KILLED    RNOISE not AMBIG for an ambiguous train                        P02c
N34    KILLED    STALE held 3 s                                                 P06c P07a P07b P08e P10 R05 A04a A04c A05 A06a A06f A06g
N35    KILLED    SPORADIC up to 1/2 of the intervals                            P02d
N36    KILLED    re-lock needs no singles                                       P06b P06c

57 mutants: 56 killed, 0 survived, 1 accepted survivors, 0 invalid
```

## 7. DEVIATIONS
- D1 Architecture: the ring stores RUNS (start, 14-bit length, level, pulse flag) instead of edges. Same information for
  the re-debounce (each run >= the configured floor is one record; shorter runs are merged in the ISR exactly as before),
  cheaper ISR (68 vs 76 instructions), less loop work. 256 records = 64 pulses even at 4 runs per pulse (2x chatter),
  more than NMAX 48 intervals.
- D2 P1 requirement (2) holds for ppr 1 (all edges) and for the ppr-2 RISING edge. Bounces at the ppr-2 FALLING edge when
  that edge lies inside 30..70 % of the half period are AMBIG (75 of 80 cases, printed by P02b): they are the same shape as
  a narrow pulse B at 40..60 %, and requirement (1) (never call such a B pulse chatter) must win. Consequence: ppr 2 with
  falling-edge chatter near mid-period -> no VALID (E06 on the higher candidate, W07; E07 if it starts on a qualified
  engine). Owner action: comparator hysteresis, or the other edge setting.
- D3 At ppr 1 an extra structure within 12 % T of an edge is chatter even inside 30..70 % (bounce at a ~50 % falling
  edge). Train (b) cannot under-read at ppr 1, so this cannot hide speed; a narrow ppr-1 hump is still AMBIG through the
  phase rule or the width alternation (P02c).
- D4 Tracking window 6 periods (100..400 ms) instead of 4: with 4 periods a 1500 RPM stop skipped STALE (pre-existing).
  Changes behaviour only below ~3600 RPM (ppr 1).
- D5 Acquisition window 500 ms instead of 400 ms: 1150 RPM ppr 1 at 90 % duty never acquired (pre-existing; a pulse is
  recorded when it ends). Changes behaviour only below ~1360 RPM (ppr 1).
- D6 Anchored fit freshness = 3 periods (same as STALE), so a stop is not extended as VALID.
- D7 The 0.40..0.625 x down-step is AMBIG whatever its plausibility (a halving within 2 s is only seen across a dropout;
  E06 then uses 2x = fail-safe). An implausibly fast 1.6..2.5 x rise (> 20,000 RPM/s) is AMBIG as an extra pulse.
- D8 RNOISE precedence: AMBIG > NO_SIGNAL > NOISY > UNTRUSTED > CLEAN/WARN.
- D9 ISR members are no longer `volatile` (with volatile the new ISR's worst path was 89 instructions, above the old 76;
  without it 68). Correct
  because the loop touches them only inside RPMV2_ENTER/EXIT_CRITICAL(), which must be compiler barriers
  (portENTER_CRITICAL is a call), and the ISR holds the same lock (now MANDATORY, recipe step 1). TSan test unchanged.
- D10 The policy's "noisy-crank" lag: a VALID value may lag a steep crank ramp by up to ~250 ms (same as on a clean ramp
  with the old header), V3 adjusted accordingly (section 5).

## 8. Accepted hazards (for the documentation)
- H1 An AMBIG train whose higher candidate is a 2x over-read (ppr 1 with a second pulse per revolution) trips E06 at
  about HALF the limit (v13 ppr 1 a2 >= 0.56: E06 at a true ~78k with limit 152k; fx S5 a2 0.55 at 42k and v13 ppr 1 a2
  0.56/0.60 read correctly before and are AMBIG now). For unequal ppr-2 pulses and a lost every-2nd pulse the higher
  candidate is the true speed (E06 at the limit). No RPM is displayed while AMBIG. Hardware fix: one clean pulse per
  revolution.
- H2 After a reboot at speed the episode is untrusted for the rest of the run: E07 unarmed (no qualification), W07 every
  5 s, W08 every 5 s with fuel, A5 needs the starter. If in addition the pulses vanish near the limit (narrow run below the
  floor), neither E06 nor E07 cuts fuel (v2c duty 0.05 after a start at speed).
- H3 A tone below 25,000 RPM is trusted while fuel or the starter is on; at rest the rest check untrusts it within ~2-4 s.
- H4 A windmilling rotor that holds >= 95 % of its speed for 2 s with fuel and starter off becomes untrusted (W08 per
  30 s; A5 then needs the starter).
- H5 A tone that dominates the comparator during a run hides an over-speed (P11 INFO, v3b amp >= 1.5); hardware fix.
- H6 Pulses that vanish just below 0.85 x limit (clamped 97 us at 22 % duty, limit 160k) are cut by the 1.5 s E07 rule
  (true ~185k at 25k RPM/s), not by the fast rule.
- H7 A persistent half-rate train stays AMBIG while the train continues (E06 on 2x); after > 2 s without any edges it is
  indistinguishable from half speed and is acquired as a new episode (untrusted above 25k).
- H8 A VALID value may lag a steep crank ramp by up to ~250 ms.
- H9 ppr 2 with falling-edge chatter near mid-period: AMBIG (D2).
- H10 A storm window masks the RPM interrupt for up to 100 ms (LOST_NOISY); on a qualified engine with last VALID >= 0.85
  x limit two storm windows trip E07 (fail-safe).
- H11 Resources: +3.7 KB DRAM, ~1.3 KB loop stack, a loop critical section of up to ~11 us (estimate).
- H12 Only the half-rate case is detected (step check 0.40..0.625 x). A train that loses 2 of every 3 pulses is a valid
  single-period train at 1/3 speed and is acquired as a new (untrusted above 25k) episode, as with the old header.

## 9. UPDATED INTEGRATION RECIPE for ECU_ManualV1.ino (replaces P1.md "INTEGRATION RECIPE" and "CONSTRAINTS")

### 9.1 Includes, hooks, ISR (top of the .ino, after the existing includes)
```cpp
#include "esp_timer.h"
#include "soc/gpio_reg.h"
#include "driver/gpio.h"
static portMUX_TYPE rpmMux = portMUX_INITIALIZER_UNLOCKED;
#define RPMV2_ENTER_CRITICAL() portENTER_CRITICAL(&rpmMux)          // must be a compiler barrier (it is)
#define RPMV2_EXIT_CRITICAL()  portEXIT_CRITICAL(&rpmMux)
#define RPMV2_IRQ_DISABLE()    gpio_intr_disable((gpio_num_t)PIN_RPM) // storm guard (loop task only)
#define RPMV2_IRQ_ENABLE()     gpio_intr_enable((gpio_num_t)PIN_RPM)
#include "RpmV2.h"
static RpmV2 rpmV2;
static_assert(PIN_RPM >= 32 && PIN_RPM <= 39, "rpmIsr reads GPIO_IN1_REG");
void IRAM_ATTR rpmIsr() {
  const bool level = (REG_READ(GPIO_IN1_REG) >> (PIN_RPM - 32)) & 1u;   // GPIO33 = bit 1
  const uint32_t t = (uint32_t)esp_timer_get_time();                       // same clock as micros()
  portENTER_CRITICAL_ISR(&rpmMux);                                         // MANDATORY (members are not volatile)
  rpmV2.onEdge(level, t);
  portEXIT_CRITICAL_ISR(&rpmMux);
}
```
(Equivalent IRQ hooks: Arduino `disableInterrupt(PIN_RPM)` / `enableInterrupt(PIN_RPM)`, the same IDF calls. Verified in
the probe build: rpmIsr in IRAM, only IRAM callees, object in DRAM.)

### 9.2 setup() and configuration
- Keep `pinMode(PIN_RPM, INPUT)`. After the config is loaded:
  `rpmV2.configure(ppr, rpmMinPulseUs, maxRpmLimit, rpmEdgeMode == RISING);` (rpmEdgeMode holds RISING/FALLING; the bool
  is "active level HIGH"). If `rpmV2.minPulseClamped()`: print `RPM FILTER: requested <requestedMinPulseUs()> us clamped
  to <minPulseUs()> us (limit/ppr)`.
- Then `attachInterrupt(digitalPinToInterrupt(PIN_RPM), rpmIsr, CHANGE);` - ALWAYS CHANGE (replaces
  `attachInterrupt(..., rpmISR, rpmEdgeMode)`); the edge setting is handled by configure().
- `set ppr|rpmfilter|rpmedge` (refused while ENGINE_LIVE): store, then configure(...) again; a ppr/edge change resets the
  measurement and the module latches (engine at rest by rule). `set maxrpm` (allowed live): configure(...) with the new
  limit: no reset, VALID kept, clamp recomputed. The module clamps the request to 20..250 us (requestedMinPulseUs())
  and then to the limit/ppr rule (minPulseUs()); accept `set rpmfilter` 20..250 and clamp a stored value outside it (old
  default 450) on load, as in P1.md. CONFIG_DATA shows minPulseUs() either way.

### 9.3 loop() - every pass (at least every 10 ms), loop task only
```cpp
rpmV2.update(millis(), micros(), tripFuelOn(), startUs > ESC_SAFE_US);
```
- fuel input (A12): `tripFuelOn()` = `fuelOn() && !escCalActive` (E06 both paths, E07, W07, W08, rest check treat ESC
  calibration as fuel off). E02 keeps fuelOn().
- drive input: `startUs > ESC_SAFE_US` = the starter ESC output drives the shaft (rest check off while it does). Not the
  glow plug, not the target value.
- Trip consumption right after update(): edge-detect the module latches; the first trip wins, later ones are logged once:
```cpp
static bool rpmE06Was = false, rpmE07Was = false;
const bool e06 = rpmV2.overspeedTrip(), e07 = rpmV2.rpmLostTrip();
if (e06 && !rpmE06Was) {
  char d[40]; snprintf(d, sizeof d, "RPM=%ld|LIMIT=%ld", (long)rpmV2.tripRpm(), (long)rpmV2.maxRpm());
  if (!tripCode) tripEngine(6, d);      // ERR:E06|RPM=<n>|LIMIT=<n>, full side effects, TRIP=E06
  else logTrip2(6, d);                  // console EV:TRIP2|E06 + SD EVENT row; no side effects, TRIP= unchanged
}
if (e07 && !rpmE07Was) {
  char d[40]; snprintf(d, sizeof d, "RPM_LOST|LAST=%ld", (long)rpmV2.lastValidRpm());
  if (!tripCode) tripEngine(7, d);      // ERR:E07|RPM_LOST|LAST=<n>
  else logTrip2(7, d);                  // EV:TRIP2|E07 + SD EVENT row
}
rpmE06Was = e06; rpmE07Was = e07;
```
  (`logTrip2` = the firmware's shared "second trip" logger for every code, A11(g): once per code per latch episode. The
  latches stay set until clearTrips(), so the edge detector fires once per episode. Never call tripEngine() twice.)
- Warnings: `if (rpmV2.takeW07()) EV:W07|RPM_UNVERIFIED` (<= 1 per 5 s; fuel on > 3 s, no TRUSTED VALID, not qualified;
  an UNTRUSTED or AMBIG signal does not suppress it). `if (rpmV2.takeW08()) EV:W08|RPM_UNTRUSTED|RPM=<(long)w08Rpm()>`
  (VALID but untrusted; <= 1 per 5 s with fuel, 1 per 30 s without; also an SD EVENT row if events are logged).
- ACK (allowed only when the engine is not live): `rpmV2.clearTrips();` together with clearing tripCode.
- Never call reset() or a ppr/edge configure() while fuel is on (they clear the measurement AND the trip latches).

### 9.4 Telemetry, SD, CONFIG_DATA, A5
- WEB_DATA: `RPM=(long)rpm()`, `FRPM=(long)rpmSmoothed()`, `RRPM=(long)rpmRaw()`, `SIG=sigName()` (OK|STALE|LOST|NONE),
  `RNOISE=noiseName()` (CLEAN|WARN|NOISY|NO_SIGNAL|AMBIG|UNTRUSTED). AMBIG = SIG LOST, RPM 0 (ambiguous train, see H1);
  UNTRUSTED = SIG OK, value shown, no rotation proof. Optional RQ=quality(), REDGE=edgesPerSec().
- SD CSV (`...,rpm,fRpm,rRpm,...,sig,trip`): rpm and fRpm EMPTY unless `state() == RpmV2::VALID || state() ==
  RpmV2::STALE`; rRpm = (long)rpmRaw() (raw edge rate, always); sig = sigName().
- CONFIG_DATA: `PPR=ppr()`, `RPM_FILTER=minPulseUs()` (the EFFECTIVE, clamped value), `RPM_EDGE=` from rpmEdgeMode
  (= risingEdge() ? "RISING" : "FALLING").
- A5 "rotation" (start interlock): `startUs > ESC_SAFE_US || rpmV2.rotationProven()` (rotationProven = VALID AND TRUSTED
  AND rpm > 1000). Never `state() == VALID` alone.

### 9.5 Commands / diagnostics
- `rpmdetail`: state()/sigName(), noiseName(), shapeName() (NONE|SAME|SPORADIC|CHATTER|DUTY|AMBIG|STEP|STORM), rpm(),
  rpmSmoothed(), rpmRaw(), rpmCfgFloor() (train a), rpmRelFloor() (train b), e06Rpm(), fastRpm(), trusted(), ambiguous(),
  rotationProven(), quality(), edgesPerSec(), pulsesPerSec(), shortRunsPerSec(), medianPeriodUs(), floorUs() (relative
  floor), minPulseUs()/requestedMinPulseUs()/minPulseClamped(), ppr(), risingEdge(), edgeCount()/pulseCount()/
  shortRunCount(), stormCount(), irqMasked(), engineQualified(), lastValidRpm(), w07Active().
  `rpmdetail on` -> resetStats() + periodic print. `rpmreset` -> resetStats() (never reset()).
- `set rpmcal on|off` -> `RPM CAL: no-op (RPM v2)`; rpmlearn* removed; delete the old rpmISR/rpmData pipeline.

### 9.6 Public API (every change vs P1.md)
- Changed: `update(nowMs, nowUs, fuelOn, driveOn = false)` - new 4th input (old 3-argument calls compile; the rest check
  then treats the starter as off).
- New hooks: `RPMV2_IRQ_DISABLE()`, `RPMV2_IRQ_ENABLE()` (default no-op). Changed requirement: the ISR critical section is
  mandatory and the critical hooks must be compiler barriers.
- New accessors: `trusted()`, `rotationProven()`, `ambiguous()`, `takeW08()`, `w08Rpm()`, `shape()`, `shapeName()`,
  `rpmCfgFloor()`, `rpmRelFloor()`, `e06Rpm()`, `stormCount()`, `irqMasked()`. New enum `RpmV2::Shape`.
- Changed meaning: `noiseName()` adds AMBIG/UNTRUSTED; `engineQualified()` needs a TRUSTED VALID; `floorUs()` = the
  relative floor of train (b) (the ISR floor is always minPulseUs()); `rpmLostTrip()` adds the fast rule; `overspeedTrip()`
  adds the higher-candidate evaluation; `tripRpm()` may be a candidate value.
- Unchanged: configure(), reset(), resetStats(), onEdge(), state(), sigName(), rpm(), rpmSmoothed(), rpmRaw(), quality(),
  rate/count accessors, minPulseUs()/requestedMinPulseUs()/minPulseClamped(), ppr(), maxRpm(), risingEdge(), fastRpm(),
  lastValidRpm(), w07Active(), takeW07(), clearTrips().

### 9.7 Constraints the integrator must not violate
- onEdge() ONLY from the CHANGE ISR, inside portENTER_CRITICAL_ISR/portEXIT_CRITICAL_ISR on the SAME portMUX as the
  RPMV2_ENTER/EXIT_CRITICAL() hooks; define all four hooks BEFORE `#include "RpmV2.h"`.
- No digitalRead(), micros(), millis(), Serial or other non-IRAM call in the ISR; level from REG_READ(GPIO_IN1_REG), time
  from esp_timer_get_time(). Attach with CHANGE, never RISING/FALLING. Do not install the GPIO ISR service with
  ESP_INTR_FLAG_IRAM while using Arduino attachInterrupt. Keep PIN_RPM in 32..39 (else GPIO_IN_REG bit PIN_RPM).
- update() at least every 10 ms from the loop task; every other method (configure, reset, resetStats, accessors,
  takeW07/takeW08, clearTrips) only from the loop task. The IRQ hooks are called from update()/reset() only.
- Never substitute a model, a ceiling or an old value for rpm(); RPM= is 0 when not VALID/STALE and SIG/RNOISE say why.
- No NVS/flash writes while the engine is live (interrupts are deferred during flash writes).
- Do not change the clamp rule, the 300 ms STALE hold, the 85 % arming, the trust/rest parameters or the E07 rules in
  the .ino; run tests/host/rpm/run.sh after any change to RpmV2.h (mutate.sh for a deeper check).
- Documentation (P1.md OPEN 1/4 corrected): ppr 1 is NOT fail-safe against a tone below the limit (it is shown as
  UNTRUSTED now); duty must keep both runs above the effective floor at 1.15 x limit; ppr guidance as in P7.
