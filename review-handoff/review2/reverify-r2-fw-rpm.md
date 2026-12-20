# Re-verification r2-fw-rpm (commit b0bfdd4: RpmV2.h + tests/host/rpm/**)

Status: COMPLETE. Verifier: independent, read-only on the repository. Every experiment ran on exports in
`fix/review2/work/reverify-r2-fw-rpm/`:
- `new` = b0bfdd4
- `old` = ed96678 (the same header as 4d50432 / cb782d5)
- `orig` = ed96678^ (the header from before the round)

Every build and run used nice 10, with at most 2 jobs at a time. I made no git write commands and ran no dashboard harness.

Header variants are in `work/reverify-r2-fw-rpm/v/<name>/RpmV2.h`:
- new, old, orig
- dbg: new with an internal trace on stderr when DBG is set
- p1, p2: remedy prototypes
- h09, h19: the accepted mutants
- m14, m18: my mutants

The builder is `b.sh <abs variant dir> <exp>`. Experiments are in `exp/*.cpp`:
- rb: burst grid. NOISEMS gives a random-phase lead-in, BOOTMS sets a millis wrap, TR=k traces one run.
- blind: isolated pair visibility (mode 1) and acceleration with a persistent extra pulse (mode 3).
- later: a 300 ms burst, then a legitimate deceleration.
- wv / wv2: one burst followed by a second burst, a wrong-VALID probe. wv2 adds PPR / TRK trace options.
- fuzz, nb76, v1, v5, v7, v9e: the verifier's earlier experiments, copied.
- cmp10.py: the 2400-case fuzz comparison.

## Verdicts

| Item | Verdict |
|---|---|
| N1 (pair candidate lock-in after short bursts) | PARTLY_FIXED |
| N1 rule 3 / H7 after pair (no wrong VALID at 0.5 x after a pair episode) | FIXED |
| N1 item 6 (extra pulse exactly at mid-period) | RIGHTLY_REJECTED (described under open_issues as the order allows) |
| N2 (ppr 2 rising-edge bounce reads 2 x) | RIGHTLY_REJECTED (lead decision; P13d is now a FAIL-able pin and passes) |

### N1 - PARTLY_FIXED

**What works.** Acceptance tests (a)-(e) pass. Every pair burst with a regular extra pulse at a VALID reference no older than the DRPM_MAX envelope rides through.

My short-burst grid covered:
- 33,600 runs: ppr 1/2, 21 phases 0.10..0.90, speeds 0.30/0.55/0.66/0.90 L, lengths 10/20/30/50/80 ms, 40 start offsets.
- Results for new: 0 bad runs outside the mid-period zone ph 0.46..0.54. VALID returns within 0.21 s.
- old fails at nearly every phase. orig fails in the same mid-period zone.

The long-burst grid (22,400 runs, below L/2) is clean except for the natural case described below.

**What does not work: the lock-in can still be reached.** The pair candidate counts as a contradiction only if `!plausibleStep(v, refV_, age)` at DRPM_MAX (150k RPM/s). If the VALID reference is not refreshed for >= ~0.97 v / 150k s before the pair appears, the pair is "plausible" and rule 1 applies. That age is 0.30 s at 0.30 L, and the same holds whenever the first part of the burst gives no candidate. Rule 1 then sets refV_ = 2 v with refValid_ = 0. Every later correct reading is STEP x 2, and E07 follows 1.5 s after LOST starts, or E06 above L/2. This is exactly the N1 failure.

Evidence (exp/rb.cpp with NOISEMS):
- Burst = 200..500 ms of one extra pulse per period at a random phase (NOISY, no candidate, no reference refresh), then 100 ms of a regular extra pulse at ph 0.35.
- Trace (k = 4, ppr 1, 0.30 L, noise 200 ms, D 300 ms): pair at 4218 ms with reference age 300 ms, so refV 91211. After that the reading is AMBIG/STEP with e06 ~91200 for the rest of the run, and E07 fires at 5.60 s.
- new E07 per 40 offsets for 300..600 ms bursts:
  - ppr 1 at 0.30 L: 32/36/37/36
  - ppr 2 at 0.30 L: 35/37/37/37
  - 0.40 L: 0 (300 ms) and 27..39 (longer)
  - 0.49 L: 23..37 for D >= 500 ms
- Above L/2 a false E06 follows. Example: ppr 2, 0.55 L, noise 500 ms: 40/40 E06.
- orig: 0/40 (one case at 0.66 L: 1/40). old: 36..40/40.
- Totals of the noise lead-in grid (1200 runs): new E06 164, E07 466.

The same mechanism occurs with natural signals and with a mid-period lead-in:
- **Natural case: ppr 2, 0.49 L, ph 0.15, narrow extra pulse, 500/550/600 ms.** E07 in 3/40 each, 9 in total, against orig 0. The narrow pulse merges at the 20 us floor from time to time, so there is no candidate for about 400 ms. The pair then appears at a reference age of 502 ms and rule 1 applies.
- **Mid-period lead-in (exp/wv2.cpp, ppr 2, 0.30 L):**
  - 300 ms of extra pulse at ph 0.5 (a self-consistent 2 x train, no reference refresh, refAge 100/200/301) followed directly by 300 ms at ph 0.35: the pair arrives at refAge 401 ms, is not a contradiction, refV = 91203, E07 20/20.
  - 150 + 150 ms: E07 9/20.
  - 0.39 L, 300 ms ph 0.5 then 300 ms ph 0.2: E07 19/20.
  - Each half alone: 0/20 in new. orig 0/20. old 20/20.

So a burst of 300..600 ms in total trips E07 at 0.30..0.49 L. Order (b) forbids E07 for 300 ms bursts, and rule 5 sizes PAIR_HOLD_MS so that bursts up to 600 ms are released before LOSS_MS.

**Remedy prototype p2.** Treat a ratio of 1.8..2.2 against a VALID-derived reference as a contradiction regardless of age:
`return (k >= 1.8f && k <= 2.2f) || (k >= 1.6f && k <= 2.5f && !plausibleStep(v, refV_, nowMs - refMs_));`

Results with p2:
- policy_tests 78/0/4, including P18h (1.197 L).
- Noise grid: E06 164 -> 106, E07 466 -> 7.
- Short and long grids: 0 bad runs (natural case 0/40).
- fz10 (2400 cases): identical to new.
- isolated-B: 180/180 never.
- nb family: E06 688 -> 682, <= 1.05 L 455 -> 451.
- The mid-period lead-in cases above: 0/20.

p1 (contradiction at STEP2X_RPM_PS) gives the same grid result, but it is mutant H12 and P18h kills it.

### N1 rule 3 / H7 after pair - FIXED

- P18f fails on ed96678 (14 VALID rows at half speed) and passes on b0bfdd4. H17 is killed.
- Other "VALID < 0.75 x" checks found nothing that rule 4 does not explain:
  - my nb family (1200 cases) after B, all within the expected counts
  - fuzz 240/2400
  - all burst grids: 0 rows
- The H7 exemption is unchanged: P12g is identical on both headers.

### N1 item 6 - RIGHTLY_REJECTED

The order allows a description instead of a fix. The zone is ph 0.46..0.54, the same as orig.

At ppr 2, the edges of the zone are slightly worse than orig, because the pair flag forces ambiguity while cand is the self-consistent 2 x train. Fine scan, bad runs of 480:

| ph | new | orig |
|---|---|---|
| 0.46 | 117 | 113 |
| 0.465 | 131 | 121 |
| 0.535 | 130 | 121 |
| 0.54 | 110 | 105 |

See also new defect 4: item 6 combined with an established pair.

### N2 - RIGHTLY_REJECTED

The lead decided "no code change". P13d is now a FAIL-able pin and passes:
- 60k/80k at 42/50 us: all AMBIG, VALID 0, E06 value = 2 x.
- Ramp: E06 at 0.507 L.

The open_issues line for the docs owner is present.

## Attack focus results

### 1. E06 lost or late against ed96678

Verifier fuzz, 240 cases: the results match the engineer's notes exactly.

| Case | Before | After |
|---|---|---|
| 6 | 4.33 s | 4.57 s (146796 -> 155835 RPM) |
| 88 | 90380 | 154429 |
| 144 | 90474 | 156661 |
| 112 | E06 | E06 gone (truth max 0.76 L) |
| 76 | 153021 | unchanged |
| 230 | 86361 | unchanged |

The old output equals the verifier's fuzz_new.out byte for byte.

fz10, 2400 cases, against old:
- E06 missing: 0 where the truth reaches L; 4 where the truth never reaches L.
- 27 trips later, none of them later by more than 100 ms when the old trip was at >= L.
- 2 cases beyond 1.05 L where old was within: b5c178 (0.629 -> 1.062) and b10c53 (0.754 -> 1.051). In both, the old trip was a false trip.
- No E07 change.

fz10 against orig: b5c166 missing, 3 later.

nb family (1200 cases):

| Header | E06 | at <= 1.05 L | VALID < 0.75 x after B | VALID < 0.75 x while truth > L |
|---|---|---|---|---|
| orig | 158 | 116 | 517 | 443 |
| old | 722 | 485 | 231 | 188 |
| new | 688 | 455 | 269 | 222 |

**Blind first occurrence and repeats more than 700 ms apart: new defect 2.**
- ppr 2. Train A alone reads VALID at 0.5 x. B is visible only in windows of <= ~100 ms every >= 700 ms.
- new: E06 never (360/360), truth up to 1.51 L, blind for 1.4..3.3 s until the end of the run. The display reads VALID at half speed.
- old: trips in 304/360 at <= 1.18 L. orig: never.
- With windows >= 110 ms or a period < 700 ms, new trips again.

**Acceleration with a real persistent pair (blind mode 3, 600 cases, 20k..150k RPM/s): new defect 3.**
- Wide B: no E06 missing, at most one evaluation late.
- 96 cases trip beyond 1.05 L where old was within:

| Rate | new worst trip | old worst trip |
|---|---|---|
| 20k RPM/s | 1.088 L | 1.074 L |
| 50k RPM/s | 1.134 L | 1.103 L |
| 100k RPM/s | 1.216 L | 1.151 L |
| 150k RPM/s | 1.298 L | 1.195 L |

- Narrow B (filtered above ~180k, visible in one evaluation only): 48/600 E06 missing where old trips at <= 1.15 L. After the release a wrong VALID at 0.5 x appears while the truth is at 1.51 L. This follows from rule 4 as the lead wrote it.

### 2. Wrong VALID, state left behind by an episode, millis wrap

- **Wrong VALID at 0.5 x:** only in the rule 4 cases above.
- **Wrong VALID at 2 x after an established pair: new defect 4.**
- **State left behind (stale keptV_):** the code is safe. M18 shows that no test protects it (new defect 5).
- **Wrap:** millis/micros wrap at 4050/4300/4700/4900 ms around the bursts gives per-run results identical to no wrap.

### 3. False trips from bursts of 600 ms or less

Found:
- Noise lead-in + 100 ms pair. Total 300..600 ms, at 0.30..0.49 L: E07.
- 300 ms mid-period + 300 ms off-phase: E07 20/20.
- 150 + 150 ms: E07 9/20.

All have the same root cause as the open part of N1.

Two separated regular bursts (300 ms, gap 0.1..0.6 s, 500 ms, ph 0.2 then 0.40) give E07 19..20/20 with no wrong VALID. The occurrences span >= PAIR_FACT_MS, so they are treated as a fact. This falls under "recurring bursts may end in E06/E07" and is noted as information only.

### 4. Grids byte-identical, only P13c changed: CONFIRMED

- v1/v5/v7/v9e outputs are byte-identical between new and old.
- The new policy_tests run against both headers differ only in P13c: rise E06 8.56 -> 8.66 s, and E07 at 8.63 s now fires first.
- P12g, P11, P12i, P15e are identical.
- On old, P18a/b/j/c/f FAIL (73/5/4), so the new tests are real.
- rpm_tests rows are identical (49/0/1 on both).

### 5. Mutants

The engineer's ACCEPTED set:
- **H09, H19:** survive. On every grid I ran (noise, short, long, isolated-B, nb, fz10) they give results identical to new, so the acceptance reasons hold.
  - H09 is equivalent for a kept reference <= 200k.
  - H19 (VALID while pairHyp_ == 2) is practically unreachable, because STEP readings keep the reference at 2 x single.
- **V_S1, P02, R02, R03, R04:** this round does not change that code, and the reasons are consistent. I did not re-run them.

My own mutants M01..M25 (exported mutate.sh, MUTATE_JOBS=2, log `work/reverify-r2-fw-rpm/mutate_own.log`):

| Result | Mutants (killing tests) |
|---|---|
| KILLED (9) | M05 (P18h), M08 (P18c P18f), M09 (P18e P18f), M10 (P18c P18f), M13 (P18e), M15 (P18c P18f), M19 (P18a b j c f), M20 (P18l), M23 (P18c) |
| SURVIVED (16) | M01 live-reference check removed; M02 band from 1.3 x; M03 band up to 4 x; M04 band from 1.9 x; M06 first occurrence E06 on train a; M07 hypothesis kept when the reference dies; M11 kept reference only at the first occurrence; M12 keptMs_ = now; M14 release agreement up to 2.5 x; M16 release does not refresh refMs_; M17 kept-reference halving at one occurrence; M18 kept-reference halving always; M21 VALID-derived band 0.9..1.1; M22 hold 690; M24 fact 1000; M25 fact 600 |

M18 matters most (exp/later.cpp): a 300 ms burst at 60k, then a legitimate deceleration to 30k at 10k RPM/s from 6 s.
- new: 0 non-VALID rows after 6 s, no trip.
- M18: 36 non-VALID rows and a false E07 at 9.83 s.

### 6. Sim

112/112 in both builds.

## New defects

1. **MEDIUM - RpmV2.h 633-637 (contradicts) with 732-739.** The N1 lock-in is still reachable when the VALID reference is older than the DRPM_MAX envelope when the pair first appears.
   - Evidence: section N1 above.
   - Fix: p2. A ratio of 1.8..2.2 against a VALID-derived reference counts as a contradiction regardless of age. Alternatively, measure plausibility from the last refresh of the reference made while the signal was clean, and cap the elapsed time used.
   - p2 passes policy 78/0/4 and fz10 is identical to new.
2. **MEDIUM - RpmV2.h 732 (a single occurrence expires after PAIR_HOLD_MS) / 733-739.** This is a consequence of lead rules 2-3. If the real pair is seen only in short windows more than 700 ms apart, E06 never fires: 360/360, truth up to 1.51 L, while old trips in 304/360 at <= 1.18 L. The display reads VALID at half speed.
   - Fix options (lead decision):
     - Keep a longer memory of occurrences for the E06 decision when the pair value is >= 0.85 L.
     - Let an occurrence with a pair value >= 0.85 L arm the fast path.
     - Count occurrences within LOSS_MS instead of PAIR_HOLD_MS once the pair value is above the E06 arm level.
3. **LOW - RpmV2.h 733-737 (first occurrence is never E06).** A real persistent pair during fast acceleration trips one evaluation later. In 96/600 cases the trip is beyond 1.05 L where old was within: 1.095 vs 1.033 L at 150k RPM/s, 1.070 vs 1.036 L at 50k RPM/s, worst 1.298 L. With a narrow pair visible in only one evaluation, 48/600 E06 are missing.
   - Fix: as in 2. For example, let the first occurrence count for E06 when the pair value is >= L, or when it is a plausible step from the reference at STEP2X_RPM_PS.
4. **LOW - RpmV2.h 807 (VALID clears the established hypothesis) with 750 (reference at the pair value).** After an established pair (burst >= ~200 ms), a self-consistent 2 x train (extra pulse at ph 0.46..0.54) that starts within PAIR_HOLD_MS reads VALID at 2 x for its whole length. The true speed then reads STEP and E07 follows.
   - Grid (exp/wv.cpp, ppr 2, 64 cases x 20 runs): VALID >= 1.5 x of the truth in 32/64 cases (3224 rows). All low-speed runs trip E07 (640/640).

     | Header | VALID >= 1.5 x rows | Cases affected | Low-speed E07 |
     |---|---|---|---|
     | new | 3224 | 32/64 | 640 |
     | old | 6268 | 64/64 | 1248 |
     | orig | 0 | 0/64 | 0 |

   - Example: 60k, 300 ms ph 0.2, gap 0.5 s, 1.5 s ph 0.48. New shows VALID at 120k for 1.5 s and E07 20/20. orig shows 0.
   - p2 does not fix this.
   - Fix: while pairHyp_ == 2, a single train whose ratio to keptV_ is 1.6..2.5 is a pair occurrence (refresh pairOccMs_, stay ambiguous). It must not become VALID.
5. **LOW - tests/host/rpm (policy_tests.cpp P18*, mutate.sh).** 16 of 25 new-logic mutants survive. The most important is M18: a stale keptV_ halving produces a false E07 on a legitimate later deceleration and no test catches it.
   - Add pins for:
     - the later deceleration (M18 / M17)
     - the contradiction band edges at 1.6 / 2.5 x (M02 / M03 / M04)
     - the release band (M14)
     - the fact span (M24 / M25)
     - the hypothesis being dropped when the reference dies (M07)
     - the VALID-derived band (M21)

## Suites

| Suite | Result |
|---|---|
| Host `tests/host/run.sh` on the b0bfdd4 export | 3/3 suites: egt 30/0, rpm_tests 49 PASS / 0 FAIL / 1 INFO, policy 78/0/4 INFO (P11 P12i P15e P18i), sim 112/112 in both builds; 73.5 s (`work/reverify-r2-fw-rpm/host_all.log`) |
| CI-toolchain compile (core 3.3.11, --warnings all), default | rc 0, 1,228,455 B, 0 warnings |
| CI-toolchain compile, bench (OTA, placeholder password) | rc 0, 1,281,750 B (<= 1,290,000), 0 warnings (`fix/build/rv-r2rpm-{default,bench}.log`) |
| Own mutants | 9 killed / 16 survived; H09/H19 re-run, accepted |
| Experiment run totals | 33,600 short-burst; 22,400 long-burst; 1200 noise lead-in; 1200 nb; 240 + 2400 fuzz; 360 isolated-B; 600 acceleration; 1280 burst + mid-period train; wrap set |

Not run: the dashboard harness (excluded by the lead) and server checks (firmware-only group).
