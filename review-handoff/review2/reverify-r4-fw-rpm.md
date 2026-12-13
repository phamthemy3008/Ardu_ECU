# Re-verification of RPM round 4 (r4-fw-rpm), commit 85a7fe9

Verifier: independent subagent. The repository was not modified (no edits, no git write commands).
Work directory: SCR/fix/review2/work/reverify-r4-fw-rpm
(called W below). Working notes: W/NOTES.md.

Variants: W/v/r3/RpmV2.h = `git show a2e18de:.../RpmV2.h`; W/v/r4/RpmV2.h = 85a7fe9. cmp confirms
the working tree equals 85a7fe9 and both files equal the engineer's v/r3 and v/rep.
W/v/J06 = r4 without the `ppr_ == 1u` condition (instrument sensitivity check). The mutants B01..B09,
J01..J07 and K06 were rebuilt in W/v/ by W/mkmut.py from the text edits in mutate.sh.
All builds: `nice -n 10 g++ -O2` (W/b.sh), at most 2 jobs.

Not run, per the lead: the arduino-cli compile, the dashboard harness, the server check, the full
tests/host/rpm/mutate.sh. The lead's own reproductions (run.sh green, sizes, the full mutant pass) were not repeated.

## Q1. ppr 2 is bit-for-bit unchanged: PROVEN

- W/exp/dd.cpp is a differential random driver. It has 5 families (noise, burst, acceleration, fuzz,
  idle doubling). L is chosen at random from 152k/100k/60k/40k. It varies the minPulse floor
  (20..250), the pulse width (0.04..0.40), loop jitter (0/1/3 ms), pulse-loss windows and the signal
  going away. It hashes every 100 ms row and the per-ms observables.
- ppr 2: 40,000 runs (seeds 1 and 2, 5 families x 4000). r3 and r4 produce byte-identical output
  (cmp of the files).
- Sensitivity check: J06 (the band applied at every ppr) differs in 1897 of 20,000 runs, so the
  instrument does detect changes.
- The idle grid at ppr 2 is identical: E07 628 and 7, wrongV 7, in both headers.
- The accepted mutants B08 and B09 are identical to r4 in 20,000 ppr-2 runs each, in normal and in
  CLR mode.

## Q2. ppr 1, safety direction

60,000 dd runs (seeds 1-3) were made at ppr 1. 5181 of them differ between r3 and r4.

### E06 (over-speed)

- **Missing E06 where the truth reaches the limit: 8 runs.** All 8 are unmeasurable (pulse width
  below the floor). In those 8 runs r3's E06 was a false trip at half speed.
- **False E06 where the truth never reaches the limit**, r3 -> r4 (removed / new):

  | Limit | r3 | r4 | Removed | New |
  |---|---|---|---|---|
  | 40k | 1262 | 1158 | 104 | 0 |
  | 60k | 982 | 932 | 50 | 0 |
  | 100k | 789 | 775 | 15 | 1 |
  | 152k | 685 | 681 | 4 | 0 |

  The one new false E06 is s1 fam 4 run 1153, L100k: value 109091 while the truth is 54552.
- **Fair latency comparison (CLR mode).** Trips are cleared before the truth crossing.
  - 12,064 crossing runs: r4 is later in 61, earlier in 6, missing in 0.
  - r4 is later by more than 100 ms in 2 runs, and by exactly 100 ms in 1 run:
    - s2 f0 r2722, +640 ms. r3's advantage came from its 2x lock-in over-read. r4's reading was
      correct, and noise covered the crossing.
    - s1 f3 r1629, +176 ms, L60k. An established pair (kept 25.4k), then a real acceleration whose
      1.65x reading is classed as an occurrence, plus 17 % random loss. Acquisition fails, and the E06
      value is 0 for 2 evaluations.
- **Targeted experiment W/exp/est.cpp.** A pair at idle, then an acceleration to 1.1 L with random
  pulse loss p; 5760 runs.
  - r4 is later in 18 runs (10 of them by more than 100 ms), earlier in 8, missing in 0.
  - Worst case: `W/v/<v>/bin/est 60000 0.25 1.0 1.0 50000 0.2 4 0.68`, offset k=1:
    **r3 35 ms, r4 1044 ms**.
  - Mechanism, from the trace (W/exp/estt.cpp):
    - r4 establishes the pair (hyp 2, kept 15k).
    - The real acceleration's first reading, 29.9k = 2 x kept, is an occurrence, so it never becomes VALID.
    - With 20 % loss, acquisition fails, and the E06 value is 0 for about 1 s while the truth is
      above the limit.
    - r3 had its reference at 2x and became VALID by coincidence.
    - E07 does not catch this, because the engine is not qualified at idle.
  - Context: this weakness is mostly pre-existing.
    - r3 already has 186 runs of 3708 measured that are more than 1 s late; r4 has 188.
    - In both headers 2052 runs have no E06. Most are the unmeasurable L152k rows (width 0.10 with floor 40).
    - Late by more than 100 ms, by loss rate (r3 / r4): p0 458/458, p0.1 592/598, p0.2 798/804,
      p0.3 1010/1010.
  - So r4 adds a small number of cases, at low limits, with pulse loss after an established pair.

### Wrong live reference and dropouts

- Half-rate or double-rate trains, mid-run or from start-up (W/exp/half.cpp, modes 0-3, 8640 runs):
  identical.
- Gap with dropout instead of noise (W/exp/gapd.cpp, 3000 runs): identical.

### gap.cpp (the engineer's E07 492 -> 499)

- 720 runs. E07 492 -> 499 is reproduced, in exactly the 7 runs the engineer listed.
- E06: none in either header in all 720 runs. Every other per-run line is identical.
- **Correction to the engineer's explanation.** In the 5 runs I traced (W/exp/gapt.cpp), the first
  candidate after the gap is not a pair formed by noise. It is the **real accelerated speed**
  (for example 66.1k while the truth is 65-73.5k).
  - It is a self-consistent ambiguous train, which takes the ppr-1 `!e.ok` path (RpmV2.h about line
    762) with hyp 0.
  - r3 judged it reachable (because of the age cap) and extended the reference.
  - r4 calls it a contradiction and keeps the old reference. Then upStep applies, and the reading
    stays non-VALID until the reference dies 2 s after the last VALID. E07 follows at about 5.62 s.
- The same mechanism appears in dd s1 fam1 run 3993.
  - A real 21.2k -> 43.6k jump (x2.06) after a noise burst stays AMBIG for about 0.6 s longer in r4
    (until about 4.1-4.3 s, where r3 was VALID at 3.7 s).
  - Qualification therefore comes after the signal is gone (6.06 s), so there is no E07 in r4.
  - During AMBIG the E06 path value tracks the truth (43604), so the over-speed protection is unaffected.

### Other dd measures

- **New E07 while the signal is present: 36, against 163 removed.**
  - 31 are runs where r3 never qualified (r3 was locked; r4 qualifies correctly).
  - 1 had E06 already latched.
  - 4 are runs where both qualified: 3 real x1.8-2.1 accelerations at 130k RPM/s after a noise burst
    (the gap mechanism above), and s2 f1 r1916, where r4 refused r3's wrong 2x VALID.
- **Wrong-VALID rows (more than 25 % off).** More rows in 168 runs, fewer in 247. These are mostly 1-3
  rows of tracking lag in fast speed changes (ratio 0.6-0.7 or 1.3-1.8), plus half-rate rows during
  loss of every second pulse.
  - No run showed a sustained 2x VALID created by r4.
- **VALID after the signal is gone:** at most 1 row in both headers (normal latency).
- **E07 after the signal is gone.** Among runs qualified before the signal was gone:
  - Latency: r3 4708 runs, max 2.001 s; r4 4753 runs, max 2.004 s. p99 is 2.0 s in both.
  - In the 10 runs where r4's E07 is later than r3's, r3's earlier E07 came from a false loss of
    VALID before the signal went away (r3 lastV well before tGone). r4 stayed VALID until tGone and
    then tripped with normal latency.
  - Removing that false loss is not a regression.

### Starter ramps, sweep and idle grid

- Ramps (W/ramp.sh): fam 1 (60 runs), fam 2 (360) and fam 4 (1080) are identical.
- fam 3 (1200 runs): 28 differ; 27 are better and 1 is worse (LOST 0.8 -> 1.0 s).
- fam 5 is new: a fixed-phase pair per burst, 1200 runs.
  - 94 differ: 82 better and 4 worse. The 4 worse are 1 new E07 (k34: r4 qualified while r3 was
    locked from 3.4 s, a pre-existing pair-burst lock at 40k), 1 extra wrong5k row and 2 longer LOST
    stretches.
  - E07 total: r3 7, r4 8. E06: 0 in both.
- Sweep at ppr 1 (rb noise lead-in at 0.10..0.95 L, 35/50 %, 4080 runs; ex2 models B/G at 0.10..0.90):
  149 of 192 lines are identical, and all 43 differing lines are better or equal in r4. Lines with
  fr >= 0.30 are identical.
- Idle grid (acceptance a), reproduced:
  - ppr 1, 35 %: E07 627 -> 0. ppr 1, 50 %: E07 601 -> 0.
  - E06 0, wrongV 0; worst time back to VALID 0.78 / 0.23 s.
  - ppr 2 identical (628 and 7).

## Q3. False trips at ppr 1

Overall, false trips go down:

- False E06 in total: 3718 -> 3546 (see the table above).
- E07 with the signal present: 163 removed, 36 new.

The one new false E06 is s1 fam4 run 1153 (L100k): value 109091 while the truth is 54552.

## Q4. Tests

Method: W/tv.sh runs the repository's policy_tests against W/v/<variant> with RPM_POLICY_ONLY. The
groups run were noiseIdle, midTrain, bandEdges, episodePins, ppr2Limits and accelPair.

- **r4:** 13 PASS, 0 FAIL, 3 INFO.
- **r3:** fails P18m1, P18m2 and P18u. The P18u rows that fail are: fresh 12k 2.0x, aged 40k 1.85x,
  aged 20k 1.85x, aged 20k 2.15x.
- **Kill matrix:**

  | Mutant | Failing checks |
  |---|---|
  | B01, B04 | P18aa |
  | B02 | P18ab |
  | B03 | P18r2 |
  | B05 | P18ac |
  | B07 | P18ad |
  | J01 | P18m1, P18m2, P18u |
  | J02-J05 | P18u |
  | J06 | P18u2 |
  | J07 | P18m1, P18m2, P18u, P18u2 |
  | K06 | P18u2 |
  | B06, B08, B09 | none (pass) |

  P18q (tLatePins) was not included in this subset.
- **INFO counts match the notes:**
  - P18ae: 12 runs, E06 0, VALID <= 0.75x in all 12.
  - P18af: 24 runs, E07 24, VALID 0, E06 24 (worst 1.013 L).
  - P18ag: 360 runs, E07 314.
- **Changed assertions.** The only existing assertion that changed is the P18u row "aged 40k 1.85x",
  from pair value to occurrence. This is correct under R4-1, because r3 judged that row reachable.
  The noiseRun default ph=0.35 and the stageRun default ppr=1 behave the same as before. No assertion
  was loosened.
- **Accepted mutants.**
  - B08 and B09: identical to r4 in 20,000 ppr-2 runs each. They are fail-safe/equivalent there.
  - **B06 is not harmless.** dd seed 1, ppr 1, against r4: 346 runs differ.
    - fam4 run 2236: 0 -> 3 VALID rows at 2x (57389 while the truth is 28694). The trace shows the
      mechanism: the old reference is refreshed, so it never dies, and an evenly spaced lead-out is
      then accepted as VALID at 4.29x of the old reference.
    - fam4 run 413: 5 -> 7 wrong VALID rows.
    - E06 is later after the crossing in 3 runs: +136 ms (fam3 run 1823, L40k), +30 ms and +11 ms.
    - 2 new E07.
  - So the notes' reason for accepting B06 ("no wrong VALID was found") is contradicted. No pin test
    catches B06.

## Q5. Header comments

- The limits a/b/c/d are stated in the header, and they match their INFO rows.
- The rationale on contradicts() says the always-on ppr-1 band applies because "there the pair value
  is the over-read". But contradicts() is also applied, on the ppr-1 `!e.ok` path (about line 762), to
  a self-consistent single train. That train can be the real speed after a fast x1.8-2.2 acceleration
  across a gap.
- The consequence (non-VALID until the reference dies; E07 when qualified; qualification delayed;
  E06 value unaffected) is stated only in the notes' open_issues, not in the header.
- The limit about an established pair delaying E06 under pulse loss (the est case) is not mentioned anywhere.

## Verdicts

| Decision | Verdict | Basis |
|---|---|---|
| R4-1 (ppr-1 band always a contradiction) | FIXED | Target met: idle E07 627/601 -> 0; ppr 2 bit-identical in 40k runs; false trips down. Side effects are listed as new defects (low). |
| R4-2 (limits documented, INFO rows) | FIXED | The INFO counts reproduce exactly and the header states limits a-d. One rationale gap is listed as a nit. |
| R4-3 (tests / mutants) | PARTLY_FIXED | Every new check kills its target, and the P18u row change is correct and the only one. But accepted mutant B06 produces wrong 2x VALID rows and a later E06, so its acceptance reason is false and there is a test gap. |

## New defects

1. **Low.** RpmV2.h contradicts() (the ppr-1 line) together with the occurrence path and the `!e.ok`
   path. At ppr 1, a real x1.8-2.2 speed step is not believed after a gap or after an established
   pair.
   - E06 can be delayed by up to about 1 s with pulse loss at low limits:
     - est: 18 later / 8 earlier / 0 missing out of 5760 runs; worst 35 -> 1044 ms; 186 -> 188 runs
       more than 1 s late.
     - dd: +176 ms in s1 f3 r1629.
   - Qualification is delayed, and E07 comes when the reference dies (gap 7 runs; dd 3 runs).
   - Suggested fix: when ppr 1 and the stream is clean and stays self-consistent at the new rate for
     longer than PAIR_FACT_MS, let the reading through (end the occurrence / allow a reference
     handover), instead of waiting RELOCK_MS. At least document it and pin the est case as INFO.
2. **Low.** mutate.sh accepts B06 with a reason that is contradicted. Suggested fix: add a pin test,
   for example idle doubling where the old reference must die and an evenly spaced lead-out must not
   be VALID at 2x (dd fam4 seed 1 run 2236 pattern), and then remove B06 from the accepted list.
3. **Nit.** The rationale comment on contradicts() leaves out the path-762 real-speed case and its
   consequence. The engineer's gap explanation ("a pair formed by noise") is inaccurate: it is the
   real accelerated train.
