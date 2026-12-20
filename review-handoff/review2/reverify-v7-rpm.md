# Independent verification v7-rpm - RPM header comment and policy rows (state 7e12dfd, against feb4640)

Work directory: `SCR/fix/review2/work/reverify-v7-rpm/` (= WD below). Trees extracted with `git archive`: `WD/feb4640/`,
`WD/7e12dfd/`, `WD/mix/` (tests of feb4640 + header of the tip). Own drivers: `WD/src/hunt.cpp` (copy of the distRun
generator with options: pair phase, noise width relative or fixed, noise start / end / on-off pattern, loop jitter,
seeds 100+ so that no train of a row is reused), `WD/src/p07.cpp` (P07c / P07d blocks with parameters),
`WD/src/mut.py` (own mutants of the header), `WD/src/e06zero.cpp`. Outputs in `WD/out/`, mutant outputs in `WD/mut/`.
All loops ran with `nice -n 10` and at most 2 jobs.

## V7-0 - RpmV2.h is a comment-only change against feb4640

Method (own): `g++ -fpreprocessed -dD -E -P -x c++ RpmV2.h` (comments removed, no macro expansion) on both versions:
701 lines each, byte-identical (md5 06b8a2c3604b1e16f6f4042ca68d116a for both). Second method: the objects of
`rpm_tests.cpp` and `policy_tests.cpp` of feb4640 built with the flags of `run.sh` (`-O2 -Wall -Wextra -Werror -Wshadow`)
once against the feb4640 header (`WD/feb4640`) and once against the tip header (`WD/mix`): both `.o` files byte-identical
(rpm_tests.o md5 6540734511cf..., policy_tests.o md5 cc86de834...; `WD/v0/`).

Verdict: FIXED (the header code is identical; only comment lines changed).

## V7-1 - the changed comment text (RpmV2.h lines 38-58 and 82-104)

Every sentence with a behaviour or a number was checked against the code, against the row the notes name for it
(printed rows of `WD/out/pt_tip_2.txt`) and, for the ones below, against own grids (`WD/bin/hunt <mode> 2`; every run
of these grids uses seeds that no row uses, loop jitter 1 ms unless stated).

(a) State after an established pair. Code: after a pair of PAIR_FACT_MS or longer the step check compares each value
with `refV_` renewed at 2 x the previous value against 0.40..0.625, i.e. 0.8..1.25 x the previous value - as written.
Row P18av: every number of the comment is printed there (22.5k: 48 / 48 and up; 20k: 38 / 48; 15k and below 0; +100k:
10 + 17 + 31 = 58 of 96 at 35k / 37.5k / 40k; +150k: none up to 40k; E06 0.51..0.54 / 0.52..0.56 x; first VALID up to 8.3 x;
39 / 63 / 90 ms; none missing). Own grid (`WD/out/m_pair.txt`, `m_pair_pz.txt`; 25,380 runs: pair pulse at 0.55 /
0.68 / 0.80 of the period, clean train 0.5 / 1 / 3 s, limits 60k..152k, idle 10k..60k in 1.25k steps, rates 30k..150k
RPM/s, 4 offsets, no loss):
- +50k RPM/s: held in every run from 22.5k for the pair phases 0.55 and 0.68; with the pair pulse at 0.80 of the period
  and limit 152k (real pulse 20 % wide) never held (12 runs per idle level; from 55k only this limit fits, 0 of 12).
  20k: 98 of 180 (P18av 38 of 48); 17.5k: 44 of 180 (P18av 9 of 48); 16.25k and below: none. +100k: 35k / 37.5k / 40k
  hold in 33 / 56 / 88 of 144 / 108 / 108. +150k: none up to 48.75k. +30k (not in the comment): held from 11.25k on.
- E06 while held: 0.50..0.58 x the limit (0.51..0.58 at +50k) against "0.51..0.56 x".
- First VALID up to 8.3 x the idle speed at +150k (same as the row). E06 after the crossing at most 39 ms at +50k, 66 ms
  at +100k, 95 ms at +150k (row: 39 / 63 / 90); none missing in any run.
So the statement holds in kind and is fail-safe where it differs (a held state trips E06 early, at about half the
limit; a run that leaves it trips on time); "every run" from 22.5k and "0.51..0.56 x" / "90 ms" are the values of the
P18av grid, slightly wider on mine (not held for one pair phase at one limit; 0.50..0.58 x; 95 ms).

(b) Pair + loss, noise that ended. Rows P18ar / P18as: every number of the comment printed there (3652 ms -> 3.7 s,
none 0; 30 %: > 2 s 145, none 10, 6170 ms; 40 %: none 238 of 768; P18as 40 %: > 1 s 8, none 2 of 1728, 5749 ms; 30 %:
2766 ms; loss alone 691 ms). Own grids (`WD/out/m_loss.txt`, `m_ended.txt`):
- pair 1 s at 0.12..0.35 x the limit (60k / 80k / 120k / 152k), +50k RPM/s 0.5 / 1 / 2 / 3 s after the pair, 24 offsets,
  1920 runs per level, window 6 s: 20 % - later than 2 s 19, none 0, worst 4190 ms (comment: up to 3.7 s); 30 % - none
  41, worst 6227 ms; 40 % - none 632 (33 %; row 31 %), worst 6277 ms.
- noise that ended (modes one / half / three per period, 1 s), then loss, rise 0 / 0.05 / 0.1 / 0.3 / 1 s later, 1200
  runs per mode and level: loss alone worst 160 / 306 / 588 ms at 20 / 30 / 40 % (comment: at most 0.7 s at 40 % - holds);
  after noise, 40 %: later than 1 s or none 18 / 9 / 25 of 1200 (1.5 / 0.8 / 2.1 %; P18as 0.6 %), worst 5077 ms, none
  within 6 s 10 / 6 / 12; 30 %: worst 2438 ms.
Holds ("usually", "rare runs", "several seconds late or absent"); the 20 % maximum is 4.2 s on my grid (3.7 s is the
P18ar grid).

(c) E07 rule against `evaluate()` (lines 904-919): the run counts while `qualified_` and the state is LOST_NOISY or
NO_SIGNAL, starts at the first such evaluation (`lostSinceMs_ = nowMs`), trips at a later one with
`nowMs - lostSinceMs_ > LOSS_MS` (1500), any other evaluation ends it (`else lostRun_ = false`); the fast rule counts
`qualified_ && state_ != VALID && edgesGo && lastValid_ >= 0.85f * maxRpm_` and trips at `lostFast_ >= 2`. STALE needs
the previous state VALID or STALE (line 848), so "a VALID or STALE evaluation ends the run" = "a VALID one ends it".
The sentence "at the first LOST_NOISY / NO_SIGNAL evaluation more than 1.5 s after the first one of an uninterrupted
run of them" is exact. Holds.

(d) E06 value 0. The code (lines 873-880) gives 0 in a non-VALID evaluation when it is stormed or `cand == 0`, unless
the ppr-2 occurrence value (`occV >= 0.85 x limit`) applies. The listed cases are all 0 (stormed; no candidate; ppr-1
first occurrence: `cand` replaced by the single value, 0 without a self-consistent train). One case is not named in the
list: at ppr 2 the first occurrence of a contradicting pair with no self-consistent single train and a pair value below
85 % of the limit. Demonstration (`WD/src/e06zero.cpp`, `WD/bin/e06zero 60000 0.60 0.20 160000 2`): ppr 2, one pulse per
revolution at 60,000 RPM (read VALID 30,000), from 6.0 s a second pulse at 0.60 of the revolution: the evaluation at
6.10 s is LOST_NOISY, shape PAIR, ambiguous, E06 value 0; from 6.20 s the value is 60,000. The parenthetical "(at ppr 2
the pair value then counts when >= 85 % of the limit, above)" implies it, and it cannot hide an over-speed (below
85 % the pair value is below the limit; above it `occV` counts). Precision nit only; no listed case gives a non-zero
value.

(e) Qualified engine, continuing noise. Own grids (`WD/out/qual*.txt`; mode `qual`, generator = distRun with more
options; every run qualified at idle >= 31,000 RPM before the noise; cut = first E07 or E06 after the crossing):

| grid | runs | missing | later than 1.5 s | latest cut |
|---|---|---|---|---|
| noise starts during the rise at 0.3..1.0 x the limit; limits 60k / 80k / 100k / 120k / 152k, idle 31k / 38k / 45k, shares 5 / 10 / 20 / 25 / 30 / 50 / 100 %, +20k..+200k RPM/s, width 8 % / 60 us / 100 us, 6 offsets | 75,600 | 0 | 2908 | 1838 ms (limit 60k, idle 31k, 20 %, +150k, from 0.80 x, offset 0) |
| dense around the worst cases: limits 55k..80k, idle 31k..35k, 15..35 %, +120k..+200k, from 0.70..0.90 x, 32 offsets, loop jitter 1 / 3 ms | 96,000 | 0 | 24,013 | 1874 ms (limit 60k, idle 35k, 35 %, +200k, from 0.75 x, jitter 3 ms, offset 21) |
| noise that pauses and resumes (on / off 0.5 / 0.05, 1.0 / 0.1, 1.4 / 0.15, 0.3 / 0.3, 1.45 / 0.12 s) | 6,480 | 0 | 73 | 1811 ms |
| noise starts 0.5 / 1 / 2 s BEFORE the rise (idle 31k / 35k / 40k / 45k, rest as row 1, 8 offsets) | 50,400 | 0 | 166 | 1759 ms (limit 60k, idle 31k, 30 %, +200k, 2 s before, 60 us, offset 2) |

No qualified run without a cut (228,480 runs) and none later than 1.9 s: "every qualified run was cut" and "at most
1.9 s" hold (latest 1874 ms; 1862 ms is the value of the P18ap grid). "At most 1.5 s after the true speed crossed the
limit when the noise started before the rise (P18am)" does NOT hold beyond the P18am grid: with the noise before the
rise the latest cut is 1759 ms (60 us noise, +200k RPM/s), with the 8 % width of P18am 1542 ms at +100k and 1649 ms at
+150k RPM/s (limit 60k, idle 31k, 20 %, noise 1 s before the rise, offset 1: E06 at +1649 ms); 166 of 50,400 runs are
later than 1.5 s. Trace of a 1730 ms case (`WD/out/trace_before_1730.txt`; limit 60k, idle 31k, +200k RPM/s, noise
before the rise) shows the same mechanism as during the rise: last VALID 38,256 at -103 ms while the truth is 49,652
(below 85 % of 60k, no fast rule), one STALE evaluation, LOST_NOISY from +97 ms, a sporadic VALID (65,999) at +1597 ms
ends the run one evaluation before it would trip, then the fast rule (last VALID now >= 85 %) trips at the 2nd non-VALID
evaluation: E07 +1730 ms. Trace `WD/out/trace_1870.txt` of the 1870 ms case: last VALID 35,643 at -57 ms (truth
48,130), STALE at +43 / +143 ms, LOST from +243 ms, sporadic VALID 60,491 at +1742 ms, fast rule: E07 +1870 ms. The
mechanism sentence of the comment holds.
Corrected statement: "at most 1.5 s on the grid of P18am (1476 ms); on wider grids with the noise present before the
rise up to about 1.8 s (1759 ms); at most 1.9 s in every case measured (1874 ms)".

(f) Dense noise (P18au) and noise starting with the throttle (P18at). The comment says for both that E06 does not trip
and that protection is then E07 for a qualified engine / only W07 when not qualified; it does not claim a trip.
Lead times, own grid (`WD/out/m_throttle.txt`; not qualified, idle 0.15..0.25 x the limit below 30,000 RPM, limits
60k..152k, shares 30 / 50 / 100 %, width 8 % or 100 us, 6 offsets, 216 runs per cell):

| rate | width | first non-VALID before the crossing | first W07 before the crossing | no E06 within 10 s |
|---|---|---|---|---|
| +20k | 8 % | 2.05..6.36 s | 2.13..6.44 s | 65 |
| +20k | 100 us | 1.75..6.36 s | 1.84..6.44 s | 94 |
| +50k | 8 % | 0.70..2.48 s | 0.78..2.56 s | 71 |
| +50k | 100 us | 0.47..2.48 s | 0.56..2.56 s | 92 |
| +100k | 8 % / 100 us | 0.25..1.19 s | 0.33..1.27 s | 64 / 89 |

With the noise of P18at (8 %) the shortest warning is the comment's (0.70 s at +50k; 2.05 s at +20k); the longer upper
ends come from the longer rises of the wider grid. With a narrower extra pulse (100 us) the warning can be shorter:
0.47 s (W07 0.56 s) at +50k, 1.75 s (W07 1.84 s) at +20k RPM/s. The five runs at +50k below 0.65 s
(`WD/out/m_throttle_min.txt`, `SHOWMIN=1 WD/bin/hunt throttle 2`: limit 60k, idle 9k..15k, 30 % of the periods, 100 us,
e.g. idle 9k offset 4: first non-VALID 0.47 s, W07 0.56 s before the crossing) all ended in an E06 after the crossing;
no run without E06 had a warning shorter than 0.65 s. "0.7..1.5 s" is the range of the P18at grid, not a strict lower
bound, but the runs that stay unprotected are not warned materially later than stated. The comment does not imply a
trip or a longer warning.

(g) Wording: the whole comment (lines 1-116) read once. No id of a round or review and no history; the row ids
(P18ao..P18av) are references to the test file. No leftover sentence contradicts the new text (line 31 "a pair
followed by an evenly spaced 2 x train that does not end stays non-VALID: E07 when qualified" agrees with lines 38-44).

Verdict: PARTLY_FIXED. Every number is the printed value of the named row and every rule matches the code, but one
bound is stated more generally than measured: "at most 1.5 s ... when the noise started before the rise" - corrected
above (up to 1759 ms on a wider grid; 1649 ms with the same 8 % noise at +150k RPM/s). Smaller widenings on own grids
(not errors of the cited rows): held E06 0.50..0.58 x, E06 95 ms after the crossing at +150k, 20 % loss after a pair up
to 4.2 s, throttle lead time down to 0.47 s with 100 us noise (in runs that then tripped E06), "every run" from 22.5k not for one pair phase at limit
152k; the ppr-2 first occurrence is missing from the E06-value-0 list by name.

## V7-2 - policy_tests.cpp (git diff feb4640 7e12dfd)

(a) Old rows. Both binaries built with the flags of `run.sh` and run with 2 threads (`WD/out/pt_base_2.txt`,
`WD/out/pt_tip_2.txt`); the printed row tables sorted and compared with `comm`: feb4640 has 115 rows, the tip 124. Rows
only in feb4640: P18al, P18am (text changed). Rows only in the tip: P07c, P07d, P18al, P18am, P18ap..P18av. Every
other row of feb4640 is byte-identical at the tip (text, result and numbers). P18al / P18am, number by number:
- P18al: every number of the old row is unchanged (10 %: 0 / 0 / 0 / 0 / 382 ms / E07 16 / W07 32 of 32; 20 %: 4 / 0 /
  0 / 0 / 1327 / 1 / 32; 30 %: 6 / 21 / 0 / 0 / 1909 / 0 / 32; 50 %: 0 / 32 / 0 / 0 / -1000 -> "n/a" / 0 / 32; 100 %: 6 /
  23 / 3 / 5 / 2022 / 0 / 32). Added: "qualified during the run" 32 / 1 / 0 / 0 / 0 (code: `X.R.qual >= 0`; the idle
  speeds 12k..25k are below 30,000, so it can only be during the run); "worst n/a" when `none == n` (50 %: all 32 runs
  without an E06 after the crossing). Wording "not qualified at the start of the run" / "qualified during the run N"
  as required.
- P18am: every number unchanged; the split "before the crossing N (by E07 x, by E06 y)" adds up: 2 = 2 + 0, 49 = 49 + 0,
  181 = 181 + 0, 250 = 250 + 0, 256 = 254 + 2. The E07 text matches `evaluate()` (lines 911-918; see V7-1 c). Both rows
  now name the noise width "8 % of the period, >= 43 us up to 1.1 x limit": 8 % of 60e6 / 110,000 RPM = 43.6 us - right.

(b) Generators of the new rows (code of `distRun`, lines 2401-2452, and of the rows P18ap..P18av read against their
printed text):
- share and phase: an extra pulse in a period when `uz(gz) < share`, phase 0.15..0.85 (one per period / share), three at
  0.10..0.90 (mode 3); pair pulse at 0.68..0.80 of every period - as printed.
- width: 8 % of the period = 43.6 us at 1.1 x 100k (P18al / P18am / P18ap / P18at use limits up to 100k), 4 % = 40 us at
  60,000 RPM (P18au's comparison column: "falls below the floor above 60,000 RPM" - right); P18au fixed 60 / 100 us.
  The code comment of P18as says "(at idle: >= 96 us)": mode 3 (4 %) at 0.30 x 152k = 45,600 RPM is 52.6 us (still above
  the 40 us floor, comment only, not printed).
- start / continuation: `thru` = the noise continues to the end (P18ap, P18at, P18au), otherwise it ends after D = 1 s
  (P18ar pair, P18as noise) - as printed; P18ap starts the noise during the rise (q < 0, at 0.60..0.95 x the limit).
- loss: every real pulse dropped independently with probability p from the end of the pair / noise on, extra pulses
  never dropped - "random pulse loss from the end of the pair" right.
- crossing time `tLim = tA + (L - S0) / rate` (true speed), window `tail` s after reaching 1.1 x (6 s P18ar / P18as, 10 s
  P18at, 2 s P18au) - as printed.
- early E06 (`clearEarly`): recorded and cleared, so "none" in P18ar / P18as counts runs whose only E06 came before the
  crossing (conservative; P18al prints them separately, P18at prints "early E06 0").
- qualification (P18aq): `X.R.qual >= 0` before the noise start and no trip before it - as printed.
- P18av "first VALID at up to 8.3 x the idle speed" = true speed at the first VALID evaluation / idle; "E06 in the held
  runs at 0.51..0.56 x limit" = true speed at the E06 / limit.
No row measures something other than its printed text; one code comment is wrong (P18as, 96 us).

(c) "= verification": P18ap reproducer (limit 60k, idle 31k, 25 %, 150k RPM/s, noise from 0.80 x, offset 21) prints
1862 ms by E07; my own generator copy (`WD/bin/hunt rep 60000 31000 0.25 150000 8.0 0.0 -0.113333 21`) gives the same
trace as the earlier report (last VALID 32,393 at -66 ms while the truth is 50,063, two STALE evaluations, sporadic
VALID 65,998 at +1734 ms, E07 at +1862 ms). P18ar = the earlier report (20 %: worst 3.7 s, none 0; 30 %: > 2 s 145,
none 10, worst 6.2 s; 40 %: none 238 of 768). P18as: the row uses 16 of the 32 offsets (1728 instead of 3456 runs per
level), so its counts are about half of the report's (40 %: > 1 s 8 vs 17, none 2 vs 4) while the worst cases and both
traced runs are the same (5749 ms; 5339 ms; 30 %: 2766 ms; loss alone 691 ms). P18at = the report (0.7..1.5 s, 0.8..1.6 s,
2.0..3.9 s, 2.1..4.0 s; no E06 in 32 / 31 of 32). P18au = the report (15..16 of 16 per cell, 60 and 100 us). P18av = the
report's pairstate numbers (22.5k every run, 20k 38 of 48, +100k 10 + 17 + 31 = 58 of 96, E06 0.51..0.56 x, first VALID up
to 8.3 x the idle speed = true speed at the first VALID / idle; the report's "6.4 x the kept reference" is the VALID value
itself, the row prints the true speed).

(d) `distRun` options: `DistOpt{wr = 0.10, nwUs = 0, tail = 2.0}`. With the defaults every expression is the old one
(real pulse `t + j + 0.10 * Tp`; extra pulse end `t + (z + 0.08) * Tp` / `(z + 0.04)`; pair `t + 0.80 * Tp`; run end
`+ 2.0`), so a train of an old caller (P18al, P18am, P18an and the PASS row P18ao) cannot change silently; the byte-identical
rows of (a) confirm it. No default can change an old train.

Verdict: FIXED. Old rows unchanged, the two reworded rows keep every number and their splits add up, the new rows
measure what they print and reproduce the numbers of the earlier measurements. Nit: the code comment of P18as
("at idle: >= 96 us") is wrong for mode 3 (52.6 us at 0.30 x 152k; above the floor, so the row is not affected).

## V7-3 - P18aq and the pins of the E07 constants

(a) Own mutants of the tip header (`WD/src/mut.py`; each built with the flags of `run.sh`, `policy_tests` with
`RPM_POLICY_SKIP_INFO=1` and 1 thread, then `rpm_tests`; failing rows of both listed; `WD/out/mut1.txt`, `mut2.txt`):

| id | mutant (weakens or delays the cut of a qualified engine) | P18aq | failing rows of run.sh |
|---|---|---|---|
| A1 | loss run 2.2 s | FAIL (cut missing in both grids) | P06b P06c P07a P07b P07d P10 P12g P18aq; rpm_tests A04a A06a A06f A06g |
| A2 | loss run 1.8 s | FAIL (P18am 1777 ms, P18ap missing) | P06c P07a P07b P07d P10 P18aq; A04a A06a A06f |
| A3 | fast rule armed from 95 % of the limit | pass (1721 / 1862 ms) | P07b P07c P16b |
| A3c | fast rule armed from 87 % of the limit | pass (P18am 1721 ms, P18ap 1862 ms) | NONE - survives the whole of run.sh |
| A4 | ambiguous LOST_NOISY evaluations do not count for the loss run | FAIL | P06b P06c P12g P18aq |
| A5 | an untrusted VALID evaluation clears the qualification | FAIL | P18aq only |
| A6 | no pair candidate (E06 value 0 for it) | pass | 27 rows (P01d P12a..P18aa) |
| A7 | STALE hold 600 ms (the loss run starts later after a VALID) | pass | P06c P07a P07b P07d P08e P10 R05; A04a A05 A06a A06f |
| A8 | fast rule counts only LOST_NOISY evaluations | pass | P05 P07b P07c |
| A9 | a STALE evaluation resets the fast counter | pass | P05 P07b P07c |
| C1 | fast rule compares the present value (not the last VALID) with 85 % | FAIL | P05 P07b P07c P16b P18aq |
| C2 | fast rule also needs a LOST run of >= 100 ms (STALE delays it) | pass | P05 P07b P07c |
| C3 | fast rule needs 3 evaluations unless the state is LOST_NOISY | pass | P07c only |
| D1 | loss run trips at >= 1.5 s instead of > 1.5 s | pass | P07d only |
| D2 | loss run measured from the last VALID evaluation (stronger) | pass | P07d P10; A06a A06f |
| D3 | a VALID evaluation does not end the loss run (stronger) | pass | P07d P18j P18ad |
| D4 | NO_SIGNAL does not count for the loss run | pass | P06c P07b P07d P10; A04a A06a A06f A06g |
| D5 | the loss run counts only while edges continue | pass | P06c P07a P07b P07d P10; A04a A06a A06f A06g |
| D6 | the loss run restarts at an ambiguous LOST_NOISY right after the start | pass | P06b P12g |
| E1 | a STALE evaluation does not end the loss run | pass | none - EQUIVALENT: STALE needs the previous state VALID or STALE (line 848), so it never follows a LOST / NO_SIGNAL evaluation; ending the run at STALE is the same as ending it at the VALID before |

The order's example "the loss run restarts at every STALE evaluation" is therefore the present behaviour, not a
mutant (E1). P18aq fails under A1, A2, A4, A5, C1 (and the mutants N11, V_Q1, L01, L02, Y1, Y2, Y5, Y7 of the other mutant lists); it is
the only row that kills A5. It passes for delays that stay below 2.5 s (A3, A3c, A7, C2, C3, D1): those are caught by
P07b / P07c / P07d / P05 / P16b - except A3c.

Second batch, around the resolution of the pins (`WD/out/mut2.txt`):

| id | mutant | P18aq numbers | failing rows |
|---|---|---|---|
| A3d | fast rule armed from 86 % of the limit | 1476 / 1862 ms (unchanged) | NONE - survives run.sh |
| A3e | fast rule armed from 87.4 % of the limit | 1721 / 1862 ms | NONE - survives run.sh |
| A3f | fast rule armed from 88 % of the limit | 1721 / 1862 ms | P07b P07c P16b |
| A2b | loss run "> LOSS_MS + 99" (1.599 s) | 1576 / 1902 ms | NONE - survives run.sh |
| A2c | loss run 1.65 s | 1677 / 1902 ms | P06c P07d |

A2b and A3e measured on my own grids (`WD/bin/hunt_A2b`, `hunt_A3e` = the driver built against the mutated header):
A2b (loss run 1.599 s) - latest cut 1960 ms (75,600 runs; > 1.9 s in 3) and 1986 ms (dense grid, 96,000 runs; > 1.9 s in
87) against 1838 / 1874 ms of the tip; A3e (fast rule from 87.4 %) - latest unchanged (1838 / 1874 ms), more runs later
than 1.5 s (3368 vs 2908; 24,407 vs 24,013), on the P18am grid 1721 instead of 1476 ms.
Why A2b survives: P07d runs with `loopJitterMs = 0`, so the evaluations are exactly 100 ms apart and every LOSS_MS in
1500 < x < 1600 trips at the same (17th) evaluation; in the jittered grids (P18am / P18ap use `loopJitterMs = 1`) the
evaluations are 100..101 ms apart, 15 periods already exceed 1500 ms, so the tip trips at the 16th LOST evaluation and A2b
at the 17th - one evaluation (about 0.1 s) later, which only the INFO rows show (P18ap 1862 -> 1902 ms) and P18aq (2.5 s)
does not catch. Why A3c / A3d / A3e survive: the only rows that exercise the fast-rule threshold from above are P07b / P07c
at 140k of 160k = 87.5 %; nothing runs a qualified engine whose last VALID lies between 85 % and 87.5 % of the limit with a
pass / fail condition (P05 is the accepted hazard just below 85 %).

(b) Bound and pins. P18aq passes every change that keeps the latest cut of its two grids at or below 2.5 s: in this
verification A3 / A3c / A3e (1721 ms), A2b (1902 ms), A2c (1902 ms), A7, C2, C3, D1. The constants themselves are now pinned
by P07c (the fast rule at the 2nd consecutive non-VALID evaluation: kills L03, C3 alone, and A8 / A9 / C2 with P05 / P07b)
and P07d (the loss run: kills L04, L05, L06, L07, D1 alone, and A2c, D2..D5, A7 with others). Their resolution is one
evaluation step of the jitter-free simulation: LOSS_MS anywhere in (1500, 1599] and the fast-rule threshold anywhere in
[85 %, 87.4 %] pass every row (A2b, A3d, A3e).

(c) `TMPDIR=WD MUTATE_JOBS=2 nice -n 10 bash tests/host/rpm/mutate.sh L01 L02 L03 L04 L05 L06 L07` from the repository
root (`WD/out/mutate_L.txt`; 5 min 36 s): all seven apply and are KILLED, exit 0:

| id | mutant | failing rows |
|---|---|---|
| L01 | loss run 2.0 s | P06b P06c P07a P07b P07d P10 P12g P18aq |
| L02 | fast rule at the 4th evaluation | P05 P07c P16b P18aq |
| L03 | fast rule at the 3rd evaluation | P07c only |
| L04 | loss run 1.6 s | P06c P07d |
| L05 | loss run 1.4 s | P07d only |
| L06 | run starts at the first non-VALID evaluation (STALE counted) | P07d P10 |
| L07 | run ends only after two consecutive VALID evaluations | P07d only |

L03, L05 and L07 are killed by one row each (P07c / P07d); those rows rest on the jitter-free loop (d).

(d) P07c / P07d. Code read (policy_tests.cpp lines 537-595). P07c: qualified at 140k (87.5 % of 160k), the signal turns
into dense Poisson noise (mode 0) or the pulses shrink to 7 % = 30 us below the 40 us floor (mode 1); counts consecutive
non-VALID rows from 1 s before the change; passes when the trip row is the 2nd, the first non-VALID row is at or after the
change and the E07 time is 0.05..0.15 s after it. P07d: qualified at 60k (37.5 %, no fast rule), cable break / Poisson
noise / noise - 0.1 s clean - noise; counts LOST / NO_SIGNAL rows of the run; passes at the 17th row 1.55..1.65 s after
the first, with 3 STALE rows before the run (cable break) and exactly one VALID row in the clean 0.1 s. The statements are
the code (lines 911-918) under two conditions of the simulation: `ECfg` default `loopJitterMs = 0` (one update every 1 ms,
so `evaluate()` runs exactly every 100 ms) and the row recording of `runEdges` (one row per 100 ms bucket at its first
tick = the evaluation tick). Robustness in a copy (`WD/src/p07.cpp`, 81 configurations per row: loop jitter 0 / 0.3 / 1 ms
x noise seed 5 / 7 / 9 x change time 9.000 / 9.037 / 9.071 s x speed 138k / 140k / 150k (P07c) and 45k / 60k / 100k (P07d);
`WD/out/p07.txt`):
- without jitter P07c passes in 27 of 27 (other speeds, seeds and change times); P07d passes in 19 of 27 - it fails in
  8 of the 9 configurations with the change at 9.037 s, mode "noise - clean - noise": the 0.1 s clean gap then contains no
  evaluation with a clean window, there is no VALID row and the run is not restarted (the module is right; the row's
  third case depends on the phase of the gap against the 100 ms grid);
- with a loop jitter of 0.3 or 1 ms every configuration of both rows fails although the module does what the header
  says: P07c sees the trip at the 2nd non-VALID row but only 0.010..0.037 s after the first one (row times are bucket
  starts, not evaluation times); P07d sees the trip at the 16th LOST row, 1.42..1.44 s after the first (with
  evaluations 100..101 ms apart, 15 periods exceed 1.5 s, so the first evaluation more than 1.5 s after the start is the
  16th; cable break +1.81..1.87 s after the last pulse instead of 2.00 s).
So "the 17th" and "one evaluation period after the first" are exact for 100 ms evaluations and pin the jitter-free
loop; on the target (a loop period of several ms) the loss trip comes at the 16th or 17th evaluation, 1.5..1.6 s after
the first LOST / NO_SIGNAL one - which is what the header says ("at the first LOST_NOISY / NO_SIGNAL evaluation more than
1.5 s after the first one"). The row text of P07d prints "(the 17th)" without the condition (the code comment has it).
Own mutants per row (besides L03..L06): P07c fails under C3 (only row), A8, A9, C2, C1, A3, A3f; P07d fails under D1 (only
row), D2, D3, D4, D5, A2c, A7, A1, A2. README ("Trạng thái và ngưỡng", lines 518-523): E07 = qualified then LOST / NONE
continuously > 1.5 s counted from the first LOST / NONE evaluation, the STALE ones before it not counted, a sporadic valid
one restarts it, or the 2nd consecutive non-valid evaluation (about 0.2 s) when the last valid RPM >= 85 % and pulses
continue - the same rule as the header (lines 82-85) and the code. "a VALID or STALE evaluation ends the run" in the
header equals the README's wording because a STALE evaluation can only follow a VALID or STALE one (E1 is equivalent).

Verdict: PARTLY_FIXED. P18aq can fail (killed by A1, A2, A4, A5, C1, L01, L02; the only row that kills A5), the two
constants are now pinned (P07c, P07d) and all seven new mutants are killed. Two gaps remain:
- Mutants that make the protection of a qualified engine weaker survive the whole of `run.sh`: the loss run at 1.599 s
  (A2b: latest cut on the dense grid 1986 ms instead of 1874 ms, 87 of 96,000 runs later than 1.9 s; on the 75,600-run
  grid 1960 instead of 1838 ms; P18ap 1902 instead of 1862 ms) and the fast rule armed from 86..87.4 % instead of 85 %
  (A3d at 86 %: no printed number changes; A3c / A3e at 87 / 87.4 %: P18am 1476 -> 1721 ms, more runs later than 1.5 s). P18aq's 2.5 s bound lets everything up to about
  +0.6 s pass; P07c / P07d resolve the constants only to one 100 ms evaluation of the jitter-free simulation.
- P07c and P07d hold only for the jitter-free 100 ms loop of `runEdges` (every configuration with a loop jitter of
  0.3 / 1 ms fails although the module behaves as the header says), and P07d's third case depends on where the 0.1 s
  clean gap falls against the evaluation grid (fails in 8 of 9 configurations with the change at 9.037 s). L03, L05,
  L07, D1 and C3 are killed by exactly one of these rows. The printed text "(the 17th)" of P07d omits the condition.

## V7-4 - RPM_POLICY_SKIP_INFO

(a) `RPM_POLICY_SKIP_INFO=1 WD/bin/pt_tip 2` (`WD/out/pt_tip_skip.txt`, 23.8 s wall) against the run without it
(`pt_tip_2.txt`): RESULT 105 PASS / 0 FAIL / 11 INFO against 105 / 0 / 19; the "Skipped" line names ppr1Limits,
noiseEnded, pairLoss, noiseEndedLong, noiseWithThrottle, denseWidth, pairState. Sorted row lines (id, result, text,
numbers): the 116 rows of the skip run are byte-identical to the same rows of the full run; the 8 rows only in the full
run are P18aj, P18ak, P18an, P18ar, P18as, P18at, P18au, P18av - all INFO. No PASS / FAIL row is skipped.
Guard probe (copy `WD/guard/`, P18ar turned into a PASS row `check(o, "P18ar", "guard probe", true, d)` and the INFO row
renamed P18arX; `WD/bin/pt_guard`, `RPM_POLICY_ONLY=pairLoss,fx`): without the variable the run prints
"FAIL: group pairLoss is listed as INFO only but prints the row P18ar", RESULT 7 PASS / 1 FAIL / 1 INFO, exit 1
(`WD/out/guard_full.txt`); with the variable the group is not run, so the guard cannot see it: 6 / 0 / 0, exit 0
(`guard_skip.txt`). The guard therefore works in every run without the variable (`run.sh`), which is where a mis-listed
group would be noticed; a mutation run alone would not notice it. The comment "A listed group that prints a PASS / FAIL
row fails the run" is true for runs without the variable.

(b) Classification in `mutate.sh` (lines 301-355): a non-zero exit without failing ids counts as KILLED by
"<program> exit N" (a crash kills); a time-out (MUTATE_TIMEOUT, 600 s) is INCONCLUSIVE and re-run alone with 3 x the
limit; INCONCLUSIVE makes the run fail (exit 1). A mutant that crashed or hung only inside a skipped group would now
pass that group untested. In `SCR/tip2_mutate.log` (feb4640, without the variable: 187 mutants, 174 killed, 13
accepted) the failing-check column of all 174 KILLED lines contains no "exit" entry and no row of a skipped group
(P18aj / P18ak / P18an and the new ones) as its only killer: every mutant killed there is killed by a row that still
runs with the variable, and those rows print the same (a). So no mutant killed at feb4640 can survive because of the
skip. `SCR/tip3_mutate.log` (the tip) contains only the word "Terminated" (written 15:04) - no result to compare.

(c) `git diff feb4640 7e12dfd -- tests/host/rpm/mutate.sh`: one comment line (the skip), the seven mutants L01..L07
appended, `RUN_ENV = dict(os.environ, RPM_POLICY_SKIP_INFO="1")` and `env=RUN_ENV` in the run call. The mutant list grows
from 187 to 194, no mutant removed or changed (ids of both versions compared, `WD/out/ids_feb4640.txt`,
`ids_7e12dfd.txt`); the ACCEPTED table is byte-identical (13 keys).

Verdict: FIXED. The variable skips only INFO rows, the guard fails a full run when a listed group prints a PASS / FAIL
row, and no earlier kill depended on a skipped row.

## V7-5 - run time and totals

`TMPDIR=WD taskset -c 2,3 nice -n 10 bash tests/host/run.sh` once from the repository root (`WD/out/run_sh.log`,
2 min 07 s wall, exit 0): egt PASS (every row PASS, 0 FAILS); rpm: concurrency C01 PASS, C01b INFO (ThreadSanitizer),
`rpm_tests` RESULT 49 PASS / 0 FAIL / 1 INFO, `policy_tests` RESULT 105 PASS / 0 FAIL / 19 INFO; sim 118 / 118 scenarios
in both builds ("ALL SIM SCENARIOS PASSED"); "Host tests: 3 suite(s) passed (egt rpm sim), 0 failed". The documented
totals 49 / 0 / 1 and 105 / 0 / 19 hold.
Wall time of `policy_tests` with 2 threads, same machine and load, binaries built with the flags of `run.sh`
(`WD/out/pt_base_2.time`, `pt_tip_2.time`): feb4640 25.4 s wall / 48.4 s CPU (102 / 0 / 13), tip 39.7 s / 71.8 s
(105 / 0 / 19): +14.3 s wall, within the allowed +20 s. With `RPM_POLICY_SKIP_INFO=1` (as in `mutate.sh`) 23.8 s.

Verdict: FIXED.

## V7-6 - free hunt (statements more optimistic than measured)

1. Header lines 97-98, "at most 1.5 s after the true speed crossed the limit when the noise started before the rise
   (P18am)": 1759 ms on a wider grid (V7-1 e; limit 60k, idle 31k, 30 %, +200k RPM/s, 60 us noise from 2 s before the
   rise, offset 2), 1649 ms with the same 8 % noise as P18am (limit 60k, idle 31k, 20 %, +150k, 1 s before, offset 1);
   166 of 50,400 runs later than 1.5 s. P18am uses limits 80k / 100k only.
2. The 1.9 s bound of the qualified engine holds (1874 ms) but rests on LOSS_MS being exactly 1500: a loss run of
   1.599 s survives every row and moves the latest cut to 1986 ms (V7-3 a).
3. P07d prints "(the 17th)" and "+1.60 s after its first one" as the rule; with any loop jitter the trip comes at the 16th
   evaluation (+1.42..1.44 s in the row's bucket times) although the module is right (V7-3 d).
4. P18av-based sentences (header lines 42-50): "every run" from 22,500 RPM at +50k holds for the pair phase of the row
   (0.68) and 0.55, not for a pair pulse at 0.80 with limit 152k (never held - the fail-safe direction); held E06 at
   0.50..0.58 x; E06 at most 95 ms after the crossing at +150k (row 90 ms). Not safety-relevant (a held state trips early).
5. Header line 53, "20 % loss - up to 3.7 s late, none missing" (P18ar): 4190 ms on a grid with pair speeds 0.12..0.35 x
   and rises 0.5..3 s after the pair; none missing holds.
6. Header lines 55-58, noise that ended: "rare runs" - 0.6 % on P18as, 0.8..2.1 % per noise mode at 40 % loss on my grid
   (worst 5.08 s, none within 6 s 6..12 of 1200); "loss alone at most 0.7 s" holds (588 ms).
7. Header line 103, "only 0.7..1.5 s before the crossing at +50k RPM/s": 0.47 s with 100 us noise in 30 % of the periods
   (runs that then tripped E06; unprotected runs had >= 0.65 s).
8. Header lines 88-91, list of E06-value-0 evaluations: the ppr-2 first occurrence below 85 % is implied only by the
   parenthetical (V7-1 d; harmless).
9. policy_tests.cpp line 2568, code comment of P18as "(at idle: >= 96 us)": 52.6 us for mode 3 at 0.30 x 152k.
Items 1 and 2 are the ones that matter for a decision on the protection; both are about 0.25 s more than stated.

## Suites

- `tests/host/run.sh` once: PASS, exit 0 - egt PASS; rpm (concurrency C01 PASS, C01b INFO; rpm_tests 49 / 0 / 1;
  policy_tests 105 / 0 / 19); sim 118 / 118 in both builds. Log `WD/out/run_sh.log`.
- `tests/host/rpm/mutate.sh L01 L02 L03 L04 L05 L06 L07` (MUTATE_JOBS=2): 7 / 7 KILLED, exit 0.
- Own builds: policy_tests of feb4640 and of the tip with 2 threads (102 / 0 / 13; 105 / 0 / 19), tip with the skip
  variable (105 / 0 / 11), guard probe (exit 1 without the variable, as intended), own mutant runs (`WD/out/mut1.txt`,
  `mut2.txt`).
- Not run (as ordered): the complete `mutate.sh`, the arduino-cli compile, the dashboard harness, the server check.

## New defects

1. (medium, test coverage) Mutants that weaken the cut of a qualified engine survive the whole of `run.sh`: LOSS_MS
   effectively 1.599 s (latest cut 1986 ms instead of 1874 ms on the dense grid, 87 of 96,000 runs later than 1.9 s;
   P18ap 1902 ms) and the fast rule armed from 86..87.4 % of the limit instead of 85 % (at 87 / 87.4 %: P18am 1476 -> 1721 ms). Suggested: a pin row
   for the loss run with a loop jitter (trip at the first evaluation more than 1500 ms after the run start, whatever
   its index; e.g. check `tTrip - tRunStart > 1.5 s` and `< 1.5 s + one evaluation period` per evaluation times, not
   bucket times), a row with the last VALID value at 85.5..86 % of the limit (fast rule must trip at the 2nd
   non-VALID evaluation), and P18aq's bound tightened to about 2.0 s.
2. (low, comment) RpmV2.h lines 97-98: "at most 1.5 s ... when the noise started before the rise (P18am)" - 1759 ms
   measured (1649 ms with the 8 % noise of P18am at limit 60k). Suggested: "at most 1.5 s on the grid of P18am; up to
   about 1.8 s on wider grids (limit 60k, +150k..200k RPM/s); at most 1.9 s in every case measured".
3. (low, test robustness) policy_tests.cpp P07c / P07d (lines 537-595): exact only for the jitter-free loop; the third
   case of P07d depends on the phase of the 0.1 s clean gap; printed "(the 17th)" without the condition. Suggested:
   say "with evaluations exactly 100 ms apart" in the printed text, or measure from evaluation times so that the rows
   also pass with a loop jitter, and choose a clean gap of >= 0.2 s.
4. (nit) RpmV2.h lines 88-91: name the ppr-2 first occurrence below 85 % in the list of E06-value-0 evaluations.
5. (nit) policy_tests.cpp line 2568: code comment "(at idle: >= 96 us)" - 52.6 us for mode 3 at 0.30 x 152k.
