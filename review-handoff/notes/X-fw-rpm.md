# X-fw-rpm - fix round after the final review (RPM chain)
Owner files: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h, tests/host/rpm/**.
Work dir for experiments: SCR/fix/work-x-rpm/ (scratch copies).

## Status log
- started: read work order, curated-final-fw (C regression-2, E fw-rpm-1..6, MISSED-1..3), fw-rpm.md, fw-rpm.verify.md,
  regression-2 + verify, SPEC A11/A14(h), policy P1-P9.
- order: regression-2/fw-rpm-6 (C01 lock-step, A02 op-count) FIRST, then fw-rpm-1+MISSED-1, fw-rpm-2, MISSED-2,
  fw-rpm-3 (INFO test only), fw-rpm-4+MISSED-3 (tests+mutants), fw-rpm-5 (baseline numbers).
- regression-2 / fw-rpm-6 DONE (code): concurrency_test.cpp lock-step default (ISR thread lead <= LEAD_US 5000 us on the
  consumer's published time, cv hand-over, wait ends on stop/done); --free = old free run, INFO only, used under TSAN.
  Baseline old C01 here: 8/30 FAIL. New: 0/50 (0.17 s/run). A02: RPMV2_COST(n) hook in RpmV2.h (default ((void)0), zero
  code), sim.h counts per update(); A02 asserts max <= 12000 units (structural ~9500; measured max over BOTH suites 5887,
  storm 3426); host CPU us = INFO. run.sh: TSAN binary runs --free; every binary under `timeout` (RPM_TEST_TIMEOUT, 600 s),
  TIMEOUT reported separately (exit 3). Acceptance loops (2000 C01 / 200 rpm_tests, unloaded + loaded) still TODO at the end.
- fw-rpm-1 + MISSED-1 (code done): fitPair() on train (a): newest 9 intervals, 8 neighbouring sums within +-15 % of
  their median, even/odd medians differ >= 15 %, fresh (sinceLast <= 1.5 x pair sum); v = 2*60e6/(pairSum*ppr).
  Computed only when !e.ok && !stormed && shape != CHATTER && (ppr 2 || no other self-consistent candidate).
  -> pair => ambig (RNOISE=AMBIG, LOST), cand = max; e06v_/step reference via the existing chain; fast path on pair
  sums (fastPair_). New diagnostic shape "PAIR" (rpmdetail shape=PAIR) when the shape was not AMBIG.
  Why the gates: (1) CHATTER: during acquisition the chatter train (a) alternates -> pair 2x -> chain lock + false E06
  (P01d/P02b failed without it). (2) ppr 1: a self-consistent train never under-reads at ppr 1 (b keeps >= 1 pulse/rev),
  the pair (2x) is only needed when there is NO candidate (the fw-rpm-1 hole); without this gate P01d 150k/45us chatter
  (eb = true speed) tripped E06 at 2x.
  Experiments (SCR/fix/work-x-rpm/exp, copies of the verifier's v1/v5/v7 + reviewer's x3 ppr2pos as pos.cpp):
    v1 orig 54 rows no E06 -> new 11 (all physically impossible: ppr 2 floor 40 w 0.10 pulses vanish below the floor at
       150k = 0.987 x limit before the limit; sp 0.25 floor 40 gap 30 us < floor = one pulse/rev after debouncing).
    v5 orig 24 rows no E06, 0.5x VALID rows -> new 0 / 0; E06 at 152.6..156.9k (<= 1.032 x limit).
    v7 orig 27 rows no E06 -> new 4 = rows whose analog signal has ONE pulse per revolution (b1 >= 1 with phase) with
       ppr 2 configured (0.5x VALID by definition, P7 misconfiguration, unchanged).
    pos (ppr 2 B position 0.15..0.85 x widths x floors, 178 sets): orig 178 BAD (no E06) -> new 0 BAD.
  P01d expectation changed for 150k/80us rise+fall: both fragments are wider than the relative floor (80/40 us at
  40 % / 70 % of the period) = two pulses per revolution -> now AMBIG with E06 on 2x (accepted item 1); before the test
  asserted the fw-rpm-1 hole (no candidate -> no E06). 45 us cases: still no E06.
- fw-rpm-2 (code done): ppr-1 near window = max(12 % T, 2*minUs_+10 us) capped 20 % T (nearX in classify). v2 grid:
  a=42 rise/fall 80k..135k VALID CHATTER, no E06/E07 (orig AMBIG + E07 / E06). 150k a=42 = 21 % > cap -> AMBIG (E06 2x).
- MISSED-2 (code done): fitRelock() in the anchored re-lock path after fitAnchor: window median, >= 80 % explained,
  >= 50 % singles of the median, fresh, median speed plausibleStep() of lastValid_; step check unchanged after it.
  loss grid (24 seeds, p 0.2..0.35, +-10k..50k RPM/s): orig false E07 2/5/1/2/10/4/8 of 24 -> new 0 everywhere.
  v3 (fw-rpm-3 dropouts) identical output orig/new. rpm run.sh green.
- Header comment updated (pair candidate rule, PAIR shape, fast path on pair sums, ppr-2 bounce over-read, re-lock).
- TESTS ADDED (policy_tests.cpp, new functions registered in main; policy wall 13 s with 4 threads, run.sh 30 s):
  P12a v1 grid (80 cases; ppr 2 rows whose pulses vanish below 1.1 x floor before 1.05 L: E06 not required, 13 rows)
  P12b v5 grid (40), P12c1-3 v7 analog grid (32 counted, 4 one-pulse/rev waveforms skipped), P12d pos sweep (178),
  P12e noise/tones at rest -> never PAIR, random -> no E06 (60), P12f accepted item 1 pinned (E06 at 0.505-0.517 L,
  identical orig/new), P12g H7 (every 2nd lost, ppr 1/2: AMBIG e06 = truth, E07 +1.5 s), P12h fast path on pair (+25 ms),
  P12i INFO every-3rd-lost-from-start (pair reads 2/3 x; orig: no candidate at all).
  P13a ppr-1 floor+2 bounce rise/fall duty 0.4 80k..140k (VALID, CHATTER, no pair), P13b ppr-2 bounce 12-14 % VALID
  (Y24), P13c INFO 150k (beyond cap), P13d INFO ppr-2 bounce 15-30 % = pair 2x over-read.
  P14a loss ramps +10/+25/+50/-25/-50k RPM/s p 0.30, 12 seeds: no E07.
  P15a MID pin (B 4 % at 31/33 % after A 25 %, mirror 66/68 % after A 60 %), P15b fast-path guards (Y03/Y04),
  P15c 25 % jump -> untrusted / 10 % kept (Y10), P15d dropout 1.0 s -> 0.6/0.45 x VALID <= 1.2 s (Y02), P15e INFO
  fw-rpm-3, P15f dropout 0.3 s + half-rate return -> AMBIG e06 2x.
  Against the ORIGINAL header (scratch tree, SH_PAIR enum added only): FAIL P01d P12a P12b P12c1-3 P12d P12h P13a P14a
  P15a (11 FAIL). Pass on orig (mutant killers / unchanged behaviour): P12e P12f P12g P13b P15b P15c P15d P15f.
- mutate.sh: +19 reviewer mutants (Y02..Y31), Y20H/V_MID/V_NW20/V_PAIR0, P01..P12 pair, R01..R05 re-lock, W01..W03 near
  window = 100 mutants; N27 text adapted (k * 60000000.0). Timeouts / TIMING-check-only kills -> INCONCLUSIVE, re-run
  alone with 3 x limit; exit 1 if any remain. policy first, rpm_tests skipped once killed (MUTATE_ALL=1 for both).
  Running (MUTATE_JOBS=3) -> SCR/fix/work-x-rpm/mutate.out
- Residual (open issue): every 3rd pulse lost FROM THE START reads 2/3 x via the pair rule (E06 at 1.5 L); orig had no
  candidate (no E06 at all); every 5th from the start: no acquisition, no candidate (unchanged).
- fw-rpm-5 baseline (v6, sim.h analog, fc 100 kHz, ppr 1 floor 40): orig and new IDENTICAL: sigma 0.2 150/150 x3;
  sigma 0.3 100/120/120 of 150 (seeds 1/2/3), 0 wrong, qual 4.3-4.4, no trip. Plan: add V4a/V4b to rpm_tests after
  the mutate run (do not edit test files while mutate.sh runs: it copies them per mutant -> later snapshot at start).
- Wall-clock search tests/host/**: only steady_clock for the "Test CPU time" print (both binaries) and sim.h
  CLOCK_THREAD_CPUTIME_ID for maxUpdateNs (INFO only now). sim/egt suites use simulated time. tests/host/run.sh has no
  time limit (not my file -> open issue).
- Consumers of shapeName(): ECU_ManualV1.ino RPM_DETAIL line "shape=%s" -> new value PAIR (behaviour change, no
  parser in dashboard/server found). Sim scenario sc_rpm_asym_ppr2 (B at 50 %, equal spacing) not alternating -> no pair.
- Lock-in note: a transient pair (2 x at ppr 1) extends the step reference; a later 1 x train is then 0.5 x of it ->
  AMBIG x2 while the chain lives (same mechanism as the existing higher-candidate rule, P04g). Fail-safe direction.
- mutate.sh full run (14:21, MUTATE_JOBS=3): 100 mutants, 87 killed, 12 survived, 1 accepted (V_S1), 0 invalid/inconclusive.
  Survivors: Y05 Y07 Y08 Y16 P02 P05 P11 R02 R03 R04 W02 W03 -> analysed:
  NEW TESTS (policy): P13c INFO -> FAIL-able (150k bounce: ambiguous, fuel cut); P13e near-window cap pin (duty 50 %,
  43+43 us at 150k = 21.5 % with the bounce below the relative floor, so the near window decides) -> kills W02/W03;
  P16a qualification-run hold 0.3 s kept / 0.8 s restarted (Y08); P16b qualified 140k, 0.35 s sparse random pulses
  (edge rate collapsed) -> no fast E07, every-2nd-lost -> fast E07 (Y07); P16c 100 us loop + 9 sub-floor bounces per edge
  at 57k (36k edges/s) -> storm guard never engages (Y05: 9 windows masked, 7 rows lost); P16d runtime configure()
  20 -> 250 us: floorUs() >= configured floor at once (Y16); P17a heavy jitter at ppr 1: pair reads mean rate (never 2x),
  no E06; P17b pair ends with the pulses (P05: 3 rows stale AMBIG); P17c pair rows reported SIG=LOST/RNOISE=AMBIG/RPM 0,
  E06 value = truth (P11).
  ACCEPTED with reasons in mutate.sh: P02 (pair value = mean rate; non-alternating consistent sums = the train's own rate),
  R02 (new episode + step check; fitAcq reads the same value), R03 (>= 30 % singles implied by 80 % explained + median),
  R04 (both rules need >= 50 % singles; both fit only when the median is a single of the last period).
  Re-run of the 12: 8 killed (Y05 P16c, Y07 P16b, Y08 P16a, Y16 P16d, P05 P17b, P11 P17b/P17c, W02 P13e, W03 P13e),
  4 accepted, 0 survived (SCR/fix/work-x-rpm/mutate_surv.out). Total: 95 killed, 5 accepted, 0 survived.
- mutsnap applied: mutate.sh reads the test sources once at start (TESTS dict).
- V4a/V4b broadband baseline added to rpm_tests (sigma 0.2: 150/150 x3; sigma 0.3: >= 100/120/120): PASS. rpm_tests
  49 PASS 0 FAIL 1 INFO, wall 8.4 s (4 threads). policy 66 PASS 0 FAIL 4 INFO. rpm run.sh 28 s.
- Acceptance: concurrency unloaded 2000 runs: pass 2000 fail 0 timeout 0 (366 s). rpm_tests unloaded 200: running.
- Acceptance (binaries built once from the repo sources with run.sh flags, sha256 of RpmV2.h/rpm_tests.cpp/
  concurrency_test.cpp/sim.h recorded in SCR/fix/work-x-rpm/accept/src.sha and re-checked before the loops):
    conc_unloaded: runs 2000 pass 2000 fail 0 timeout 0 wall 366 s
    rpm_unloaded:  runs 200 pass 200 fail 0 timeout 0 wall 1782 s
    conc_loaded (4 busy loops):  runs 2000 pass 2000 fail 0 timeout 0 wall 721 s
    rpm_loaded (4 busy loops): running (started 15:25)
- Isolated compile tree prepared: SCR/fix/work-x-rpm/iso (sketch + EgtGuard.h as committed at c293472, my RpmV2.h).
    rpm_loaded (4 busy loops): runs 200 pass 200 fail 0 timeout 0 wall 3792 s (load average 8-9: other engineers' work too)
  Sources re-checked against src.sha after the loops: unchanged.
- CI compile (isolated tree) running -> SCR/fix/build/xrpm-iso.log
- CI compile (pinned core esp32 3.3.11, --warnings all), isolated tree (sketch + EgtGuard.h at c293472 + my RpmV2.h):
    default: 1,221,123 bytes (93 %) of 1,310,720 (baseline 1,220,015: +1,108); RAM 56,404; 0 warnings/errors.
    bench (-DECU_ENABLE_ARDUINO_OTA=1 + placeholder ECU_OTA_PASSWORD define): 1,274,250 (97 %) (baseline 1,273,126:
    +1,124); 0 warnings/errors. Logs: SCR/fix/build/xrpm-iso.log, xrpm-iso-bench.log.
- Full tests/host/run.sh: running (16:33).
- Full tests/host/run.sh (16:34, 67 s): egt 30 tests 0 failed; rpm 49 PASS/0 FAIL/1 INFO + 66 PASS/0 FAIL/4 INFO;
  sim 109/109 default + 109/109 bench -> "3 suite(s) passed (egt rpm sim), 0 failed". No sim scenario changed verdict
  (rpm_asym_ppr2 AMBIG + E06 at the true limit, rpm_chatter CHATTER/VALID, rpm_tone_*, rpm_pulse_loss, rpm_storm PASS).
- Final full mutate.sh running (16:36) -> SCR/fix/work-x-rpm/mutate_final.out
- Final full mutate.sh (MUTATE_JOBS=3, 1252 s): 100 mutants: 95 killed, 0 survived, 5 accepted (V_S1 P02 R02 R03 R04),
  0 invalid, 0 inconclusive, exit 0. SCR/fix/work-x-rpm/mutate_final.out
- DONE. All items handled; final report returned.
