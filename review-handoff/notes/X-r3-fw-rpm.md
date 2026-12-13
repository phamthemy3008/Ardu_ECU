# X-r3-fw-rpm - round 3 (RPM chain): R3-1..R3-4 (SPEC A17)
Owner files: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h, tests/host/rpm/**.
Work dir: SCR/fix/work-r3-rpm/ (scratch copies, experiments).

## Status log
- started: precondition `git diff b0bfdd4 -- RpmV2.h tests/host/rpm` empty (OK). Read order-r3, reverify-r2 report + json,
  own r2 notes, r2 order, SPEC A15/A17.
- Work dir set up: exp/ + v/{new,old,orig,p2,dbg} copied from the verifier (fix/review2/work/reverify-r2-fw-rpm), b.sh
  adapted, acc.sh <variant> [families] = all acceptance families (noise, short 33,600, long, blind1 360, accel N/W 600,
  nb 1200, fz10 2400, fuzz 240, wv 64x20 (my grid: S 30k/45k/60k/100k x ph1 .2/.35 x gap .1/.4 x ph2 .48/.50 x D2 .5/1.5,
  first burst 300 ms, ppr 2), mid (wv2 mid-period lead-ins), grids v1/v5/v7/v9e, later). Outputs out/<variant>/.
  Accel wide = BW=0.10 (reproduces the verifier's accelw numbers 1.088/1.134/1.216/1.298), narrow = default 0.06.
- Reproduced on new (= b0bfdd4): noise 1200: E06 164 E07 466; isolated-B 360/360 never; accel W worst
  1.088/1.134/1.216/1.298, N missing 48; nb 688/455/269/222; wv grid 12864 VALID>=1.5x rows in 64/64 cases; mid lead-in
  E07 20/20, 9/20, 19/20; later E07 0.
- Variant r3 (v/r3): p2 band + R3-2 (ppr 2: first-occurrence pair value counts for E06 window (> L) / arms the fast path
  (>= 0.85 L, pair sums); memory osPair_/osPairMs_: a ppr-2 pair value > L within LOSS_MS of an earlier one trips E06;
  reset on fuel off / clearTrips) + R3-3 (pairHyp_ == 2, e.ok, e.v 1.6..2.5 x keptV_ -> occurrence, ambiguous).
  Results: noise E06 211 E07 7 (<L/2: E06 0 E07 1); short: ppr1 + ppr2@0.30 outside .46-.54 0 bad; ppr2 >= 0.55 E06
  1243/9600 (accepted), E07 0, wrongV 0; long 0 bad; accel N/W = old exactly (1.074/1.103/1.151/1.195, 0 missing);
  wv 0 VALID>=1.5x; fz10 vs new: 0 missing / 0 later, 14 earlier (all = old's trips), 2 new (truth 1.19/1.28 L);
  v1/v5/v7/v9e byte-identical to new; later 0. BUT nb: p2 loses E06 in 5 cases vs new (b1c16 b2c50 b2c145 b3c70
  b5c187: real pair, A-only VALID 0.5x first, pair 2.0 x ref at refAge 200-400 ms, ref 19-34k: new = rule 1 lock-in
  -> E06 at L; p2 = occurrence, pair never seen again above L -> VALID 0.5x above L).
- Variant r3c = r3 with the doubling band 1.8..2.2 using the age capped at PAIR_AGE_MS = 250 ms (lead's alternative
  "capped age") instead of p2's "always": needs C >= 218 ms for the nb cases (b3c70: ref 33.6k, pair 67.3k) and
  C < 295 ms for 0.30 L (45.6k). r3c: nb E06 692 / <=1.05L 455 / 269 / 222, no case lost or later vs new; every other
  family identical to r3 (noise 211/7, short, long, accel, wv, later, fz10).
- Noise E07 on r3c (7): traced (v/r3ct, exp/rbk.cpp ONLYK): 4 runs (ppr 2 0.40 L k34 D600; 0.55 L k37 x3) = a noise
  pair candidate ~3 x the VALID reference (185471 / 60798; 247423 / 83590) -> outside 1.6..2.5 -> rule 1 raises the
  reference (refValid_ false) -> the later true 2 x pair is no contradiction -> STEP lock-in, E07. 3 runs (ppr 1 0.66 L
  k6, noise 200/300/500) = random phases formed a self-consistent 2 x train (ea = eb = 201935, shape AMBIG, not a pair)
  -> extends the reference -> lock-in, E07.
- r3u = r3c with the contradiction band 1.6..4.0 (one to three extra pulses): noise E07 3 (the ppr-1 ones), all other
  families identical to r3c.
- r3g = r3u + ppr 1: an ambiguous self-consistent candidate (not a pair) that contradicts the VALID reference keeps it
  (keepRef). noise E07 0, E06 208 (<L/2 0); short all E07 1061 -> 20 (mid zone at ppr 1), E06 3327 -> 2970; fz10:
  3 later + 1 missing vs new, all four = new's false ppr-1 trips at 0.50-0.57 L (truth below L there) now at 1.006-1.013 L
  or none (truth never reaches L); policy/rpm tests vs new: only P18b / P18j fail (ppr 2 0.55-0.90 L E06 = R3-2 accepted).
- r3f = r3g with that ppr-1 keep also while one occurrence is pending (pairHyp_ < 2). Candidate for the repository.
- r3f full families: noise 1200 E06 208 E07 0 (<L/2 0/0); short: ppr1 all + ppr2 0.30 outside .46-.54 0 bad; ppr 2
  0.55/0.66/0.90 outside mid zone E06 share 10/20 ms 0 %, 30 ms 1-2 %, 50 ms 17-20 %, 80 ms 42-45 % (new: 0), E07 0,
  wrongV 0; all phases E07 1061 -> 20 (ppr 1 mid zone); long 0 bad; isolated-B never 224/360 (blindc: 0 violations of
  "2 over-limit pair evaluations within 1.5 s -> E06 by the 2nd"; 168 runs old trips / r3 not: 94 no over-limit pair
  evaluation, 74 one only with <= 29 ms of window left -> fast path cannot complete; list out/r3/blindc_list.txt);
  accel N/W = old; nb 692/455/269/222 (nothing lost vs new); fz10 vs new 0 missing where truth reaches L, 3 later
  (new's false ppr-1 trips 0.50-0.57 L -> 1.006-1.013 L) + 1 gone (truth < L), 14 earlier (= old), 2 new (1.19/1.28 L);
  wv 0 VALID>=1.5x, E07 960 (new 976; burst + mid-period train >= 800 ms = fact, info); v1/v5/v7/v9e identical; later 0.
  tests: only P18b / P18j fail (expected, R3-2 at ppr 2 >= 0.55 L).
- REPOSITORY RpmV2.h now = r3f + comments (header paragraphs pair candidate / protection / ppr, contradicts(), the
  hypothesis block) + osPair_ expiry (cleared when older than LOSS_MS; the check is then just osPair_). Copy in v/rep.
  NEXT: tests in policy_tests.cpp (P18b/P18j adapted for ppr 2 >= 0.55 L; new P18m noise lead-in, P18n isolated
  occurrences (evaluation-aligned windows), P18o acceleration 50k/150k, P18p nb pins, P18q R3-3, P18r band edges,
  P18s later deceleration, fact/hold edges, ref dies, continuation band), then mutants M01-M25 (+ new) in mutate.sh.
- TESTS written (policy_tests.cpp; optional env RPM_POLICY_ONLY=name,name selects tests): P18b / P18j changed for ppr 2
  above 0.5 L (E06 allowed during a burst; P18b share caps 10/20 ms 0, 30 ms <= 5 %, 50 ms <= 30 %, 80 ms <= 60 %;
  measured 0/0/0/71/171 of 306). New: P18m noise lead-in (1200 runs), P18n isolated aligned windows (0.3..1.5 s trip at
  the 2nd, 1.6 none, millis wrap, fuel off between / never), P18o fast path on one 85 ms window (E06 at +30 ms) and
  120 ms windows 0.75/0.9/1.3 s (30 runs), P18p accel 50k/150k (worst 1.099/1.194), P18q late-pulse pins (5 lateRun
  cases), P18r R3-3 grid ppr 1/2 (384 runs), P18s ppr-1 short burst + mid-period train (192), P18t ppr-1 mid-period
  bursts 0.30 L (80), P18u band edges + continuation 0.7/1.4, P18v hold/fact edges (aligned), P18w later deceleration,
  P18x deceleration within the hold, P18y two bursts while accelerating, P18z reference dies. rep: all PASS (+4 s CPU).
  new (b0bfdd4): FAIL P18m n o p r s t u (P18b/j/q/v-z pass: pins for mutants / p2). r3 (p2 band): P18q + P18u FAIL.
  r3u: P18m s t FAIL. r3g: P18s FAIL.
- Pre-existing (new = rep, NOT changed by r3): exp/acc2.cpp: two 50 ms bursts 0.3/0.6 s apart while accelerating
  30k-50k RPM/s from 40k: established pair -> single train reads 0.5 x the pair reference -> STEP x2 during the hold ->
  E06 at ~0.5 L truth (5/10 runs at 30k RPM/s G 600; 50k RPM/s also E07). Same on b0bfdd4. -> open_issues.
- mutate.sh: texts adapted (RESET_OFF incl. osPair_, F3/W2, P12, H05/H10 (now 2 matches -> longer text), H12 (new
  contradiction line, CONTRA), H20/H21 (PAIR_FACT_MS = 800,)); added M01-M25 (M03 now "band up to 2.5 x" since 4 x is
  the real bound) and K01-K25 (age cap 200/300/none/all ratios, doubling band 1.7..2.3 / 1.9..2.1, band to 6 x, ppr-1
  keep off / also ppr 2 / only pairHyp 0, R3-3 off / 2.2.. / ..1.9, occV off / 0.97 / fast on single / also ppr 1, memory
  1000 / 2000 / never expires / not wrap-safe / also ppr 1 / kept at fuel off / not fuel-gated / kept by clearTrips).
  ACCEPTED added: M06, M12, M14, M16 (equivalence reasons), K25 (sketch calls clearTrips only with fuel off).
  Quick check (qm.py: policy subset only) running; then full mutate.sh, CI compile (scratch copy work-r3-rpm/sketch),
  tests/host/run.sh (taskset 2 CPUs).
- Quick check (policy subset) of M01-M25 + K01-K25: survivors M06 M07 M12 M14 M16 K09 K15 K25. M07 -> P18z extended
  (signal returns at 120k = 2 x the kept reference after the reference died: R3-3 would hold it non-VALID) -> KILLED.
  K09 (keep also at ppr 2): loses E06 in 13 nb cases (b1c80 b2c29 b2c85 b3c127 ...) -> P18q + lateRun(1,80),(2,29) ->
  KILLED. K15 (occV arming 0.97): accel 150k x0.80 1.033 -> 1.095 L -> P18p cap 1.05 for 150k from 0.80 x -> KILLED.
  M06 M12 M14 M16 K25 ACCEPTED (reasons in mutate.sh).
- FULL mutate.sh started (MUTATE_JOBS=2) -> out/mutate_full.log. Tests/header frozen from here (only a comment fixed in
  policy_tests.cpp after the start: "P18m..P18z").
- nb: 33 cases trip on old (>= L) and never on r3 - all 33 also never on new (none lost vs new). Probe exp/nbc.cpp +
  v/reph (hook) prepared, to run after mutate (CPU limit).
- FULL mutate.sh (MUTATE_JOBS=2): 171 mutants: 160 killed, 0 survived, 11 accepted (V_S1 P02 R02 R03 R04 H09 H19 + M06
  M12 M14 M16 K25), 0 invalid, 0 inconclusive; exit 0; 63.6 min wall. Log out/mutate_full.log.
- CI compile (scratch copy work-r3-rpm/sketch/ECU_ManualV1, --jobs 2): default rc 0, Sketch uses 1,228,979 B (.bin
  1,229,120 B); bench (OTA + password define) rc 0, Sketch uses 1,282,194 B (.bin 1,282,336 B) <= 1,290,000. No warnings.
  Build dirs fix/build/r3rpm-default, r3rpm-bench (+ .log).
- tests/host/run.sh (taskset 2 CPUs, nice) running -> out/hostrun.log.
- tests/host/run.sh (taskset -c 0,1, nice 10): egt PASS, rpm PASS (rpm_tests 49/0/1 INFO, policy 92/0/4 INFO), sim
  118/118 default + 118/118 bench; 3 suites passed; 1m24s. Log out/hostrun.log.
- nb 33 old-only cases (exp/nbc.cpp, v/reph hook; out/rep/nb33.txt): B lost 31-59 % -> only 1-3 pair evaluations in 9 s;
  29 of 33: none above the limit (old tripped through the rule-1 lock-in: one pair raised the reference to 2 x, every
  later A-only evaluation read as a halving x 2); 4 (b2c149 b3c130 b3c143 b4c139): exactly one pair evaluation above the
  limit, no second within 1.5 s, fast path armed but B lost before 3 checks. All 33 also never trip on b0bfdd4.
- DONE: all items; final report next.
