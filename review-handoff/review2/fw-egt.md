# fw-egt adversarial review (final round) - EGT chain (EgtGuard.h + .ino integration)

Work dir: SCR/fix/review2/work/fw-egt/

## Planned checks
1. Read SPEC 2.3 + A12/A13, curated-mod-egt.md (D1..D7, mod-egt-1..9), F2.md notes, EgtGuard.h, .ino integration.
2. Run tests/host/egt (baseline) - done: 28 tests, 0 failed, 0.2 s.
3. Curated-item table: verdict per mod-egt-1..9 and D1..D7 with proof (re-run reviewer experiments on the final header /
   own experiments / code reading).
4. Adversarial frame sequences through the final module:
   a) hide a real over-temperature (periodic H/L patterns, restart path, CJ re-baseline, sparse frames, projection);
   b) false trip from wrong-but-plausible frames;
   c) egt.ok true on stale data (age of displayed value, integration timestamps, loop stalls);
   d) EGT invalid latched forever (CJ reference, TC-step rule, candidate logic).
5. Integration (.ino): read timing / pin setup, 120 ms cadence, boot before first valid frame, telemetry when invalid,
   fuel refusals, purge decision, E02/E03 report content, A12 helper.
6. Own replay of LogFileFromSD through the final module (independent script) vs F2/P2 claims.
7. Mutation check of the unit tests (scratch copy of the header).

## Results
(filled below as the checks run)

### Baseline
- `bash tests/host/egt/run.sh` -> 28 tests, 0 failed, 0.2 s (deterministic: seeded LCGs; clock() only for the printout).
- Sim (own build of tests/host/sim into work/fw-egt/harness): egt_boot, egt_frames, egt_e02_ramp, egt_e02_alternating,
  egt_glitch, egt_e03, egt_refusals, egt_estop_purge, egt_pegt_100, safety_purge, safety_e02_latch: all PASS.
- Reviewer/F2 experiments rebuilt against a copy of the final header (work/fw-egt/exp/r_*.out): exp_e03flicker,
  exp_hide2, exp_restart_glitch, exp_sparse, exp_slip2 -> byte-identical to F2's *_cur.out (claims reproduce).

### Curated-item table (curated-mod-egt.md)
| id | verdict | proof |
|---|---|---|
| mod-egt-1 flapping defeats E03 | PARTLY | reviewer pattern (2 good + N-2 faults) now E03 in all cases (r_exp_e03flicker.out identical to F2). Residual: fault bursts of 4-5 reads + good groups that contain one >100 C glitch never yield a CONFIRMED sample, with <= 50 % bad reads -> no E02, no E03 while a valid EGT > 800 C is displayed -> fw-egt-1 |
| mod-egt-2 alternating low reads | FIXED | EgtGuard.h:111-114 (3-bit vote, current sample over, n>=2); r_exp_hide2.out abs-only +600..+720 ms; exp_pat: every pattern with H share >= 0.5 and no faults trips (worst +623 ms) |
| mod-egt-3 restart frame unfiltered | FIXED | EgtGuard.h:159-174 (provisional, not pushed into history, gradOk_=false); r_exp_restart_glitch.out: no false E02 < 100 C for the 1-read-after-gap columns; "2 reads, no gap" column = known median-of-3 OPEN |
| mod-egt-4 sparse frames | FIXED | r_exp_sparse.out: 1 good of 3/4/5 -> E03 (24/24), max displayed age 595 ms; gradientCps() NAN when unknown (EgtGuard.h:183), PEGT = EGT (ino:1758-1760) |
| mod-egt-5 egtReadRaw untested / survivors | FIXED (readraw) | test_readraw.cpp; F2 mutate2.out 55/55 incl. M26-M29. Test coverage of the NEW logic is incomplete -> D7 PARTLY / fw-egt-4 |
| mod-egt-6 CJ blind at cold ambient | PARTLY | no-gap case fixed (EgtGuard.h:222-225); after a > 600 ms gap the TC-step rule is off (`!gapSeen_`) and at |CJ| <= 2 C two consecutive slipped words pass and give a FALSE E02 (or hide 2 samples) -> fw-egt-2 |
| mod-egt-7 E03 aborts esccal | FIXED | ino:606 `e03(millis(), tripFuelOn())`; tripFuelOn = fuelOn && !escCalActive; sim egt_e03 / cmd_esccal PASS |
| mod-egt-8 E02 report shows old sample | FIXED | ino:597-602 egtRefresh() before tripEngine; sim r_cold_cj_slip prints `EV:A03|EGT=900.0` + `ERR:E02|PEGT=900.0|EGT=900.0` (same sample) |
| mod-egt-9 IRAM_ATTR fallback | FIXED | `grep IRAM_ATTR EgtGuard.h` -> nothing |
| D1 one helper for esccal | FIXED | tripFuelOn() in E03 (ino:606) and rpmService (ino:569: E06/E07/W07/W08); E02 keeps fuelOn() (ino:597) |
| D2 flapping rule | PARTLY | rule = >= 13 bad READS of 24 (EgtGuard.h:124-130,148,185-191) + continuous 1000 ms; replay 0 false; but A13(a) "EGT invalid more than about half of the time over ~3 s" is not met: pattern FFFFFHLHLHH keeps the EGT invalid 55-58 % of the time for 20 s with 0 trips -> fw-egt-1 |
| D3 2-of-3 | FIXED | see mod-egt-2; own replay 0 E02 |
| D4 restart/staleness | FIXED | ok() = newest sample < 600 ms (EgtGuard.h:180); provisional; gradientKnown(); worst displayed age stated (< 1800 ms) |
| D5 CJ + IRAM | PARTLY | IRAM fixed; CJ see mod-egt-6 / fw-egt-2 |
| D6 trip report sample | FIXED | see mod-egt-8 |
| D7 fail-able tests, survivors | PARTLY | own 30 extra mutants: 19 killed, 11 survive (4 equivalent) -> fw-egt-4 |

### Adversarial frame sequences (module, work/fw-egt/exp)
- exp_pat (all periodic patterns over {H true, L = true-400 C, F OPEN} up to length 9, 4 phases/timings each, ramp
  600->1000 C): every pattern with H share >= 0.5 of all reads trips; worst E02 +623 ms (no faults). Patterns that never
  trip: e.g. FFHLHHFF (bad 0.50, 3 of 4 good frames correct) -> fw-egt-1. HF / HFI alphabets (faults only): all trip.
- exp_rand (Gilbert-Elliott bursts B 3..8, p 0.35..0.55, glitch prob 0..0.15): never "no trip"; worst +1.6 s after the
  crossing; faults starting 0.5-1 s before the crossing: worst +1.85 s (exp_rand2.out) - E02 blind (provisional samples),
  E03 needs 13 bad reads. Within the D2 design; the "before 800 C" result in F2 holds only when the flapping began early.
- exp_lock (300,000 random corrupted prefixes, then clean frames): never latched invalid; time to valid+correct
  <= 480 ms in 99.98 %, worst 750 ms (cold CJ, 282 C/s ramp); worst wrong-but-valid 491 ms (cold CJ). (d): no lock-out.
- exp_false (G / X = T+200 / F): false E02 needs 2 of 3 good frames high (known median-of-3 limit, OPEN in F2) or
  >= 75 % faults (E02 races E03, both cut fuel). Nothing new.
- exp_cjgap: CJ 0.25..2 C, 6 OPEN reads (gap), 2 slipped words, then clean: false E02 at true 300..600 C -> fw-egt-2.
- Own replay (myreplay.cpp, independent loader, 3 fault models x 3 seeds, 120-130 ms reads, 5 ms loop): 0 E02,
  0 false E03, legit E03 ECU019 @1679709 / @1828699 (F2: @1679789 / @1828779), max PEGT with fuel 593-598 C
  (F2 630.1 / reviewer 645.3: different interpolation/noise), max bad reads per 24 outside the legit events 10
  (ECU003@339491 = valve test with no TC, fuel < 1 s; F2 counted only windows that hold a good read).

### Whole-firmware sim (copy: work/fw-egt/tree/tests/host/sim/scenarios_review.inc, binary work/fw-egt/harness_r)
- r_hidden_overtemp: 20 s fuel on, true 1000 C, pattern FFFFFHLHLHH: 18/40 WEB_DATA valid, 17 show > 800 C (max 1032),
  0 ERR:E0x, pump 1300 us, valve1 on.
- r_cold_cj_slip: CJ 0.5 C, true 450 C, 6 OPEN + 2 words <<1: `EV:A03|EGT=900.0`, `ERR:E02|PEGT=900.0|EGT=900.0`.
- r_unplugged_estop: TC unplugged from boot, nothing ever on, short button press: starter pad 1300 us, purge 60.1 s.

### Mutation check (work/fw-egt/mut/mut.py, 30 mutants not in F2's list)
killed 19/30. Survivors: N2 tcBad after a gap, N3 re-baseline keeps old lastTc_, N4 candidates agree on CJ only,
N5 gapSeen_ never set, N10 INVALID keeps old fault text, N12 span check removed (equiv.), N20 E03 window counts FAULT
only, N21 continuous rule uses hasSample_ (equiv.), N28 rejected frames refresh lastGoodMs_, N29 hist not aged (equiv.),
N30 gradient window 1 s -> 2 s.

### Fix candidate for fw-egt-1 (tested): count every good frame that does not yield a CONFIRMED sample (restart
first frame, disagreeing frame, provisional frame) as a bad read in the E03 window (EgtGuard.fix1.h, 2 lines).
Result: FFFFHLHH / FFFFHLHLHH / FFFFFHLHLHH / FFFFHLHLHLHH 0 no-trip runs (was 26/48, 35/60, 57/66, 27/72); exp_pat
len<=9: no pattern without a trip; own replay unchanged (0 E02, 2 legit E03); unit tests: only the flapping test changes
(its reference model and the exact-alternation case start with fuel on before priming: 2 extra bad reads at power-up).

## Findings

### fw-egt-1 (medium, confidence high for the mechanism / low for field likelihood) - over-temperature hidden while a valid EGT > 800 C is displayed: unconfirmed restart samples + bad-READ window
EgtGuard.h:154-174 (restart: first good frame after a > 600 ms gap is stored, a frame > 100 C off restarts the pairing,
the provisional sample "cannot complete a trip"), :114 (`confirmed &&`), :148/:185-191/:128 (E03 window counts only
FAULT/INVALID reads, >= 13 of 24). A periodic loose-connector pattern of 4-5 OPEN reads (gap > 600 ms with the real
120-130 ms read period) followed by good frames H L H (L > 100 C off) H H never produces a confirmed sample: every cycle
ends in one provisional sample (displayed, valid, "over"), so E02 can never complete; bad reads are 40-50 % (< 13/24),
and the longest invalid stretch is 400-800 ms (< 1000 ms), so E03 never fires either.
- Module: `exp/exp_one FFFFFHLHLHH 400` -> no trip in 57 of 66 runs (incl. exact 120 ms timing), EGT shown valid 45 %
  of the time with values up to 1000 C, longest invalid 720-798 ms, max bad reads 12/24. FFFFHLHH: 26/48, FFFFHLHLHH 35/60.
- Whole firmware (sim copy, `harness_r r_hidden_overtemp`): 20 s with valve1 on + pump 1300 us, true EGT 1000 C:
  17 of 40 WEB_DATA lines show EGT > 800 C (max 1032.0), 0 ERR:E0x, fuel still on.
- A13(a) violated: the EGT is invalid 55-58 % of the time over every 3 s span (FFFFFHLHLHH) and E03 does not trip; the
  header claim "Exact alternation (12 of 24) does not trip: E02 still works on the good half" is false for grouped faults.
- Not produced by random bursty faults (exp_rand: worst +1.85 s); requires the periodic structure -> low likelihood, but
  the failure is silent and the operator sees a "valid" over-limit EGT without a fuel cut.
Fix (tested, EgtGuard.fix1.h): count each good frame that does not yield a CONFIRMED sample as a bad read in the E03
window -> all such patterns trip (exp_pat len <= 9: none untripped), replay unchanged (0 E02, 2 legit E03); adapt the
flapping unit test (power-up with fuel on adds 2 bad reads). Alternative: let a provisional "over" sample complete E02
when the previous vote also came from a provisional/confirmed over sample less than ~1.5 s old.

### fw-egt-2 (low, confidence high) - cold-junction blind zone reopened after a gap: two clock-slipped words after a fault burst give a false E02 at |CJ| <= 2 C
EgtGuard.h:225 `tcBad = fabsf(ref) < 3.0f && haveGood_ && !gapSeen_ && ...` - the TC-step check is off for the first
frame after a > 600 ms gap; the CJ tolerance 0.5 + 0.25|ref| (:222) lets a <<1 word pass for |CJ| <= 0.5 C and a >>1
word for |CJ| <= 2 C. Two such words after a burst form the restart pair (provisional, "over"), the next real frames are
rejected as R_TC_STEP against the slipped lastTc_ and re-baseline on the 3rd, whose median is still the slipped value ->
confirmed over -> E02. `exp/exp_cjgap`: CJ 0.25/0.5 C <<1 at true 450/600 C -> shown 900/1200, E02; CJ <= 2 C >>1 at true
300..600 -> shown halved, then projection on the step back -> E02. Sim `harness_r r_cold_cj_slip` (CJ 0.5 C, true 450 C,
6 OPEN + 2 slipped words): `EV:A03|EGT=900.0`, `ERR:E02|PEGT=900.0|EGT=900.0` (nuisance shutdown). F2's "residual errors
bounded to +-100 C at CJ -2..3 C" holds only without a preceding gap. Board at 0..2 C is rare (winter, no self-heating).
Fix: in the blind zone keep the TC-step check after a gap against the last good TC with an allowance of ~830 C/s x gap,
or require 3 agreeing frames (and CJ agreement with the pre-gap reference) for a restart when |ref| < 3 C.

### fw-egt-3 (low, confidence high; owner decision for lead question g) - with the thermocouple unplugged/invalid, every E-STOP on a cold engine that never ran spins the starter for 60 s
ECU_ManualV1.ino:1404-1413: purge whenever `!egt.ok` (fail-closed, SPEC 2.2), regardless of whether anything was live
since boot. Sim `harness_r r_unplugged_estop`: TC unplugged from boot, nothing ever on, one short press of the hardware
E-STOP button -> `EV:A03|EGT=ERR`, starter pad 1300 us, purge ends after 60.1 s (COOL_TIMEOUT). Same for `estop` /
`coolstop` and the dashboard E-STOP. The old firmware skipped the purge on an EGT fault (no motion). An E-STOP control
that starts a motor is a hazard on the bench (hands near the intake); only `alloff` / button held 3 s stop it.
Fix/owner option: purge on an invalid EGT only if fuel or igniter was on since boot (or within the last N minutes) or the
last valid EGT was > 80 C; otherwise EV:A04.

### fw-egt-4 (low, confidence high) - unit tests do not pin several new rules (11 of 30 additional mutants survive)
work/fw-egt/mut/mut.py on copies: survivors with a behaviour change: N20 E03 window counts FAULT frames only (every
window test in test_trips.cpp:322-395 uses mkFault; INVALID frames - DO open, 0x0, reserved bits, CJ-jump rejects - are
never tested in the flapping rule), N3 re-baseline keeps the old lastTc_ (cold-CJ step adoption then rejects the
following frames), N2/N5 TC-step rule active after a gap, N4 candidates agree on CJ only, N28 rejected frames refresh
lastGoodMs_ (gap detection lost), N10 INVALID keeps the previous fault text (E03 FAULT= wrong), N30 gradient window 1 s
-> 2 s. (N12/N21/N29 equivalent.) Tests pass while these rules could be broken. Fix: add a flapping case with INVALID
words, a cold-CJ real step followed by continued tracking, a restart in the blind zone, a fault-text check after INVALID,
and a sparse-frame gradient-window case.
