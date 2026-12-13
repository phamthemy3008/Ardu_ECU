# X-r4-fw-rpm - round 4 (RPM chain): R4-1..R4-3 (SPEC A20)
Owner files: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h, tests/host/rpm/**.
Work dir: SCR/fix/work-r4-rpm/ (scratch copies, experiments).

## Status log
- started: precondition `git diff a2e18de -- RpmV2.h tests/host/rpm` empty (OK); branch tip 1bcac04. Read order-r4,
  reverify-r3 report, own r3 notes, SPEC A17/A20.
- Work dir set up: exp/ pin/ + scripts copied from the verifier (reverify-r3-fw-rpm), v/{r3,new,old,N16,p2,L3,L13,N1,N3,N5,N6,
  N7,N10,N13}; v/r4 = N16 to start. b.sh <variant> <exp...>; idle.sh <variant> (acceptance a: rb pattern, noise
  200/300/500 + 100 ms regular at 35 % / 50 %, 0.20..0.28 L, 40 offsets, ppr 1+2) -> out/<v>/idle.txt; sumidle.sh.
- (a) N16 idle: ppr 1 35 % E07 r3 627/960 (0.20-0.25 L 625/720) -> r4 0/960, E06 0, wrongV 0, worstBack 0.78 s;
  50 % r3 601/960 -> r4 0/960, worstBack 0.23 s. ppr 2 lines byte-identical to r3 (35 %: 628/960 E07; 50 %: 7 E07 at 0.22-0.24).
- (d) gap.sh (720 runs): E07 r3 492 -> r4 499 (limit 499). 7 extra runs, all ppr 1 in configs that trip 17-19/20 on r3
  (S0 31k G600 50k/s k1,k19; S0 31k G1000 30k/s k0; S0 35k G300 100k/s k0; G600 50k k1; G600 100k k0; G1000 50k k0):
  on r3 a noise-formed 2 x pair was "reachable" over the aged reference and pulled the reference to ~2 x, which happened
  to equal the truth after the real doubling; on r4 that pair is a contradiction, the reference stays at S0 and the
  real ~2 x reading after the gap is an upStep -> LOST -> E07 at 5.62 s. Needs a real doubling (idle -> 2 x idle within
  the 0.3..1.0 s of the noise burst, 30k..100k RPM/s): physically possible (throttle slam) but the coincidence with a
  noise burst covering the whole acceleration is rare; the same configs already trip in 85-95 % of runs on r3.
- (e) exp/ramp.cpp + ramp.sh + rampcmp.py: ppr 1 starter ramp 1.5k -> 40k at 5k/15k/40k RPM/s (fuel on from 0.5 s,
  hold 5 s): fam 1 clean (60 runs) identical; fam 2 permanent pair 30/40/45 % x width .16/.10 (360) identical (never
  VALID: PAIR/AMBIG from the first edge, no VALID reference -> R4-1 cannot act); extra fam 4 = second pulse appears when
  the truth reaches 3k/6k/10k/15k/20k/30k (1080) identical; fam 3 bursts (600): 13 runs differ, ALL better on r4 (r3
  lock-in LOST until the end of the run 0.7..11.3 s, from 4.1..13.9 s; r4 longest 0.3..0.9 s = same stretches as r3
  before its lock-in); no E06/E07/new wrongV either way. The 3 "LOST>0.3 not in r3" flags (10.8, 12.1, 15.9 s, 0.3 s
  each) lie inside r3's lock-in stretch (r3 LOST there too). wrongV in fam 1 (19/20 etc.) = acquisition lag at
  1.5..2.5k RPM in the first 0.2 s of the ramp, identical on r3 (pre-existing, display only).
- acc.sh (copy of my r3 acc.sh, compares with out/r3) running for r3 and r4 -> out/acc_<v>.log.
- (b)/(c) acc.sh r3 vs r4 (N16): noise (round-3 b, 0.30..0.66 L, 1200), short (round-3 a, 33,600), long, blind1
  (mode 1), accelN/W (blind mode 3), nb (692/455/269/222), fz10 (2400), fuzz (240), wv (64x20), mid, v1/v5/v7/v9e,
  later: ALL BYTE-IDENTICAL at both ppr (cmp of the output files). (A first "v9e DIFFERS" line in acc_r4.log was a
  race: r3's v9e.out was still being written when r4 compared; cmp after both finished: identical.)
- REPOSITORY RpmV2.h: contradicts() gets one line before the unchanged return:
  `if (ppr_ == 1u && k >= 1.8f && k <= 2.2f) return true;` (= N16, the existing line stays byte-identical so the
  existing mutant texts CONTRA/BAND/K03..K06 still match). Header comment: contradiction band (ppr 1 always / ppr 2
  capped age), R4-2 a (release to the half-speed reading), b (pair + evenly spaced train for ever: never VALID, E07),
  c (fast-path arming over-read under dense burst noise below L/2), d (ppr 2 idle noise lead-in can end in E07).
  Copy in v/rep: idle/gap/ramp outputs byte-identical to v/r4.
- Mutants on r4 (v/4<name>, mk4.py with SRC/PFX): N7 probe (exp/probe.cpp): ppr 1 at 45.6k/60k, doubled train (50 %)
  0.3/0.6 s, gap 0.1..0.5, pair (35 %) 0.05/0.2 s: r4 E07 0, VALID back <= 0.88 s; N7 E07 up to 6/6 (lock-in when the
  span keep..pair >= 800 ms = fact). -> pin.
  N6 probe: doubled train 1.5..3.5 s (+ speed changes +-10k/20k RPM/s): N6 never adds E06/E07/wrong VALID vs r4; it
  only gives VALID back (r4: reference dies after 2 s, doubled value becomes the reference, single train = STEP x2
  lock-in, no VALID / E07 = the conservative side). -> ACCEPTED (differs only in the fail-safe direction of the original).
- TESTS written (policy_tests.cpp): noiseRun(ppr, S, nz, k, ph = 0.35); P18m1 (ppr 1 idle 0.20/0.23/0.25 L, 35 %, 360
  runs: no E06/E07, no VALID off > 25 %, VALID within 1.0 s; rep worst 0.78 s), P18m2 (same, 50 % lead-out; rep worst
  0.23 s); P18r2 (P18r with D2 = 3 s, ppr 1/2, 72 runs); P18u rows: "aged 40k 1.85 x" now occurrence, new rows fresh 12k
  2.0 x (occ), aged 20k 1.75 (pair) / 1.85 (occ) / 2.15 (occ) / 2.25 (pair); new tEpisodePins: P18aa (= PIN3), P18ab
  (= PIN13), P18ac (ppr 2 45.6k..70k pair 0.2/0.3 s + mid-period 0.2/0.4 s: no E06/E07, VALID within 1.0 s; rep 0.80 s),
  P18ad (ppr 1 doubled 0.6 s, gap 0.3/0.5, pair 50/200 ms: no E06/E07, VALID within 1.0 s; rep 0.88 s); tPpr2Limits
  INFO: P18ae (R4-2 a: 12 runs E06 0, VALID <= 0.75x 12), P18af (R4-2 b: widths 0.20, 24 runs E07 24, VALID rows
  between pair and rise 0, E06 24 worst 1.013 L), P18ag (R4-2 d: ppr 2 idle 360 runs E07 314).
  Observation: with 5 %-of-revolution pulses at ppr 2 (18.6 us at 161k) and the 20 us floor, the train vanishes above
  ~150k RPM (E06 value 0, LOST; fast E07 covers it when qualified) -> P18af uses 0.20 widths; open_issues docs line.
- New tests FAIL on their target headers (tv.sh <variant> <tests>, repository tests vs v/<variant>; mutants built on
  r4 = v/4<name>): r3 (a2e18de): P18m1 P18m2 P18u; 4L3: P18aa; 4N3: P18aa; 4L13: P18ab; 4N1: P18r2 (392 VALID rows
  >= 1.5 x); 4N5: P18ac (E07 ~5.5 s, never VALID again); 4N7: P18ad (E07 ~6.4 s). rep: policy 99 PASS 0 FAIL 7 INFO,
  rpm_tests 49/0/1.
- 4N6, 4N10, 4N13 survive the full repository suite -> ACCEPTED (fail-safe direction only; reasons in mutate.sh).
- ex2 noise grid (noise.sh, models B/G, both ppr): r3 vs r4 byte-identical. grid2 (49,300 runs) r3 then r4 running.
- mutate.sh: +16 mutants (187 total): B01 (=L3) B02 (=L13) B03 (=N1) B04 (=N3) B05 (=N5) B06 (=N6) B07 (=N7) B08 (=N10)
  B09 (=N13) with the verifier's exact text edits; J01 R4-1 line removed, J02/J03 lower edge 1.7/1.9, J04/J05 upper edge
  2.1/2.3, J06 without the ppr condition (also ppr 2), J07 ppr 2 instead of ppr 1. ACCEPTED += B06 B08 B09 (reasons in
  the file). All edit texts match the header once (checked). Quick subset check (policy subset only, MUTATE_JOBS=1)
  of J01..J07, K01..K07, M02..M05, H12, H14, B01..B05, B07 running -> out/qm_subset.log.
- (a) remaining ppr-2 50 % idle runs (7, identical on r3): ppr 2 extra pulses at 25/75 % = evenly spaced 4 per rev ->
  2 x train accepted VALID as a reachable step (capped age, 35k -> 70k), then the clean train is a halving -> STEP x2
  lock-in -> E07 (trace rb 2 0.23 0.50 400, NOISEMS 300, k 19: VALID 69,913 at 4.5 s, AMBIG from 4.6 s, E07 6.03 s).
  = R4-2 d (accepted).
- (e) ramp addendum: wrong5k (VALID off > 25 % where the truth is >= 5k) identical r3 vs rep (md5 of all fields): rows
  at 0.7..0.9 s reading 1500 while the truth is 5.6..7.6k, and at 40k RPM/s 1..3 rows at 1.1..1.3 s (e.g. 17.9k vs
  24.7k) = acquisition / tracking lag on a steep start ramp (fam 1 40k: 17/20 runs; fam 4 40k: 205/360); pre-existing,
  display only (E06 is judged on the higher candidates, E07 not qualified below 30k).
- (c) grid2 (structured / random-phase / single-pulse exposure grid, both ppr, 1450 lines): r3 vs r4 BYTE-IDENTICAL.
- Quick mutant subset (policy subset only): J01..J07, B01..B05, B07, K01..K05, K07, M02..M05, H12 killed; H14 killed by
  the full suite (P18k P18l, as on r3); K06 (doubling band 1.9..2.1 in the age-cap line) SURVIVED the full suite: at
  ppr 1 the new line covers 1.8..2.2, so the old killer P18u no longer sees it. -> new check P18u2 (ppr 2 band rows,
  stageRun(..., ppr) generalised: base {0,.05},{.5,.05} floor 20, extra {.175,.08},{.675,.08}): occurrence 1.65 x
  fresh, 1.82/1.85/2.12/2.15 x at 50k/60k aged; pair 1.55 x, 12k 2.0 x fresh, 60k 1.75, 50k 2.25, 20k/40k 1.85 aged.
  PASS on rep and r3 (ppr 2 unchanged), FAIL on K06; mutate.sh bandEdges-only: K04 K05 K06 J06 killed.
- Low-margin re-check: 43 mutants killed on r3 by <= 3 checks (R02 N22 N18 G1 H.. M.. K08..K24) run on the full suite
  -> out/qm_risky.log: 43 / 43 killed.
- P18u row changes vs a2e18de (tt/r3/policy.txt): fresh 12k 2.0 x, aged 40k 1.85 x, aged 20k 1.85 x, aged 20k 2.15 x
  were pair values on r3 and are occurrences now (the 4 FAIL rows on r3); aged 40k 2.1 x and 60k 2.15 x are
  occurrences on both (not reachable within 250 ms already); rows outside 1.8..2.2 (1.55 / 1.65 / 3.9 / 4.1 fresh,
  1.75 / 2.25 aged at 20k / 60k, dead 2.0 x, continuations 0.7 / 1.4 x) unchanged.
- FINAL compile (CI toolchain, sketch copy = .ino/EgtGuard.h of 1bcac04 + repository RpmV2.h, --jobs 2, nice):
  default 1,229,200 B (.bin; "Sketch uses 1,229,055"), bench 1,282,416 B (.bin; 1,282,270) <= 1,290,000; 0 warnings
  in both logs (fix/build/r4rpm-default.log, r4rpm-bench.log). Delta vs a2e18de +221 / +222 B.
- FINAL complete tests/host/run.sh (taskset 0,1, nice) -> out/host_full.log: rc 0, 3 suites passed (egt rpm sim);
  rpm: C01 PASS, rpm_tests 49 PASS 0 FAIL 1 INFO, policy 100 PASS 0 FAIL 7 INFO (P18u2 new), ALL RPM HOST TESTS PASSED;
  sim 118/118 in the default build and 118/118 in the ArduinoOTA bench build; egt PASS. No sim scenario changed.
- FINAL mutate.sh (MUTATE_JOBS=2, nice, 02:31 -> 03:40 = 69 min) -> out/mutate_full.log: 187 mutants: 173 killed,
  0 survived, 14 accepted survivors (11 old + B06 B08 B09), 0 invalid, 0 inconclusive, rc 0. New: B01 P18aa, B02 P18ab,
  B03 P18r2, B04 P18aa, B05 P18ac, B07 P18ad, J01 P18m1 P18m2 P18u, J02..J05 P18u, J06 P18q P18u2, J07 P18q P18m1 P18m2
  P18u P18u2, K06 P18u2.
- DONE. Repository files changed: RpmV2.h, tests/host/rpm/policy_tests.cpp, tests/host/rpm/mutate.sh (no git writes).
