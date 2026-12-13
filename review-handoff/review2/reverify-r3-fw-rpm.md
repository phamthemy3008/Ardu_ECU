# Independent verification - RPM module round 3 (a2e18de, SPEC A17 / order-r3-fw-rpm)

Verifier work dir: `fix/review2/work/reverify-r3-fw-rpm/` (exports `t_a2e18de`, `t_b0bfdd4`, `t_ed96678`, `full/`;
variant headers `v/<name>/RpmV2.h`; experiments `exp/`; outputs `out/`). Status log: `fix/notes/reverify-r3-fw-rpm.notes.md`.
Names: r3 = a2e18de, new = b0bfdd4, old = ed96678, p2 = the prototype the order names in R3-1.
Repository untouched (exports only, no git write command, no version bump). Every build and loop ran under `nice -n 10`, never more than 2 jobs.

## 1. Verdicts

| id | verdict | one line |
|---|---|---|
| R3-1 | PARTLY_FIXED | Above about 38.7k RPM the capped age works and r3 beats new and p2 there. At idle (0.20..0.25 L = 30.4k..38k) the noise lead-in still locks the reading and gives E07 in 88 % of runs at ppr 1 and ppr 2. p2 has 1 run in 960. At ppr 1 the cap is not needed (N16). |
| R3-2 | FIXED | a-d as ordered, and memory wrap / clear checked. The accepted consequence is now measured in trips per minute (section 4.1). Small side effect: the occV fast-path arming adds a rare false E06 below L/2 under dense burst noise (LOW, D-4). |
| R3-3 | FIX_INTRODUCED_DEFECT | 0 VALID >= 1.5 x on the wv grid, as ordered. Two new outcomes: (A) E06 is lost where b0bfdd4 tripped; this is the rule-4 release class, now reachable through R3-3. (B) A permanent LOST / E07 on a pair followed by an evenly spaced train. Both need a second pulse whose phase moves, so realism is low. |
| R3-4 | PARTLY_FIXED | Accepted M06/M12/M14/M16/K25 reasons checked; P18b/P18j changes are exactly as stated. But L3, L13 (lead), N1, N3, N5 and the idle speeds of P18m are not pinned (pins supplied: PIN3, PIN13). |
| a | FIXED | My own grid (structured bursts of 10-80 ms, 34 offsets) gives 0 E06, E07 or wrong VALID outside phases 0.46..0.54 at ppr 1 and at ppr 2 below L/2. At ppr 2 above L/2 outside the mid zone: E06 768 (accepted; shares as the engineer reported), E07 0, wrong VALID 0. In the mid zone at ppr 2 there are 27 + 19 E07, the same as b0bfdd4 and documented. ppr-1 mid-zone E07 drops from 1653 to 0. |
| b | PARTLY_FIXED | Met on the engineer's speeds (0.30/0.40/0.49/0.55/0.66 L: 1200 runs, E07 0). Not met at 0.20..0.25 L (842/960 E07), which is the idle band, below L/2 and inside the order's domain. |
| c | FIXED | The lead's harness numbers hold. The memory (osPair_) checks out: wrap-safe, cleared by fuel off, clearTrips() and reset(). |
| d | FIXED | The lead's harness numbers hold. acc2 (pre-existing) is r3 = b0bfdd4 in all 12 configurations. |
| e | FIXED | nb table reproduced: r3 692 / 455 / 269 / 222, new 688 / 455 / 269 / 222, old 722 / 485 / 231 / 188. 0 lost and 0 later than new. The 33 old-only cases match the engineer's list. |
| f | FIXED | wv grid: 0 VALID >= 1.5 x rows (new: 12,864); E06 320 / E07 960 (new 320 / 976). |
| g | FIXED | v1/v5/v7/v9e byte-identical to new. fz10 reproduced exactly: 0 missing where the truth reaches L; 3 later and 2 new, all as the engineer listed. |
| h | FIXED | Taken from the lead's run (fact a). Not rerun, as instructed. |

## 2. Suites

- Full export of a2e18de, `tests/host/run.sh`: 3/3 suites, 82 s, log `out/hostrun_full_a2e18de.log`.
  - egt replay: PASS
  - rpm_tests: 49 PASS / 0 FAIL / 1 INFO
  - policy: 92 / 0 / 4 INFO
  - sim: 118/118 default and 118/118 bench
  - A partial export without `LogFileFromSD` and `Docs/BringUp_Logs` makes the egt replay fail. This is an export artefact only.
- CI-toolchain compile of the sketch (full export, --jobs 1), 0 warnings in both builds. Logs: `fix/build/rv-r3rpm-default.log` and `rv-r3rpm-bench.log`.
  - default: rc 0, 1,228,979 B
  - bench (OTA + password flags): rc 0, 1,282,194 B (limit 1,290,000)
- Mutants
  - Pinned suite = repository policy_tests + PIN3 + PIN13, plus rpm_tests, per mutant. Log: `out/mymut.log`.
  - mutate.sh: not rerun, as instructed.
  - Dashboard harness and server check: not run (excluded).

## 3. Over-speed protection (attack 1)

### L3 (lead) - not equivalent, PROVEN
Mutant: the R3-3 branch without `pairOccMs_ = nowMs`.

Signal: `WA=0.20 WB=0.20 l3 121600 5.0 0.40 0.2 0.8 6.0 50000 200000` (ppr 2). A is visible alone; B appears at 40 % for 0.2 s, then at 50 % for 0.8 s, then is gone. The truth climbs at +50k RPM/s from 6.0 s.

| | at 6.1 s | E06 | E07 |
|---|---|---|---|
| r3 | LOST (STEP, E06 value 122,117, truth 126,614) | at 6.64 s (1.011 L) | - |
| L3 | VALID 61,058 (0.48 x truth) | never (truth reaches 1.32 L) | never |

On the grid (FROM_END=1, S1 0.6 / 0.8 L, D1 0.2 / 0.3, D2 0.4..1.2, 10 offsets), L3 has E06 in 0/160 runs and a wrong VALID in 160/160.

Property: occurrences, R3-3 ones included, must carry the episode to PAIR_FACT_MS. Otherwise rule 4 releases to the A-only kept under-read at half speed and E06 is blind.

Smallest kill test, PIN3 (`pin/pins.inc`, tPinPairThenEven):
- setup: ppr 2, the signal above, 3 offsets, fuel from 0.5 s, 1 ms loop jitter
- assert: no VALID <= 0.75 x truth after p2 + 0.05 s, and E06 at 0.99..1.05 L
- result: FAIL on L3, PASS on r3, new and old
- PIN3 also kills my N3 (R3-3 restarts the fact span).

### L13 (lead) - not equivalent, PROVEN
Mutant: the ppr-1 keep branch also clears `cand`.

Signal: `l13 91200 4.0 1.0 0.50 0.16 3`. This is ppr 1, qualified at 0.6 L, with an extra 16 % pulse at mid-period for 1 s from 4.0 s, which gives a self-consistent 2 x train.

| | E06 | E06 value |
|---|---|---|
| r3, new, old | +0.044 / 0.110 / 0.069 s | 182,371 (2 x truth) |
| L13 | none within the 1 s train; with a 2.5 s train, 2.0 s late, when the reference dies (RELOCK_MS) | 0 at every evaluation |

Property: the documented ppr-1 fail-safe. While ambiguous, E06 uses the higher self-consistent (doubled) train. This is the only protection if the kept reference was itself an under-read.

Smallest kill test, PIN13 (tPinDoubledPpr1):
- setup: burstRpm(0.6 L), base pulse 10 %, extra 16 % pulse at 50 % for 1 s from a0 = 4.0 + 0.033 k, 3 offsets
- assert: E06 in (a0, a0 + 0.2]
- result: FAIL on L13, PASS on r3, new and old

### D-1 (defect A): R3-3 plus rule-4 release loses E06 where b0bfdd4 trips
This uses the same l3 family with the occurrence span D1 + D2 < 800 ms (D1 0.2 / D2 0.4 and 0.6; D1 0.3 / D2 0.4; S1 0.6 and 0.8 L; 10 offsets each).

| | E06 | VALID <= 0.75 x while the truth climbs to 1.32 L |
|---|---|---|
| r3 | 0/50 | 50/50 |
| b0bfdd4 | 50/50 (about 1.011 L) | 0 |
| ed96678 | 50/50 (about 1.011 L) | 0 |

Why b0bfdd4 trips: it took the evenly spaced real B as VALID at the truth, which re-anchored the reference. When B vanished, A alone read as a halving, STEP x 2 followed, and E06 was correct.

Why r3 does not: r3 makes the even train an R3-3 occurrence and keeps keptV_ (the A-only under-read). After B vanishes, STEP x 2 holds for 700 ms, then rule 4 releases to VALID at 0.5 x.

Classification:
- Formally this is a rule-4 release case, which the lead accepted. It is newly reachable through A17 R3-3.
- Realism is low. It needs (1) ppr 2 with one magnet invisible, a state in which E06 is blind in every version anyway, and (2) a second pulse whose phase moves from unequal to even within 800 ms.
- r3 does not get worse than the state before the episode. It loses the accidental recovery that b0bfdd4 had.

Candidate N5 (an R3-3 occurrence makes the episode a fact: `pairSinceMs_ = nowMs - PAIR_FACT_MS`):

| | r3 | N5 |
|---|---|---|
| l3 grid E06 | some | 160/160 |
| l3 grid wrong VALID | some | 0 |
| repository suite, wv, mid, official noise grid, nb | - | identical to r3 |
| short pair 0.2-0.3 s then mid-period 0.2-0.4 s at 45.6k-70k, ppr 2 (inside acceptance (b)) | E07 0/480 | E07 474/480 |

So N5 trades D-1 for a failure of acceptance (b). This is a lead decision, not a free fix. No test pins either side today, which is why N5 survives.

## 4. False trips (attack 3)

### 4.1 R3-2 exposure at ppr 2 - trips per minute (own generator `exp/ex2.cpp`)

Noise model B: a stable-phase extra pulse per period, in bursts of uniform length 10..80 ms, at a uniform phase 0.10..0.90, with Poisson arrivals at rate lambda. Each run is 60 s on a healthy qualified engine; 10 runs per cell. The rate is first E06 per minute of exposure. Cells are r3 / new / old.

| speed | lambda 0.2/s | lambda 1/s | lambda 3/s |
|---|---|---|---|
| 0.55 L | 0.94 / 0.23 / 2.43 | 9.8 / 3.7 / 20.2 | 36.6 / 21.6 / 41.1 |
| 0.66 L | 2.59 / 0.37 / 3.04 | 9.5 / 6.0 / 19.7 | 34.9 / 17.6 / 35.7 |
| 0.90 L | 3.29 / 1.25 / 5.83 | 28.4 / 6.0 / 38.7 | 42.3 / 19.0 / 57.1 |
| 0.30 L | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |

- The number for the owner: with one 10-80 ms structured burst every 5 s at cruise, r3 gives about 1-3 false E06 per minute at ppr 2. b0bfdd4 gives 0.2-1.25 and ed96678 2.4-5.8.
- A per-burst model fits: P(trip) is about (D - 30 ms) / 100 ms. For D uniform on 10..80 ms that gives 0.18 per burst, so 2.1 per minute at lambda 0.2.
- r3 never exceeds ed96678. This is the accepted priority-3 price; the docs line should carry the per-minute figure, not only per-burst shares.
- Model G (EMI glitch groups of 1/3/5 pulses of 30 µs at random times, lambda 3 and 10 per s, 6 runs x 60 s, ppr 1 and 2, 0.30..0.90 L): 0 E06, 0 E07 and 0 wrong VALID on all three versions. Isolated glitches are harmless.

### 4.2 ppr 1: E06 / E07 not on b0bfdd4
- Model B at ppr 1: r3 is at or below new in every cell. Example at 0.66 L lambda 1: 2.90 vs 3.44 per minute. E07 at 0.30 L: r3 0/1/10 runs vs new 3/7/10.
- grid2 (49,300 runs per header): ppr-1 E06 is never higher on r3 than on new. No configuration has more E07 or wrong VALID on r3 than on new.
- Totals for r3 / new / old: E07 2051 / 5697 / 16069; E07 below L/2 37 / 1566 / 6120 (r3: all at ppr 2, phase 0.46 / 0.54); wrong VALID 14 / 117 / 247 (r3: all at ppr 2 mid zone and bursts >= 150 ms).

### 4.3 D-2: idle noise lead-in still gives E07 (R3-1 / (b) not met below about 0.26 L)

The test pattern is the order's own (b) pattern, P18m style: 200/300/500 ms of random-phase extra pulse, then 100 ms regular at 35 %. Each cell is 40 offsets x 3 noise lengths per speed. Speeds 0.20..0.25 L (30.4k..38k) cover the typical idle of a 152k-max turbine.

| version | ppr 1 E07 (0.20-0.25 L) | ppr 2 E07 (0.20-0.25 L) | first clean speed |
|---|---|---|---|
| r3 | 420/480 | 422/480 | 0.26 L |
| b0bfdd4 | 424/480 | 423/480 | none up to 0.28 L |
| ed96678 | 439/480 | 465/480 | none |
| p2 | 0/480 | 1/480 | - |
| N16 | 0/480 (0.20-0.28 L: 0/840) | = r3 | - |

- With a regular phase of 50 % (an evenly spaced doubling) the picture is the same: r3 has 403/480 at ppr 1 and 0 at 0.26 / 0.27 L.

Trace, r3 ppr 1 0.23 L k1 (`rb 1 0.23 0.35 400 2`, NOISEMS 300):
- 4.2-4.4 s: NOISY, and the reference ages to about 400 ms.
- 4.5 s: the pair at 2 x (69.9k) is checked with the age capped at 250 ms. The allowed rise of 37.5k covers 35k, so it is not a contradiction. The value is ambiguous and extends the reference to 2 x.
- From 4.6 s: the clean train is 0.5 x the reference, so STEP x 2 follows. Each STEP evaluation extends the reference again.
- The lock-in never ends, and E07 trips at 5.62 s.

Assessment:
- Pre-existing, and not introduced: r3 is at or below b0bfdd4 everywhere.
- But the order asked R3-1 to beat p2 on the acceptance numbers, and p2 clears this band.
- The engineer's docs line ("a doubled pair is still taken as a reachable step when the reference is below about 38,700 RPM") does not say that the consequence is E07 at idle.
- The repository pin P18m only covers 0.30..0.66 L.

Candidate N16: in contradicts(), treat 1.8..2.2 x as a contradiction regardless of age at ppr 1 only. The nb argument for the cap (a real B appearing over an A-only under-read) exists only at ppr 2.
- Clears idle at ppr 1.
- fz10, v1/v5/v7/v9e and the official noise grid are byte-identical to r3.
- PIN13 passes. Only P18u fails, because it pins the cap at ppr 1 ("aged 40k 1.85 x: pair value").
- Cost on real acceleration across a noise gap (`exp/gap.cpp`, 720 runs): E07 499 vs r3 492 vs new 479. All extra runs are in configurations that already trip in 17-19 of 20 runs.

At ppr 2 the conflict with (e) is genuine: p2 loses 5 nb E06 cases. The lead must choose, and should be given these numbers.

### 4.4 D-3 (defect B): pair, then an evenly spaced train, gives LOST and E07 for ever
Setup: ppr 2 with B real; B at 40 or 44 % for 200 or 400 ms, then evenly spaced for ever (`l3 S1 5.0 0.40|0.44 0.2|0.4 -1 99 0 S1 10`, S1 0.45 / 0.6 / 0.8 L).

| | E07 |
|---|---|
| r3 | 120/120 |
| N5 | 120/120 |
| b0bfdd4 | 0/120 (VALID at the truth) |

Cause: pairHyp_ stays at 2. Every evaluation is an R3-3 occurrence that refreshes the hold and extends the reference, so neither the hypothesis nor the reference ever ends.

E06 still works, because the ambiguous value equals the truth.

This is the direct cost of R3-3's "only a measurement that agrees with the kept reference may end the hypothesis". Like D-1 it needs the second pulse's phase to move, so realism is low. A bound would trade it against (f), which is a lead decision.

If B is evenly spaced from the start, all three versions give E07 through the pre-existing upStep rule.

### 4.5 D-4: occV fast-path arming adds a rare false E06 below L/2
Signal: `ex2 B 2 0.45 0 0 10 1 1 30 60 60 10 80`, run k 6, a healthy engine at 68.4k (0.45 L). r3 trips E06 at 37.85 s with 225,564 RPM (3.3 x truth). b0bfdd4 and r3 without the occV line (NXo) do not trip; r3 without the memory trip (NXm) still trips.

The cause is an occurrence whose pair value is >= 0.85 L at a truth of 0.45 L. It arms the fast path, whose neighbour sums over-read.

Rate at 0.35..0.49 L, ppr 2, model B (40 runs x 60 s per cell):

| | runs with E06 | rate |
|---|---|---|
| r3 | 114 | 0.28 / min |
| NXo | 110 | about 0.27 / min |
| b0bfdd4 | 110 | - |

So R3-2 adds +4 runs (about +0.01 per minute). The remaining 110 are pre-existing in every version (dense bursts of lambda >= 1 per s at 0.45-0.49 L).

LOW. It violates priority 2 only under dense burst noise. Suggested guard: arm from occV only while the fast-path neighbour sum stays within about 1.3 x of occV, or document it.

### 4.6 acc2 (pre-existing claim) - confirmed
- r3 equals b0bfdd4 in all 12 configurations: 30k RPM/s with a gap of 600 gives E06 in 5/10; 50k RPM/s gives E06 5 and E07 5/2.
- ed96678 is worse: E06 6/10 and E07 6/10 at every rate, 20k included.
- 30k RPM/s is a realistic turbine acceleration, so this is a docs line (already in the engineer's open_issues), not an order.

## 5. Wrong VALID / state left behind (attack 2) - my state mutants

| mutant | change | result | analysis |
|---|---|---|---|
| N1 | R3-3 without `ambig = true` | SURVIVES | Not equivalent. wv2 ppr 2, S 45k/60k/100k, ph1 0.35, D1 0.3, gap 0.1, ph2 0.48, D2 3.0 s: about 220 VALID >= 1.5 x rows per 20 runs (r3 0). The reference is not refreshed, dies after 2 s, the hypothesis is dropped, and the reading is VALID at 2 x. Kill test: P18r with D2 = 3 s. Display only: E07 at 1.5 s in both. |
| N2 | R3-3 + keepRef | killed by P18e | |
| N3 | R3-3 restarts pairSinceMs_ | killed only by PIN3 | Same family as L3. |
| N4 | R3-3 refreshes keptMs_ | survives | Equivalent below about a 180k reference (same argument as M12). |
| N5 | R3-3 = fact | survives | Candidate fix; see D-1. Kill test: short pair plus mid-period at < L/2 must give no E07. |
| N6 | keep branch refreshes refMs_ | survives | Differs only for ppr-1 doubled trains > 2 s (a stale reference is kept alive). No E06 loss found. |
| N7 | keep = occurrence | survives | A doubled train followed within 700 ms by a pair establishes: more lock-in / E07, no E06 loss. |
| N8 | keep drops refValid_ | killed by P18m, P18s | |
| N9 | first occurrence not in the memory | killed by P18n, P18o | |
| N10 | occV line keeps fastMul_ | survives | Fail-safe direction only: a STEP x 2 in the same evaluation could double the fast path. Not demonstrated. |
| N11 | fastOnA_ = candOnA | killed by P18o, P18p | |
| N12 | occV without fastPair_ | killed by P18m, P18o, P18p | |
| N13 | pairV for every pair | survives | Fail-safe only: adds memory trips when the single candidate is already > L. |
| N14 / L14 | memory variants | equivalent | The trip latches; osPair_ is cleared by fuel off, clearTrips() and reset(). |
| L12 / L15 | lead's mutants | killed by P18e / P18p | |

## 6. The engineer's claims (attack 4)

- v1/v5/v7/v9e: r3 is byte-identical to new, and my "new" output equals the engineer's.
- fz10, r3 vs new:
  - 0 missing where the truth reaches L; 1 missing below L (5,80).
  - 3 later: (2,167), (4,10) and (7,201). All three were false ppr-1 trips on new; r3 now trips at about 1.01 L.
  - 14 earlier, and 2 new trips (1,179 at 1.185 L; 9,26 at 1.280 L).
- fz10 vs old: 0 missing where the truth reaches L; 26 later; 1 beyond 1.05 L (b10c53, a false trip on old).
- nb: the table in section 1 and the 33 old-only cases match the engineer's list.

## 7. Tests and accepted mutants (attack 5)

The accepted reasons are correct:

| mutant | reason |
|---|---|
| M06 | candOnA is used only through fastOnA_. The occV line overrides it whenever it arms, otherwise the fast path is not armed. |
| M12 | Equivalent below about a 180k reference. |
| M14 | R3-3 takes 1.6..2.5 x first, and keptV_ > 0 is guaranteed. |
| M16 | The same evaluation is VALID and sets refMs_. |
| K25 | 'ack' is refused while fuel is on (sketch line 2536), and fuel-off update() clears osPair_. |

P18b / P18j changes:
- only E06 is allowed, only at ppr 2, only above 0.5 L, and only within [b0, b1 + 0.15] (P18b) or within 0.2 s of a burst start (P18j)
- P18b adds share caps of 0/0/5/30/60 %
- nothing else was loosened

Gaps (D-5):
- L3 and L13 survive the repository suite. Add PIN3 and PIN13.
- N1 and N3: add P18r with a 3 s mid-period train, and PIN3.
- N5: add a short pair plus mid-period below L/2 that must give no E07.
- Add 0.20 / 0.23 / 0.25 L to P18m's speed list. It then fails on r3; this is the pin for D-2.
- P18u must change if N16 is adopted.

## 8. Sim (attack 6)
- sim is 118/118 in both builds on the full export of a2e18de.
- The public interface is unchanged: the diff touches only RpmV2.h and the rpm tests.
- I did not diff the sim traces against b0bfdd4. Pass/fail is unchanged.

## 9. R3-1 as implemented - judgement and cost

The cap (PAIR_AGE_MS = 250 ms for 1.8..2.2 x), the band widened to 4 x, and the ppr-1 keep branch do what they say above about 38.7k RPM:
- Noise lead-in at 0.30..0.66 L: E07 0.
- The mid-period lock-in at ppr 1 is gone from 0.26 L up.

The cost is that below 37.5k (150k RPM/s x 0.25 s) a doubling is still "reachable". That band is exactly the idle band, where D-2 gives E07 in about 88 % of noise lead-ins, at both ppr settings. The cap was chosen for the ppr-2 nb cases (C >= 218 ms). That reason does not apply at ppr 1, where N16 removes the idle E07 at no measured E06 cost.

Recommendation:
- ppr 1: use the age-independent band (N16) and update P18u.
- ppr 2: give the lead the trade-off between 5 nb E06 cases with p2 and idle E07 of 422/480.
