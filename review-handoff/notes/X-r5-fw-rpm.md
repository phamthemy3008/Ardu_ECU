# X-r5-fw-rpm (RPM module, round 5: tests and comments only; SPEC A22, order fix/orders/order-r5-fw-rpm.md)

Work dir: fix/work-r5-rpm/ (exp/ = experiments copied from fix/review2/work/reverify-r4-fw-rpm/exp plus my own
b06.cpp / gape.cpp; v/<name>/RpmV2.h = header variants (r4 = 85a7fe9, B06, r3 = a2e18de, cur = working tree);
b.sh builds an experiment against a variant; tv.sh runs the repository policy_tests against a variant.)

Precondition: `git diff 85a7fe9 -- RpmV2.h tests/host/rpm` was empty at start (branch tip dbadd77).

## Files changed
- PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h: comment lines only (header paragraph "Limit at ppr 1" after the
  pair-hypothesis text; comment on contradicts() rewritten). Comment-stripped header (`g++ -fpreprocessed -dD -E -P`)
  identical to 85a7fe9 (md5 06b8a2c3604b1e16f6f4042ca68d116a both). The lines matched by mutate.sh (KEEP1, OCC2, DBL1,
  CONTRA ...) are untouched.
- tests/host/rpm/policy_tests.cpp: groups `doubledLead` (P18ah PASS/FAIL pin, P18ai INFO) and `ppr1Limits` (P18aj INFO
  est family, P18ak INFO gap family).
- tests/host/rpm/mutate.sh: B06 removed from ACCEPTED (B08, B09 reasons unchanged).

## R5-1 B06 pin (P18ah)
- dd fam4 seed 1 run 2236 reproduced (out_dd2236_{r4,B06}.txt): B06 VALID 57389 at 7.2-7.4 s while truth 28694; r4 none.
- Mechanism (traces with -Dprivate=public, exp/b06.cpp DBG build): ppr 1, a real ~2.14 x step under a disturbance that
  keeps the shape ambiguous while the single train is self-consistent at the new speed -> `!e.ok` ppr-1 path,
  contradicts() (doubling band) -> keepRef. B06 also sets refMs_ = now, so the old idle reference never expires; an
  evenly spaced extra pulse then reads 4.29 x the old reference (> 4.0: no contradiction; > 2.5: no up-step) -> VALID at
  2 x the truth, and the returning single train then reads as a halving (locked, E06 value 2 x).
  The dd run's disturbance was a fixed-phase pulse overlapping the 19 % base pulse (jitter splits it). In the test:
  narrow random extra pulses (50 us absolute: must be > floor 40 us and < ~5 % of the period so that train (b)
  drops them and stays self-consistent).
- Test scenario: VALID at S0 (13385 at L 60k = the reported run; 22000 at L 100k), noise on p of the periods from t0,
  step to 2.144 x S0 at t0 + tAo (rate 124230 = reported, 400000), noise until tAo + after, gN s clean, 0.25 s of an
  extra pulse at 0.50, then clean.
- Grids (runs with a VALID row > 1.25 x the true speed; current header / B06):
  - pin grid P18ah (2 speeds x 2 rates x tAo 0.1/0.3 x after 2.2/2.6 x p 0.3/0.6 x 3 offsets, gN 0.2): 0/96 vs 73/96
    (207 rows; all 73 B06 runs also end locked non-VALID).
  - robustness grid grid4.sh (3 speeds incl. 25000 at 152k, F 2.05/2.14/2.2, 2 rates, tAo 0.1/0.3, after 2.2/2.6,
    p 0.3/0.6, gN 0.1/0.2/0.3, lead-out 0.2/0.4 s at phase 0.48/0.52, 6 offsets = 10368 runs): 0 vs 5636.
  - rate 124230 only (grid3r, 512 runs): 0 vs 246; rate 400000 (grid3, 512): 0 vs 446.
  - gN = 0 (lead-out right after the noise; P18ai INFO, same 96-run grid): 3/96 vs 74/96 -> NOT pinned. Mechanism on the
    current header (trace k1 of 60000/13385 tAo 0.1 rate 400000 p 0.6 after 2.6): the idle reference expired during the
    noise; the ambiguous chain extends the (no longer VALID-derived, refValid_ = false) reference; the first lead-out
    evaluation is still ambiguous and extends it to 57.4k without a check; the next one is VALID at 2 x; afterwards the
    true train reads as a halving and the reading stays locked (E06 value 2 x, E07 when qualified).
    Pre-existing class (no VALID reference: an evenly spaced 2 x train cannot be told from the real speed) -> open issue.
  - Not separating / not usable: S0 33000 at 152k (qualified: noise > 1.5 s -> legitimate E07 in both), noise width
    0.05..0.08 of the period (train (b) keeps the noise: no self-consistent candidate).
- Kill: P18ah fails on B06 (quoted in the result); other mutants: see targeted mutate run below.

## R5-2 limits
- (a) header comments: see Files changed. Rationale of contradicts() corrected: applied to pair candidates AND, on the
  ppr-1 `!e.ok` path, to a self-consistent single train, which can be the real speed after a fast 1.8..2.2 x rise
  across a gap / noise.
- (b) P18aj est family (est.cpp copied into the test: VALID at fr x L, extra pulse at 68 % for 1 s, 1 s later +50k RPM/s
  to 1.1 L, random loss p from the pair end, trips before the crossing cleared): L 60k/100k x fr 0.20/0.25 x p
  0.1/0.2/0.3 x 4 offsets = 48 runs: E06 > 100 ms late 21, > 1 s late 7 (worst 2045 ms, p 0.3), none 3.
  (Wider check est_r4.txt, 128 runs incl. p 0 and ph 0.35: > 100 ms 42, > 1 s 14, none 6; ph 0.35 and 0.68 identical.)
  Trace (estt 60000 0.25 1.0 1.0 50000 0.2, k 1): pair established (hyp 2, kept 15k), occurrence at 29.9k = 2 x kept,
  then no self-consistent candidate under 20 % loss -> E06 value 0 from 5.1 to 7.0 s, truth above the limit from about
  5.9 s; VALID at 7.13 s. With p 0 the pair is released and the rise is VALID at once (E06 35..38 ms).
- (c) P18ak gap family (ppr 1, S0/S2 31000/65100 and 35000/73500, noise 0.3/0.6/1.0 s at random phases while
  accelerating from the noise start at 30k/50k/100k RPM/s, 10 offsets = 180 runs): E07 122, E06 0; non-VALID rows after
  the noise (from +0.15 s) 1219: E06 value never 0, never < 0.9 x truth (min 0.919), but > 1.1 x in 39 rows of 1 run
  (2 x: reading locked at 2 x after the noise). With 20 offsets (exp/gape.cpp) 2 x appears in 5 of 18 cells, identical on
  the previous header a2e18de -> pre-existing, not the ppr-1 rule. The two-sided pin "E06 value follows the true speed"
  does not hold everywhere -> all of it is the INFO row (per the order). The one-sided statement (never 0, never below
  0.9 x the truth) holds in every row of the grid; it could be pinned if the lead wants (open issue).
- Correction of the round-4 notes: the 7 additional E07 runs of the gap experiment (E07 492 -> 499) are not explained by
  "a pair formed by noise". The report's traces show that the first candidate after the gap is the real accelerated
  train (e.g. 66.1k while the truth is 65..73.5k), a self-consistent ambiguous train on the ppr-1 `!e.ok` path that the
  ppr-1 doubling rule takes as a contradiction; the reading then stays non-VALID until the reference expires
  (RELOCK_MS) and E07 follows when qualified.

## Measurements of the suites
- policy_tests (2 threads, nice 10): 101 PASS, 0 FAIL, 10 INFO (before: 100 / 0 / 7), 15.4 s wall; new groups
  doubledLead 0.2 s + ppr1Limits 0.3 s CPU.
- targeted mutate run: see result (mutate_targeted.txt in the work dir).

## Final results (done)
- Targeted mutate (MUTATE_JOBS=2, nice 10): 17 mutants: 15 killed, 0 survived, 2 accepted (B08, B09), exit 0.
  B06 KILLED by P18ah (only P18ah); P18ah kills no other mutant of this set (B01 P18aa, B02 P18ab, B03 P18r2, B04 P18aa,
  B05 P18ac, B07 P18ad, J01 P18m1 P18m2 P18u, J02-J05 P18u, J06 P18q P18u2, J07 P18q P18m1 P18m2 P18u P18u2, K06 P18u2).
- tests/host/rpm/run.sh 2: rpm_tests 49/0/1, policy_tests 101/0/10, ALL RPM HOST TESTS PASSED, 41 s wall.
- tests/host/run.sh: 3 suites passed (egt rpm sim), sim 118/118 in both builds, 90 s wall.
- R5-0: comment-stripped header identical to 85a7fe9 (rechecked after the last header edit).
