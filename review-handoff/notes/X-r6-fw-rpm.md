# X-r6-fw-rpm (RPM module, round 6: tests and comments only; SPEC A24, order fix/orders/order-r6-fw-rpm.md)
Work dir: fix/work-r6-rpm/ (exp/ = copy of lead_noise/estn.cpp + r5 edges.h/sim.h; RpmV2_bcb1068.h = header at start).
Precondition: `git diff bcb1068 -- RpmV2.h tests/host/rpm` empty at start (tip e9db3b8).
## Progress
- (started) reading order / summary / code.
- estn.cpp (lead) rebuilt against the working-tree header (= bcb1068): reproduced summary sections 1,2,5,7 exactly.
  Lead's "none 20" at 100 % share = runs with no E06 after the crossing AND no early E06; total without E06 after the
  crossing is 23 (3 of them had an early, cleared E06). Same numbers in the new row P18al.
- New rows in policy_tests.cpp (groups noiseThrough, noiseEnded, pairHold; generator distRun() = estn.cpp port, same seeds):
  P18al INFO (a), P18am (b), P18an INFO (c), P18ao PIN (d).
- (b) qualified: on L 100k idle 31/35/40k x 8 offsets (240 runs) "cut <= 1 s after the crossing" holds; on the wider grid
  L 80k/100k x 31/35/40/45k x 32 offsets x 2 rates x 5 shares (2560 runs) it FAILS in 35 runs (shares 20/30 %, both limits,
  both rates, latest 1515 ms). Failing runs have 5..9 VALID evaluations after the noise start (no wrong VALID values):
  intermittent VALID resets the 1.5 s E07 run. -> P18am made INFO on L 80k/100k x 4 speeds x 16 offsets (1280 runs).
- (d) wide check (L 60/100/152k x fr 0.12..0.30 x 64 offsets): only fr 0.12 (7,200 RPM) has VALID rows, 2 at 3 x the true
  speed in the evaluation at the end of the pair (over-read side). fr 0.15..0.30: never VALID; E06 value below the truth
  only in the first evaluation after the pair end (<= 159 ms). Pinned on L 60/100/152k x fr 0.15..0.30 x 8 offsets.
- Side observation (not in scope): VALID values lag during acceleration (0.65 x truth 0.13 s after the start of
  150k RPM/s, 0.85 x at 50k RPM/s) - identical on a clean train, pre-existing measurement lag.
- Pair + loss (estn mode 0, q 1/2/3 s, p 0..40 %): reproduced summary sections 1 and 3 exactly (none 1/8/23 at q 1;
  worst 1256 / 2045 ms). Code path of the state after a pair (trace with estn_tr.cpp, internals via #define private public):
  pairHyp_ 2, span 803 ms >= PAIR_FACT_MS -> release branch blocked; refV_ = pair value (2 x), refValid_ 0; the single
  train is 0.5 x refV_ -> step check 0.40..0.625 -> STEP/AMBIG, mul 2, E06 value 2 x, which renews refV_ at 2 x every
  evaluation. Lasts while each measurement is 0.8..1.25 x the previous. At +50k RPM/s from 12k/15k it leaves the band
  (then 1.6..2.5 x keptV_ = "another occurrence", VALID above 2.5 x kept: lead trace 7.6 s); from >= 17.4k (checked
  17.4k, 20k, 22.8k, 25k, 30k, 4 offsets each) it stays 2 x through the whole acceleration and at 1.1 x L (E06 at about
  half the limit, over-read). Lead's "becomes VALID again when the speed changes" holds only for the fast relative rise.
- Header comment rewritten (pair limit + new protection "Limit:" paragraph). contradicts() comment left unchanged (it
  does not repeat the loss sentence). Stripped header md5 06b8a2c3604b1e16f6f4042ca68d116a = bcb1068.
- policy_tests timing (2 threads, nice 10, machine load ~4): bcb1068 25.1 s wall 101/0/10; now 28.1 s 102/0/13;
  new groups CPU noiseThrough 3.2 s, noiseEnded 2.5 s, pairHold 0.2 s.
- Targeted mutate started (ids in work-r6-rpm/mut_ids.txt, output mutate_targeted.txt).
## Final results (done)
- Targeted mutate (MUTATE_JOBS=2, nice 10), 59 mutants = E07/qualification/loss-time/W07 (Q2 T3 T4 T5 X3 N03 N11 N12 N13
  N17 N21 N31 Y07 Y08 Y23 Y30 Y31), E06 value while not VALID / window / fast path (F4 N08 N09 N10 N18 N23 N27 Y02 Y20
  Y27 B02 B03 B05 B06 H16 K17 M17 M18), pair persistence / fact span (H05 H11 H17 H20 H21 M24 M25 K11 K12 K13) and all
  14 ACCEPTED: 46 killed, 0 survived, 13 accepted, exit 0 (mutate_targeted.txt). No new row kills an accepted mutant
  (P18al..P18ao appear in no failing-check list). R02 (on ACCEPTED) is KILLED by the existing P18m - also with the
  bcb1068 tests (checked: work-r6-rpm/r02/), so not caused by this round; ACCEPTED list not edited.
- tests/host/rpm/run.sh 2: rpm_tests 49/0/1, policy_tests 102/0/13, ALL RPM HOST TESTS PASSED (48 s wall).
- tests/host/run.sh (taskset 2 CPUs, nice 10): 3 suites passed (egt rpm sim), sim 118/118 both builds, 104 s wall.
