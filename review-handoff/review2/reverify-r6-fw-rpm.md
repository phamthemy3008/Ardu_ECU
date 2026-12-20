# Independent verification: RPM module, rounds 5 and 6 (tests and comments only) and the accepted-mutant table

State checked: branch tip feb4640 (repository read-only). Work directory: fix/review2/work/reverify-r6-fw-rpm/
(below: WD). Status: complete.

## Verdicts

| item | verdict | short reason |
|---|---|---|
| V6-0 | FIXED | round 5: comment-only header (two own methods), additions-only tests, every old row unchanged, P18ah fails on B06 and on an own mutant of the same kind, B06 removal from ACCEPTED right |
| V6-1 | FIXED | 85a7fe9 = bcb1068 = 527dabb = feb4640 in code tokens and in object code; tip header byte-identical to 527dabb |
| V6-2 | PARTLY_FIXED | mechanisms and quoted numbers reproduced on their own grids; on wider grids three statements are too optimistic (qualified cut up to 1.86 s, not "about 1.5 s"; pair + loss "several seconds", not "about 2 s"; noise that ended can give multi-second delays) and the E06-value-0 list and two examples need corrections |
| V6-3 | FIXED | additions only, PIN P18ao fails on the mutants that break what it states, INFO numbers = header / README / notes, run time +3.4 s wall; two low presentation points |
| V6-6 | PARTLY_FIXED | "loss alone <= 0.7 s, never missing" and "E06 blind when not qualified" hold; "qualified: at the latest about 1.5 s" and "about 2 s late or absent" need correction |
| V6-7 | FIXED | R02 applies and is KILLED by P18m; no reason to keep it accepted |

New defects (all documentation / test-text; no code change in these rounds): see the end of this report.

## V6-1 (comment-only header change)

Two methods of my own, neither the comment-stripping script nor the checksum of the preprocessed header:

1. Raw token stream. `clang++ -x c++ -std=gnu++17 -fsyntax-only -Xclang -dump-raw-tokens RpmV2.h`, parsed by
   WD/toks.py (records split by the token dump grammar; comment tokens and whitespace-only tokens dropped; kind and
   spelling kept, locations dropped). This also covers line splices and code that is not instantiated on the host.

   | header | records | code tokens | comments | md5 of the code-token stream |
   |---|---|---|---|---|
   | 85a7fe9 | 14954 | 8909 | 209 | cae8766a17879d139cc35a9e9e561db5 |
   | bcb1068 | 14978 | 8909 | 221 | cae8766a17879d139cc35a9e9e561db5 |
   | 527dabb | 15012 | 8909 | 238 | cae8766a17879d139cc35a9e9e561db5 |
   | feb4640 | 15012 | 8909 | 238 | cae8766a17879d139cc35a9e9e561db5 |
   | negative control (527dabb with PAIR_FACT_MS = 801) | 15012 | 8909 | 238 | 59b7fafcfab8367bf0e270a32a4c3036 |

   The negative control differs in exactly one token (`numeric_constant 800` -> `801`), so the method sees a
   one-character code change.
2. Object code. rpm_tests.cpp and policy_tests.cpp of feb4640 compiled to object files (`g++ -std=gnu++17 -O2 -g0`,
   the run.sh warning flags) against each header placed at the same relative path (WD/objcmp.sh, WD/v/<rev>/). The
   header has no `__LINE__` / `assert`, so line shifts cannot change the objects.
   rpm_tests.o md5 6540734511cf6f9b29e2d74502486851 and policy_tests.o md5 cc86de8348f784461800f3ae6eb6ee21 for 85a7fe9,
   bcb1068 and 527dabb (byte-identical); the negative control gives other objects (d1c98b48..., eb094a34...).

Tip: `cmp` of `git show 527dabb:.../RpmV2.h` and the working-tree header at feb4640: identical (md5
d969de6f16af68846362b6dae73c3409); `git diff 527dabb feb4640 -- RpmV2.h` is empty.

Verdict V6-1: FIXED (the claim holds: rounds 5 and 6 changed comment lines only; the tip header is the 527dabb one).

## V6-0 (round 5, 85a7fe9 -> bcb1068)

(a) Header comment-only: see V6-1 (85a7fe9 and bcb1068 have the same code-token stream and the same objects).

(b) `policy_tests.cpp`: the diff consists of additions (groups doubledLead: P18ah PIN, P18ai INFO; ppr1Limits: P18aj
INFO, P18ak INFO) plus the extension of the group table in main() (one line replaced by two that keep every old entry).
Own run of the three versions of policy_tests (WD/t/<rev>/, 2 threads, nice 10), row lines compared as complete text
(id, status, name and the measured detail):
- 85a7fe9: 107 rows (100 PASS / 0 FAIL / 7 INFO); bcb1068: 111 rows (101 / 0 / 10); 527dabb: 115 rows (102 / 0 / 13).
- Every row of 85a7fe9 is present in bcb1068 and in 527dabb with identical text, status and detail; the only
  differences are the added rows P18ah..P18ak (bcb1068) and P18al..P18ao (527dabb). No id is duplicated.
- The order of round 5 named no change of an existing row; none was made.

(c) INFO rows of round 5, code read against the text:
- P18ai: the same grid as P18ah with gN = 0 (lead-out right after the noise). Text and code agree. Output 3 / 96 runs
  with VALID > 1.25 x (6 rows), 3 locked at the end; README "Hiếm (3 / 96 lần chạy ...)" agrees.
- P18aj: L 60k / 100k x idle 0.20 / 0.25 x L x loss 10 / 20 / 30 % x 4 offsets = 48 runs; pair = extra pulse at 68 %
  (width 12 %) for 1 s from t0; loss from the end of the pair; +50k RPM/s from 1 s after the pair; E06 before the
  crossing cleared (clearTrips() also clears an E07 latch; E07 is not reported by this row). "none" = no E06 in the
  2 s after reaching 1.1 x L. Text and code agree. Output: > 100 ms 21, > 1 s 7 (worst 2045 ms), none 3 - the README
  numbers (21 / 7 / 3) agree.
- P18ak: qualified at 31k / 35k (fuel from 0.5 s, qualification about 3.2 s, noise from 4.0 s), extra pulse at a
  random phase 0.15..0.85, width 16 %, in EVERY period for 0.3 / 0.6 / 1.0 s, acceleration from the noise start at
  30k / 50k / 100k RPM/s to 2.1 x; limit 152k; E06 value of non-VALID rows from 0.15 s after the noise. Text and code
  agree (at 30k RPM/s and 0.3 s of noise most of the rise happens after the noise - "while accelerating" is still
  true). Output E07 122 / 180, E06 0, ratio 0.919..2.001 - README "122 thay vì 114 / 180" agrees on 122.

Pin P18ah (round 5) against mutants of my own of the code it guards (the ppr-1 doubled-train branch, the reference
lifetime, the take-over of an expired reference, the up-step band). Scratch copy of the test tree with my mutants
appended to the mutant table of a copy of mutate.sh (WD/mt/, WD/mt/add.py), `MUTATE_ALL=1 MUTATE_JOBS=2 nice -n 10`
(both binaries run for every mutant, so the list is every failing row), log WD/mut_vv.txt:

| mutant | edit | P18ah fails? | failing rows |
|---|---|---|---|
| B06 (repository) | doubled train refreshes the reference time | yes | P18ah (only) |
| VV1 | reference lives RELOCK_MS + 1.5 s | no | P15d P18u P18z |
| VV2 | doubled train ages the reference at half rate (`refMs_ += 50` per evaluation) | yes | P18ah (only) |
| VV3 | an expired reference is not replaced by an ambiguous value | no | P03a P03c P12b P12c2 P12c3 P13d P18k P18g |
| VV4 | up-step band 1.6..1.95 x instead of 1.6..2.5 x | yes | P04g P18m P18m2 P18ah |

Why P18ah does not see VV1: the old reference ages normally, so after 2.2..2.9 s of noise the clean 2.144 x train in
the 0.2 s gap before the lead-out is a plausible step and becomes VALID at the true speed; the lead-out is then an
up-step (ambiguous). P18ah is specific to a refreshed (or slowed) reference time, which is what it was written for.
All four are killed by the suite.

(d) mutate.sh in round 5: the four removed lines are the ACCEPTED entry of B06 (key and three continuation lines);
the mutant definition stays. B06 run above: KILLED by P18ah (only P18ah in both binaries). The removal is right: a
mutant that a check kills must not be in the accepted-survivor table.

Verdict V6-0: FIXED (comment-only header, additions-only tests with every old row unchanged, the pin fails on B06
and on a second mutant of its own kind, the ACCEPTED removal is justified, the INFO rows measure what they say).

## V6-2 (changed comment text, bcb1068 -> 527dabb)

Code path read: RpmV2.h evaluate() lines 759..868 (candidate, pair hypothesis, step check, E06 value, reference
extension) and the E07 block. Own drivers (WD/src/): myexp.h (the distRun generator of policy_tests.cpp with the
real pulse width, noise width and run tail as parameters), pairstate.cpp, ptrace.cpp (internals through
`#define private public`), lat.cpp, qual.cpp / qual2.cpp / qual3.cpp, qtrace*.cpp; built against the tip header with
WD/b.sh.

(a) State after an established pair. Trace (WD/bin/ptrace_feb4640 100000 10000 150000 1.0 4 ...): pairHyp_ = 2,
occurrence span 902 ms >= PAIR_FACT_MS, so the release branch (span < PAIR_FACT_MS) is blocked; refV_ = pair value
20000 = 2 x, refValid_ = 0, keptV_ = 10001; each evaluation: single train 10000 -> ratio to refV_ 0.5 (band
0.40..0.625) -> SH_STEP, not VALID, mul 2, E06 value 20000; the ambiguous value renews refV_ (refAge 80 ms), so refLive
stays true and pairHyp_ is never reset (it is reset only when the reference is not live). What keeps it alive: a
candidate in every evaluation (or at least within RELOCK_MS) with cand / refV_ in 0.40..0.625, i.e. each value 0.8..1.25
x the value of the previous renewing evaluation (or cand / keptV_ in 0.40..0.625). What ends it: a value outside that
band (it is then an occurrence while 1.6..2.5 x keptV_, otherwise VALID unless another rule objects), or no candidate
for RELOCK_MS (reference expires, pairHyp_ = 0). The condition in the comment is right.
Examples, own grid (WD/pairstate.txt: L 60k / 100k / 152k, idle 10k..40k step 2.5k (<= 0.45 L), +20k / 50k / 100k /
150k RPM/s, pause 1 / 3 s after the pair, 8 offsets, 2112 runs; "held" = no VALID evaluation after the pair):
- constant speed: never VALID after the pair (also P18ao: 0 VALID in 2880 rows) - "without end" holds.
- +50k RPM/s: held from 22.5k up in every run; at 20.0k in 38 / 48 runs (10 left the state, first VALID at 1.47..1.51
  x the idle speed); 17.5k 9 / 48; 15k and below 0 / 48. E06 in the held runs at 0.503..0.559 x L ("about half the
  limit" holds). "from 20,000 RPM or more stays in it" holds from about 22,000 RPM; at 20,000 RPM in about 80 % of
  the runs.
- "a faster rise ends it": not always. +100k RPM/s from 35k / 37.5k / 40k stays in it in 10 / 17 / 31 of 32 runs;
  +20k RPM/s stays in it from every idle speed of the grid. The rule is the relative step per evaluation (more than
  25 % per 100 ms ends it), which the comment's "0.8..1.25 x" already states.
- "VALID again at the latest above 2.5 x the kept reference": the pair rule itself stops at > 2.5 x keptV_, but the
  reading can stay non-VALID longer for other reasons: in 518 of 1195 runs that became VALID the true speed at the
  first VALID was above 2.6 x the idle speed (up to 8.3 x at 150k RPM/s from 10k). Trace: after the state ended
  (17202 = 1.72 x kept: occurrence) the next value 33675 is an up-step against the extended reference (1.96 x,
  ambiguous) and 49155 is not self-consistent on train (b) during the fast rise; first VALID 64386 (6.4 x kept).
  The E06 value follows the measurement meanwhile; E06 after the crossing at most 91 ms late in all 2112 runs, never
  missing. Not a safety problem; the parenthesis is imprecise.
Verdict for (a): the mechanism and the condition are right; two examples need a correction (see summary of V6-2).

(b) Pair + loss numbers. Own runs (lat.cpp, pair at 68 % for 1 s, +50k RPM/s 1 s later, 2 limits x 2 idle speeds x 8
offsets = 32 runs per level, early E06 cleared, WD/lat/pair_q1_p*.txt): 10 % worst 267 ms, none 0; 20 % worst 1256 ms,
none 1; 30 % worst 2045 ms, none 8; 40 % none 23 (worst of the others 1833 ms); no loss: worst 40 ms. The numbers of
the comment (1.3 s / 1 run; 2.0 s / 8; 23; 38..40 ms) agree. Precision: without loss the latency is 0..40 ms, and 14 of
the 32 runs (limit 100k, idle 20k / 25k) trip E06 early at about half the limit (the state of (a)), so "38..40 ms"
is the worst case, not the range.

(d) Qualified engine, "fuel cut by E07 or E06 at most about 1.5 s after the true speed crossed the limit": REFUTED as
a bound; every qualified run is cut, but up to 1.86 s after the crossing.
- Grid 1 (WD/qual16.txt, noise from 6.0 s and acceleration 2 s later as in P18am): L 60k / 80k / 100k / 120k / 152k,
  idle 31k / 33k / 35k / 40k / 45k / 50k (< 0.8 L), shares 10..100 % (10 values), +20k / 50k / 150k RPM/s, real pulse
  10 % / 25 % (only where it stays >= 50 us at 1.1 L), noise width 4 / 8 / 16 %, 16 offsets: 66,240 runs, all
  qualified before the noise, all cut; > 1.0 s 579, > 1.5 s 15, > 1.6 s 1, worst 1653 ms (L 60k, idle 31k, 25 %,
  150k RPM/s). By rate: 20k worst 1198 ms, 50k 1487 ms, 150k 1653 ms.
- Grid 2 (WD/qual2.txt, the noise starts while accelerating, when the true speed passes 0.60 / 0.70 / 0.80 / 0.84 /
  0.90 x L): L 60k..152k, idle 31k..45k, shares 15..100 %, three rates, two pulse widths, two noise widths, 8 offsets:
  51,072 runs, all cut; > 1.5 s 891, > 1.7 s 28, > 1.8 s 4, worst 1817 ms.
- Grid 3 (WD/qual3.txt, dense around the tail: L 60k / 70k / 80k / 100k, idle 31k..45k, shares 20..50 %, 100k / 150k
  RPM/s, noise from 0.65..0.95 x L, 32 offsets): 68,480 runs, all cut; > 1.5 s 8,033, > 1.6 s 821, > 1.7 s 236,
  > 1.8 s 13, > 1.9 s 0; worst 1862 ms (L 60k, idle 31k..45k, share 25..30 %, 150k RPM/s, noise from 0.8 x L, offset 21).
Mechanism of the latest cuts (trace WD/bin/qtrace2_feb4640 60000 31000 0.2 150000 0.10 0.08 0 0.7, cut at +1817 ms):
(1) during the fast rise the last VALID evaluation reads the window median of the slower past (40,777 while the true
speed is 57,260; at +18 ms before the crossing), below 0.85 x L, so the fast E07 rule (last VALID >= 85 % of the limit,
2 non-VALID evaluations) is not armed; (2) the next evaluation is STALE, which is not counted by the E07 loss run (only
LOST_NOISY / NO_SIGNAL are), so the 1.5 s run starts 0.2 s after that VALID; (3) the loss run trips at the first
evaluation more than 1.5 s after it started; here a single sporadic VALID evaluation at 1.1 x L came 1.499 s into the
run and restarted it, and E07 then came through the fast rule two evaluations later (+1817 ms); a single VALID above
the limit does not trip E06 (window path needs two such evaluations within 500 ms). In grid 1 (trace qtrace_feb4640
60000 31000 0.25 150000 0.10 0.08 3): VALID 31,000 while the truth is 39,905 at -134 ms, two STALE evaluations, E06
from a sporadic VALID at +1653 ms, E07 would have come at +1766 ms.
Corrected statement: "fuel cut by E07 or E06 at most about 1.9 s after the true speed crossed the limit (worst 1.86 s
in 185,792 simulated runs; more than 1.5 s mainly with 100k..150k RPM/s rises, in up to 12 % of the runs when the
noise sets in during the rise)". No run in which a qualified engine was not cut.

(c) Protection paragraph ("Limit: ..."). Code: `e06v_ = 0`; set to rpm_ when VALID, else to mul x cand (or a higher
self-consistent ea / eb) only when `!stormed && cand > 0`; then the ppr-2 first-occurrence value occV (>= 0.85 x limit).
cand is the measurement, else the higher self-consistent train (fitAcq on train a / b, <= PLAUSIBLE_MAX_RPM), else (not
CHATTER; at ppr 1 only when no train is self-consistent) the pair candidate. Both E06 paths need e06v_ > 0 (window:
> limit on 2 evaluations; fast path: armed at >= 0.85 x limit). The paragraph's list is right for the case it
describes (continuing sporadic noise) but not complete; the E06 value is also 0 in an evaluation that
- is stormed (> 60,000 edges/s): no measurement and no candidate is considered even when a train is self-consistent;
- is the first occurrence of a pair that contradicts a VALID reference at ppr 1: cand is replaced by the single train,
  which is 0 there (at ppr 1 the pair is only considered when no train is self-consistent) - one evaluation per
  occurrence, so short;
- has its only self-consistent train above PLAUSIBLE_MAX_RPM (400,000; not reachable by a shaft);
and "self-consistent" also needs the newest pulse to be at most 3 periods old (fitAcq freshness). Exception not
mentioned: at ppr 2 a first-occurrence pair value >= 0.85 x limit counts. Numbers of the paragraph (20 % - up to 1.3 s;
30 % - none in 21; 50 % - none in 32; 100 % - none in 20, early E06 in 5): identical to my run of P18al (20 %: worst
1327 ms; 30 %: none 21; 50 %: none 32; 100 %: none 23 of which 3 after an early E06 -> 20 without any E06, early 5).

(e) Neutral wording: the new comment lines contain no ids of rounds or reviews, no history ("earlier", "fixed",
"previous" etc. do not occur; `git diff bcb1068 527dabb -- RpmV2.h | grep '^+'` checked).

Additional claim of the same comment, checked on a wider grid (it is also in the README): "Extra pulses at random
phases that ended before the loss set in (no established pair) give about the latencies of pulse loss alone (at most
0.7 s at 40 % loss; with the rise within 0.1 s of the end of the noise and 40 % loss, 1.5 s once and none in 2 of 192)".
Own run of the row's grid (L 60k / 100k, idle 0.20 / 0.25, 8 offsets, 2 s tail): 40 % loss, mode 3, q 0.1: worst 1493
ms (the only run > 1.4 s, so "once" holds), none 2 of the 32 runs of that cell; modes 1 / 2 worst 214..338 ms. Wider grid
(lat.cpp: L 60k / 100k / 152k, idle 0.15 / 0.20 / 0.25 / 0.30 x L, noise modes 1..3, rise 0 / 0.1 / 1.0 s after the
noise, 32 offsets, 6 s tail; 3456 runs per loss level, WD/lat/wide_ended_*):
| loss | worst E06 latency | > 1 s | none within 6 s |
|---|---|---|---|
| 20 % | 1011 ms | 1 | 0 |
| 30 % | 2766 ms (rise 1 s after the noise) | 1 | 0 |
| 40 % | 5749 ms | 17 | 4 |
Pulse loss alone on the same wide grid (1152 runs at 40 %): worst 691 ms, none 0 - that part holds. Traces
(WD/bin/ltrace_feb4640): (i) mode 1 (one extra pulse per period, random phase) at limit 100k / idle 25k: the random
phase does not prevent a pair candidate (the sum of the two intervals real->extra->real is one period whatever the
phase), the pair contradicts the reference, is established (pairHyp_ 2, span 801..1002 ms) and the 40 % loss then
gives the established-pair case: E06 5.75 s late; (ii) mode 2 at limit 100k / idle 15k: an ambiguous noise value
extended the step reference to 26,613 (1.8 x), the clean single train after the noise reads 0.56 x of it -> halving
(E06 value 2 x, not VALID) without any pair; the re-lock window of the last VALID expires, and with 40 % loss only the
8-loss-free-period acquisition is left: E06 value 0 from 5.2 s to 12.1 s, E06 5.34 s late although the rise started
1 s after the noise; (iii) mode 3 at limit 152k / idle 22.8k: after the noise no candidate at all for > 2.5 s, no E06
within 6 s. So "no established pair" is not something the operator can rely on for random-phase noise, and the latency
after noise that ended is not "about that of pulse loss alone" in rare runs (about 0.5 % at 40 % loss).

Summary of V6-2 (corrected statements):
- (a) "+50k RPM/s from about 22,000 RPM or more stays in it (at 20,000 RPM in about 4 of 5 runs)"; "a rise faster
  than about 25 % of the speed per 100 ms ends it" instead of "a faster rise ends it"; the pair rule releases above
  2.5 x the kept reference, but VALID can come later (up-step check, acquisition during the rise) while the E06 value
  follows the measurement (E06 at most 91 ms after the crossing without loss).
- (b) "after an established pair with random pulse loss E06 can be several seconds late or absent (with a 6 s window:
  20 % loss up to 3.7 s; 30 % up to 6.2 s, none in 10 of 768; 40 % none in 238 of 768)"; the numbers measured on the
  2 s window of the comment are reproduced exactly. "without loss 38..40 ms" = worst 40 ms; 14 of 32 runs trip early
  at about half the limit.
- (c) the E06-value-0 list misses the storm case and the ppr-1 first occurrence of a contradicting pair.
- (d) qualified engine: "at most about 1.9 s" (worst 1.86 s), not "about 1.5 s".
- extra pulses that ended: "usually about the latencies of pulse loss alone; in rare runs (about 0.5 % at 40 % loss)
  several seconds late or absent, because random-phase noise can itself establish a pair or leave a doubled step
  reference".
Verdict V6-2: PARTLY_FIXED (the comment is comment-only and its mechanism descriptions are right; the numbers it
quotes are reproduced on their own grids, but three statements are too optimistic on a wider grid: the qualified-engine
cut time, the size of the delay after an established pair with loss, and the "noise that ended" sentence).


## V6-3 (new rows P18al..P18ao)

(a) `git diff bcb1068 527dabb -- tests/host/rpm/`: additions only (one new block of 134 lines before main(), and the
group table line extended). Row comparison: see V6-0 (b) - all 111 rows of bcb1068 are unchanged in text, status and
detail.

(b) P18ao against mutants of my own (same run as V6-0 c, WD/mut_vv.txt, both binaries for every mutant):

| mutant | what it breaks | P18ao fails? | failing rows |
|---|---|---|---|
| VV5 | the halving after an established pair is taken as VALID at 2 x | yes | P18c P18d P18f P18m P18m1 P18r P18r2 P18v P18w P18y P18ac P18ad P18ao |
| VV6 | E06 value 0 while the halving state after a pair persists | yes | P18e P18f P18aa P18ao |
| VV7 | persistence removed (pair released whatever its span) | no | P18e P18v P18aa |
| VV8 | kept reference = the pair value | no | P18c P18f P18m P18m1 P18r P18r2 P18v P18w P18ac P18ad |
| VV9 | ppr 1: E06 value x 1 in the halving after a pair (the state ends after one evaluation) | no | P18f P18v |

VV7..VV9 do not violate what P18ao states (never VALID above 1.25 x, E06 value not below the truth after 0.2 s): with
them the reading returns to VALID at the true speed, which the row allows; other rows kill them. No mutant survived the
whole suite. P18ao is a real pin for the two properties it names.

(c) Numbers printed by the new rows (my run of the tip, WD/host_run.txt) against the header comment, the README
(bullet "`ppr 1`", paragraph "Giới hạn đã biết") and the notes:
- P18al: 10 % worst 382 ms; 20 % late 4, worst 1327 ms; 30 % none 21 (worst of the others 1909 ms); 50 % none 32;
  100 % none 23 (3 after an early E06), early 5, worst 2022 ms; E07 16 / 1 / 0 / 0 / 0; W07 32 of 32 at every share.
  Header ("20 % - up to 1.3 s; 30 % - none in 21; 50 % - none in 32; 100 % - none in 20, a false E06 before the crossing
  in 5") and README ("10 % - 0,4 s; 20 % - 1,3 s; 30 % - 21; 50 % - 32; 100 % - 20 (5 lần khác có E06 sai trước khi
  vượt)") agree (20 = 23 - 3 runs without any E06).
- P18am: late > 1 s 0 / 9 / 7 / 0 / 0 (= 16 / 1280), latest 502 / 1434 / 1476 / 268 / -633 ms; before the crossing
  2 / 49 / 181 / 250 / 256. Header "at most about 1.5 s" and README "muộn nhất khoảng 1,5 s ... trễ hơn 1 s ở 16 / 1280"
  agree with the row (but see V6-2 d for the wider grid). README imprecision: "E07 cắt trước khi vượt (181 / 250 / 256
  ...)" - the row counts cuts by E07 OR E06 before the crossing; at 100 % 2 of the 256 were E06 (row: by E06 2).
- P18an: loss 10..40 % after noise (0 / 0.1 s; 1 s) worst 43 / 100 / 177 / 1493 ms (none 2 at 40 %) and 41 / 92 /
  366 / 691 ms; loss alone 43 / 100 / 177 / 338 and 41 / 92 / 131 / 691 ms. README "0,04 / 0,10 / 0,18 / 0,69 s",
  "0,37 s ở mức mất 30 %, 0,69 s ở 40 %", "1,5 s ... 2 / 192" and the header agree with the row (but see V6-2 for the
  wider grid).
- P18ao: 96 runs, 2880 rows, VALID 0, 2848 at 2 x, low in 32 rows of 32 runs, latest 132 ms - as in the notes.
- Notes / result JSON: all quoted numbers equal my output.

(d) Generators read against the row texts (distRun(), tNoiseThrough, tNoiseEnded, tPairHold):
- share: `uz(gz) < share` per period, phase 0.15 + 0.70 x U(0,1), width 8 % - as stated; "continuing": `thru` adds the
  noise to the end of the run (T) - as stated; noise start t0 = tS + 0.0137 k; acceleration q after the end of D.
- crossing: tLim = tA + (L - S0) / rate on the true-speed ramp - as stated; the run ends 2 s after reaching 1.1 x L, so
  "none" = none within (0.1 L / rate + 2 s) after the crossing (2.12 .. 2.2 s for P18al).
- E06 before the crossing (clearEarly): recorded once from t0, then clearTrips() at every tick before tLim (this also
  clears an E07 latch; E07 is recorded before the clearing).
- Points where a row measures something other than its text says:
  1. P18al "not qualified": true at the start only; at 10 % share the engine qualifies during the run in at least 16
     of 32 runs (E07 16) - the E06 figures of that share include qualified runs.
  2. P18al prints "worst -1000 ms" when no run of a share had an E06 after the crossing (50 % share) - the -1 sentinel
     printed as a latency; reads like "1 s before the crossing".
  3. P18am text "(E07 after 1.5 s without a VALID evaluation ...)": the E07 loss run counts only LOST_NOISY / NO_SIGNAL
     evaluations; STALE evaluations after a VALID one (up to 300 ms) neither count nor are VALID, and the trip comes
     at the first evaluation more than 1.5 s into the run (traces in V6-2 d: +1.6..1.9 s after the last VALID).
  4. P18am "before the crossing" counts E06 and E07 together (see c).
  5. P18an groups q = 0 and q = 0.1 into one figure ("0 / 0.1 s later") - as its text says; fine.
  6. P18ao "E06 value below the true speed" is implemented as < 0.98 x the true speed - a harmless tolerance.
  None of these makes a printed number wrong; 1 and 2 are presentation defects of an INFO row (low).

Verdict V6-3: FIXED (additions only; the PIN fails on the mutants that break what it states; the INFO rows print what
the texts quote; run time within the allowance) - with the two low presentation points above.

(e) Run time of policy_tests, 2 threads, nice 10, other long jobs on the machine. First run (load 5..7): 85a7fe9
29.6 s, bcb1068 25.9 s, 527dabb 37.5 s wall. Second run, measured with `time` (load about 3.5): bcb1068 21.9 s wall /
41.5 s user; 527dabb 25.3 s wall / 46.2 s user -> +3.4 s wall, +4.7 s CPU (well within the allowed ~15 s; the first
run's +11.6 s was load).
CPU time of the new groups in the tip run of tests/host/run.sh: noiseThrough 3.7 s, noiseEnded 2.5 s, pairHold 0.4 s
(6.6 s CPU in all).

## V6-6 (free hunt: the four statements of the README / final report)

1. "E06 is blind under continuing noise while the engine is not qualified": a limit statement; my runs agree (P18al
   reproduced; the blindness is share-dependent: 10 % share worst 0.38 s, 20 % 1.3 s, from about 30 % mostly none).
   Not too optimistic.
2. "a qualified engine is cut by E07 or E06, at the latest about 1.5 s after the crossing": TOO OPTIMISTIC. Worst 1.86 s
   over 185,792 runs (V6-2 d); > 1.5 s in 15 / 66,240 runs with the noise set in before the rise (as in P18am), in 891 /
   51,072 and 8,033 / 68,480 runs when the noise sets in during a 100k..150k RPM/s rise. Mechanism: lagging VALID
   value below 85 % of the limit during the fast rise, STALE evaluations not counted by the 1.5 s loss run, trip on the
   first evaluation after 1.5 s, sporadic VALID evaluations restarting the run. Never missing.
3. "after an established pair + loss E06 can be up to about 2 s late or absent": the "about 2 s" is the length of the
   measurement window. With a 6 s window (lat.cpp, L 60k / 100k / 152k, idle 0.15..0.30 x L, rise 1 / 3 s after the
   pair, 32 offsets, 768 runs per level): 20 % loss - up to 2.9 / 3.7 s late, > 2 s in 11, never absent; 30 % - up
   to 6.2 s, > 2 s in 145, none within 6 s in 10; 40 % - none within 6 s in 238. The run that the 2 s window counts
   as "none" at 20 % (limit 60k, idle 15k, offset 6) has its E06 2.17 s after the crossing. Correct form: "several
   seconds late (measured up to 6 s) or absent".
4. "loss alone: E06 at most about 0.7 s late at 40 % loss, never missing": HOLDS on my wider grid (1152 runs at 40 %,
   limits 60k..152k, idle 0.15..0.30 x L, rise 0 / 0.1 / 1 s after the loss began, 6 s window: worst 691 ms, none 0;
   30 %: worst 261 ms). But the extension of it in the header and README to "extra pulses that ended before the loss"
   does not hold in rare runs (V6-2, table: 40 % loss worst 5.75 s, none within 6 s in 4 of 3456).

## V6-7 (R02 removed from ACCEPTED)

`git diff 527dabb feb4640 -- tests/host/rpm/`: only mutate.sh, 3 lines removed = the "R02" entry of the ACCEPTED
dictionary (key and its two continuation lines); the mutant definition (line 136) is unchanged.
`TMPDIR=WD/tmp MUTATE_ALL=1 MUTATE_JOBS=1 nice -n 10 bash tests/host/rpm/mutate.sh R02` (WD/mut_R02.txt, 192 s): the
edit still applies (not INVALID), baseline passes, R02 KILLED; failing rows with both binaries run: P18m only
("qualified, 200/300/500 ms of an extra pulse at random phases then 100 ms at 35 %: no E07, never VALID off > 25 %;
below 0.5 x limit no E06 and VALID within 1.0 s"). Exit 0.
Reason to keep it accepted: none. The ACCEPTED table only re-labels SURVIVED results, so a killed mutant in it has no
effect except a stale justification text ("acquisition reads the same value"), which P18m contradicts. P18m uses fixed
seeds and the TIMING set is empty, so the kill does not depend on host speed. The engineer's note (killed by P18m also
with the bcb1068 tests) is consistent with this.
Verdict V6-7: FIXED.

## Suites

- `tests/host/run.sh` at feb4640 (TMPDIR in WD, `taskset -c 2,3 nice -n 10`, log WD/host_run.txt): exit 0, "Host
  tests: 3 suite(s) passed (egt rpm sim), 0 failed", 2 min 20 s wall. RPM part (= tests/host/rpm/run.sh): concurrency
  C01 PASS, C01b INFO; rpm_tests RESULT 49 PASS, 0 FAIL, 1 INFO; policy_tests RESULT 102 PASS, 0 FAIL, 13 INFO; "ALL
  RPM HOST TESTS PASSED". sim: 118/118 scenarios in both builds. egt: PASS.
- Not run, as the order says: arduino-cli compile, complete mutate.sh, dashboard harness, server check.

## New defects (documentation and test text)

1. medium - RpmV2.h line 83-84 ("fuel cut by E07 or E06 at most about 1.5 s after the true speed crossed the limit"),
   README line 454, final report lines 15-16 and 183-185: a qualified engine is cut up to 1.86 s after the crossing
   (V6-2 d: 185,792 runs; reproducer `WD/bin/qtrace2_feb4640 60000 31000 0.25 150000 0.10 0.08 21 0.8`: last VALID
   32,393 at -66 ms while the truth is 50,063, two STALE evaluations, sporadic VALID at +1734 ms restarts the loss run,
   E07 at +1862 ms). Fix: state "at most about 1.9 s", or (functional, the lead's decision) let STALE evaluations with
   continuing edges count for the E07 loss run.
2. medium - RpmV2.h lines 47-49 ("Extra pulses at random phases that ended before the loss set in (no established
   pair) give about the latencies of pulse loss alone ..."), README lines 444-447, final report lines 219-225 ("Nhiễu
   ngẫu nhiên đã kết thúc gần như không để lại gì"): on a wider grid 40 % loss gives up to 5.75 s and no E06 within 6 s
   in 4 of 3456 runs, 30 % up to 2.77 s; random-phase noise with one extra pulse per period can itself establish a pair,
   and a noise-extended step reference can leave the halving state without a pair (traces in V6-2). Fix: "usually about
   the latencies of pulse loss alone; in rare runs (about 0.5 % at 40 % loss) several seconds late or absent".
3. low - RpmV2.h line 45 ("E06 up to about 2 s late or absent"), README line 437: the 2 s is the measurement window;
   with 6 s: 20 % loss up to 3.7 s, 30 % up to 6.2 s (none within 6 s in 10 of 768), 40 % none in 238 of 768. Also
   "without loss 38..40 ms" is the worst case (range 0..40 ms; 14 of 32 runs trip early at about half the limit).
4. low - RpmV2.h lines 41-43, README lines 433-436: "+50k RPM/s from 20,000 RPM or more stays in it" holds from about
   22,000 RPM (at 20,000 in 38 / 48 runs); "a faster rise ends it" is not general (+100k RPM/s from 35k..40k stays in it
   in 58 / 96 runs); "VALID again at the latest above 2.5 x the kept reference" - first VALID up to 6.4 x the kept
   reference measured (8.3 x true). All on the fail-safe side.
5. low - RpmV2.h lines 77-79: the list of evaluations with E06 value 0 omits the storm case and the ppr-1 first
   occurrence of a contradicting pair (one evaluation).
6. low - policy_tests.cpp line 2400-2402 (P18al): "not qualified" while E07 trips in 16 of 32 runs at 10 % share (the
   engine qualifies during the run); "worst -1000 ms" printed when no run has an E06 after the crossing.
   policy_tests.cpp line 2422 (P18am) and README line 455: the E07 rule in the row text omits that STALE evaluations do
   not count for the loss run; "E07 cắt trước khi vượt (181 / 250 / 256)" counts E06 cuts too (2 at 100 %).
