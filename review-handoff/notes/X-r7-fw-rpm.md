# X-r7-fw-rpm - RPM module round 7 (comments and tests only)

Start: feb4640 (clean tree). Owner: RpmV2.h comment lines only, tests/host/rpm/**.
Status: DONE - see the end of the file (started 12:47 UTC).

## Progress log
- 12:47 read order, A25, both reverify reports.
- 12:52 baseline (feb4640) selected groups built in SCR/fix/work-r7-rpm/base (pt_sel.txt). distRun got a defaulted
  DistOpt {wr, nwUs, tail} (old calls unchanged; the pair pulse end keeps the expression t + 0.80 * Tp).
- Plan: new rows P18ap (INFO, qualified, noise starts during the rise) + P18aq (CHECK, cut <= 2.5 s on P18am + P18ap
  grids) in group noiseThrough; P18ar (pair + loss, 6 s), P18as (noise ended + loss, 6 s), P18at (noise with the throttle),
  P18au (dense noise, fixed width) in new INFO-only groups; env RPM_POLICY_SKIP_INFO=1 (set by mutate.sh) skips the
  INFO-only groups (list in main(), guarded: a listed group that prints a PASS/FAIL row fails the run).
- 12:58 rows written and run (working tree tests/host/rpm/policy_tests.cpp): P18al/P18am text + split, P18ap..P18au
  added; groups pairLoss, noiseEndedLong, noiseWithThrottle, denseWidth; RPM_POLICY_SKIP_INFO in main().
  Full run 103 PASS / 0 FAIL / 18 INFO (feb4640: 102 / 0 / 13). Every other row byte-identical (sorted row diff).
  With RPM_POLICY_SKIP_INFO=1: 103 / 0 / 11; skipped rows = P18aj P18ak P18an P18ar P18as P18at P18au (all INFO).
  Times (load ~2-3 from other jobs): feb4640 2 threads 23.3 s wall / 43.8 s user, 1 thread 45.0 s; new 2 threads
  40.7 s wall / 70.5 s user; new 1 thread with the skip variable 49.4 s wall / 47.7 s user.
  Outputs: SCR/fix/work-r7-rpm/{base/pt_full2.txt, pt3_full.txt, pt3_skip1.txt}.
- 13:00 probing E07 mutants against P18aq (SCR/fix/work-r7-rpm/probe/probe.py).

## Old / new text of the changed rows (complete printed lines; every other row of policy_tests is byte-identical)

P18al OLD:
P18al INFO [known limit] ppr 1, not qualified, idle 0.20 / 0.25 x limit (60k / 100k): an extra pulse at a random phase in 10..100 % of the periods that continues while the engine accelerates at 50k RPM/s to 1.1 x limit: E06 after the true speed crosses the limit (E06 value 0 without a self-consistent train or pair candidate) 10 %: E06 > 1 s late 0, none 0 (0 of them after an early E06), early E06 0, worst 382 ms, E07 16, W07 in 32 of 32 runs; 20 %: E06 > 1 s late 4, none 0 (0 of them after an early E06), early E06 0, worst 1327 ms, E07 1, W07 in 32 of 32 runs; 30 %: E06 > 1 s late 6, none 21 (0 of them after an early E06), early E06 0, worst 1909 ms, E07 0, W07 in 32 of 32 runs; 50 %: E06 > 1 s late 0, none 32 (0 of them after an early E06), early E06 0, worst -1000 ms, E07 0, W07 in 32 of 32 runs; 100 %: E06 > 1 s late 6, none 23 (3 of them after an early E06), early E06 5, worst 2022 ms, E07 0, W07 in 32 of 32 runs; 

P18al NEW:
P18al INFO [known limit] ppr 1, not qualified at the start of the run, idle 0.20 / 0.25 x limit (60k / 100k): an extra pulse (8 % of the period, >= 43 us up to 1.1 x limit) at a random phase in 10..100 % of the periods that continues while the engine accelerates at 50k RPM/s to 1.1 x limit: E06 after the true speed crosses the limit (E06 value 0 without a self-consistent train or pair candidate; worst n/a: no run with an E06 after the crossing) 10 %: E06 > 1 s late 0, none 0 (0 of them after an early E06), early E06 0, worst 382 ms, qualified during the run 32, E07 16, W07 in 32 of 32 runs; 20 %: E06 > 1 s late 4, none 0 (0 of them after an early E06), early E06 0, worst 1327 ms, qualified during the run 1, E07 1, W07 in 32 of 32 runs; 30 %: E06 > 1 s late 6, none 21 (0 of them after an early E06), early E06 0, worst 1909 ms, qualified during the run 0, E07 0, W07 in 32 of 32 runs; 50 %: E06 > 1 s late 0, none 32 (0 of them after an early E06), early E06 0, worst n/a, qualified during the run 0, E07 0, W07 in 32 of 32 runs; 100 %: E06 > 1 s late 6, none 23 (3 of them after an early E06), early E06 5, worst 2022 ms, qualified during the run 0, E07 0, W07 in 32 of 32 runs; 

P18am OLD:
P18am INFO [known limit] ppr 1, qualified (31k..45k, limit 80k / 100k), an extra pulse at a random phase in 10..100 % of the periods continuing through an acceleration at 50k / 150k RPM/s to 1.1 x limit: time from the true speed crossing the limit to the first E07 or E06 (E07 after 1.5 s without a VALID evaluation, or after 2 non-VALID evaluations once a VALID one reached 85 % of the limit; VALID evaluations in between delay it) 10 %: cut later than 1 s after the crossing or missing 0 (latest 502 ms after the crossing), cut by E07 17, by E06 239, before the crossing 2, not qualified or tripped before the noise 0, of 256 runs; 20 %: cut later than 1 s after the crossing or missing 9 (latest 1434 ms after the crossing), cut by E07 117, by E06 139, before the crossing 49, not qualified or tripped before the noise 0, of 256 runs; 30 %: cut later than 1 s after the crossing or missing 7 (latest 1476 ms after the crossing), cut by E07 240, by E06 16, before the crossing 181, not qualified or tripped before the noise 0, of 256 runs; 50 %: cut later than 1 s after the crossing or missing 0 (latest 268 ms after the crossing), cut by E07 256, by E06 0, before the crossing 250, not qualified or tripped before the noise 0, of 256 runs; 100 %: cut later than 1 s after the crossing or missing 0 (latest -633 ms after the crossing), cut by E07 254, by E06 2, before the crossing 256, not qualified or tripped before the noise 0, of 256 runs; 

P18am NEW:
P18am INFO [known limit] ppr 1, qualified (31k..45k, limit 80k / 100k), an extra pulse (8 % of the period, >= 43 us up to 1.1 x limit) at a random phase in 10..100 % of the periods continuing through an acceleration at 50k / 150k RPM/s to 1.1 x limit: time from the true speed crossing the limit to the first E07 or E06. E07: at the first LOST / NO_SIGNAL evaluation more than 1.5 s after the first one of an uninterrupted run of such evaluations (a VALID or STALE evaluation ends the run, so STALE evaluations - up to 0.3 s after a VALID one - do not count and a sporadic VALID one restarts it), or at the 2nd consecutive non-VALID evaluation with edges continuing once the last VALID value reached 85 % of the limit 10 %: cut later than 1 s after the crossing or missing 0 (latest 502 ms after the crossing), cut by E07 17, by E06 239, before the crossing 2 (by E07 2, by E06 0), not qualified or tripped before the noise 0, of 256 runs; 20 %: cut later than 1 s after the crossing or missing 9 (latest 1434 ms after the crossing), cut by E07 117, by E06 139, before the crossing 49 (by E07 49, by E06 0), not qualified or tripped before the noise 0, of 256 runs; 30 %: cut later than 1 s after the crossing or missing 7 (latest 1476 ms after the crossing), cut by E07 240, by E06 16, before the crossing 181 (by E07 181, by E06 0), not qualified or tripped before the noise 0, of 256 runs; 50 %: cut later than 1 s after the crossing or missing 0 (latest 268 ms after the crossing), cut by E07 256, by E06 0, before the crossing 250 (by E07 250, by E06 0), not qualified or tripped before the noise 0, of 256 runs; 100 %: cut later than 1 s after the crossing or missing 0 (latest -633 ms after the crossing), cut by E07 254, by E06 2, before the crossing 256 (by E07 254, by E06 2), not qualified or tripped before the noise 0, of 256 runs; 

No number changed: P18al adds "qualified during the run" per share and prints "n/a" instead of "-1000 ms" (50 %);
P18am adds "(by E07 x, by E06 y)" after "before the crossing" (2 = 2 + 0, 49 = 49 + 0, 181 = 181 + 0,
250 = 250 + 0, 256 = 254 + 2). Both texts now name the extra-pulse width (8 % of the period, >= 43 us up to 1.1 x limit).

## New rows (complete printed lines, final working tree)

P18ap INFO [known limit] ppr 1, qualified (idle 31k, limit 60k / 80k / 100k), an extra pulse (8 % of the period, >= 43 us up to 1.1 x limit) at a random phase in 20 / 25 / 30 / 50 % of the periods that STARTS during an acceleration at 50k / 100k / 150k RPM/s (when the true speed passes 0.60..0.95 x limit) and continues: time from the true speed crossing the limit to the first E07 or E06 (E07 rule: P18am) 50k RPM/s: 480 runs, cut by E07 358, by E06 122, before the crossing 30, later than 1 s 140, later than 1.5 s 3, latest 1560 ms, not qualified or tripped before the noise 0; 100k RPM/s: 480 runs, cut by E07 292, by E06 188, before the crossing 0, later than 1 s 243, later than 1.5 s 29, latest 1658 ms, not qualified or tripped before the noise 0; 150k RPM/s: 480 runs, cut by E07 279, by E06 201, before the crossing 0, later than 1 s 265, later than 1.5 s 89, latest 1862 ms, not qualified or tripped before the noise 0; latest: 1862 ms by E07 (limit 60k, idle 31k, 25 %, 150k RPM/s, noise from 0.80 x limit, offset 21); limit 60k, idle 31k, 25 %, 150k RPM/s, noise from 0.80 x limit, offset 21: 1862 ms by E07

P18aq PASS ppr 1, qualified, an extra pulse at a random phase in a share of the periods continuing through the acceleration (grids of P18am and P18ap): every run qualified before the noise, no trip before the noise, fuel cut by E07 or E06 at most 2.5 s after the true speed crossed the limit P18am: 1280 runs, latest cut 1476 ms after the crossing; P18ap: 1440 runs, latest cut 1862 ms after the crossing; not qualified or tripped before the noise 0 / 0

P18ar INFO [known limit] ppr 1 at 0.15..0.30 x limit (60k / 100k / 152k), a pair for 1 s, 1 / 3 s later +50k RPM/s to 1.1 x limit with 20 / 30 / 40 % random pulse loss from the end of the pair: E06 after the true speed crosses the limit, window 6 s after reaching 1.1 x limit loss 20 %: E06 later than 2 s 11, none 0, worst 3652 ms, of 768 runs; loss 30 %: E06 later than 2 s 145, none 10, worst 6170 ms, of 768 runs; loss 40 %: E06 later than 2 s 237, none 238, worst 6234 ms, of 768 runs; 

P18as INFO [known limit] ppr 1, not qualified, idle 0.15..0.30 x limit (60k / 100k / 152k): extra pulses at random phases for 1 s that END (modes 1 = one per period, 2 = in half of the periods, 3 = three per period), then 30 / 40 % random pulse loss and +50k RPM/s 0 / 0.1 / 1.0 s later to 1.1 x limit: E06 after the true speed crosses the limit, window 6 s after reaching 1.1 x limit, next to the same loss alone loss 30 %: after noise - E06 later than 1 s 1, none 0, worst 2766 ms (mode 2, rise 1.0 s after the noise, limit 100k, idle 0.15 x, offset 7), of 1728 runs | loss alone - later than 1 s 0, none 0, worst 261 ms, of 576 runs | one extra pulse per period, limit 100k, idle 0.25 x, rise right after the noise, offset 14: 368 ms; half of the periods, limit 100k, idle 0.15 x, rise 1 s after the noise, offset 7: 2766 ms; loss 40 %: after noise - E06 later than 1 s 8, none 2, worst 5749 ms (mode 1, rise 0.0 s after the noise, limit 100k, idle 0.25 x, offset 14), of 1728 runs | loss alone - later than 1 s 0, none 0, worst 691 ms, of 576 runs | one extra pulse per period, limit 100k, idle 0.25 x, rise right after the noise, offset 14: 5749 ms; half of the periods, limit 100k, idle 0.15 x, rise 1 s after the noise, offset 7: 5339 ms; 

P18at INFO [known limit] ppr 1, not qualified, idle 0.20 / 0.25 x limit (60k / 100k): an extra pulse (8 % of the period) at a random phase in 50 % of the periods that starts together with an acceleration at 50k / 20k RPM/s to 1.1 x limit and continues: how long before the true speed crosses the limit the first evaluation is not VALID and the first W07 is reported; E06 within 10 s after reaching 1.1 x limit 50k RPM/s: first evaluation not VALID 0.7..1.5 s before the crossing (never in 0 runs), first W07 0.8..1.6 s before the crossing (none in 0 runs), no E06 after the crossing within the window 32, early E06 0, of 32 runs; 20k RPM/s: first evaluation not VALID 2.0..3.9 s before the crossing (never in 0 runs), first W07 2.1..4.0 s before the crossing (none in 0 runs), no E06 after the crossing within the window 31, early E06 0, of 32 runs; 

P18au INFO [known limit] ppr 1, not qualified, idle 0.20 / 0.25 x limit (60k..140k): three extra pulses per period at random phases, width fixed at 60 / 100 us, continuing through an acceleration at 20k / 50k RPM/s to 1.1 x limit: runs without any E06 (of 16 per limit and rate; window 2 s after reaching 1.1 x limit) 60 us: 60k 20k RPM/s 15 60k 50k RPM/s 16 100k 20k RPM/s 16 100k 50k RPM/s 16 120k 20k RPM/s 15 120k 50k RPM/s 16 140k 20k RPM/s 16 140k 50k RPM/s 16; 100 us: 60k 20k RPM/s 16 60k 50k RPM/s 15 100k 20k RPM/s 16 100k 50k RPM/s 15 120k 20k RPM/s 16 120k 50k RPM/s 15 140k 20k RPM/s 16 140k 50k RPM/s 16; 4 % of the period: 60k 20k RPM/s 0 60k 50k RPM/s 1 100k 20k RPM/s 0 100k 50k RPM/s 0

P18av INFO [known limit] ppr 1, a pair for 1 s at the idle speed (10k..40k), 1 / 3 s of a clean single train, then +50k / 100k / 150k RPM/s to 1.1 x limit (60k / 100k / 152k), no pulse loss: runs that stay in the halving state of the established pair (no VALID evaluation after the pair), E06 in them, and the first VALID in the others 50k RPM/s: held / runs by idle speed 10.0k 0/48 12.5k 0/48 15.0k 0/48 17.5k 9/48 20.0k 38/48 22.5k 48/48 25.0k 48/48 27.5k 32/32 30.0k 32/32 32.5k 32/32 35.0k 32/32 37.5k 32/32 40.0k 32/32; E06 in the held runs at 0.51..0.54 x limit (none in 0); in the 193 others the first VALID at up to 4.6 x the idle speed, E06 at most 39 ms after the crossing, none 0; 100k RPM/s: held / runs by idle speed 10.0k 0/48 12.5k 0/48 15.0k 0/48 17.5k 0/48 20.0k 0/48 22.5k 0/48 25.0k 0/48 27.5k 0/32 30.0k 0/32 32.5k 0/32 35.0k 10/32 37.5k 17/32 40.0k 31/32; E06 in the held runs at 0.52..0.56 x limit (none in 0); in the 470 others the first VALID at up to 7.2 x the idle speed, E06 at most 63 ms after the crossing, none 0; 150k RPM/s: held / runs by idle speed 10.0k 0/48 12.5k 0/48 15.0k 0/48 17.5k 0/48 20.0k 0/48 22.5k 0/48 25.0k 0/48 27.5k 0/32 30.0k 0/32 32.5k 0/32 35.0k 0/32 37.5k 0/32 40.0k 0/32; E06 in the held runs at n/a x limit (none in 0); in the 528 others the first VALID at up to 8.3 x the idle speed, E06 at most 90 ms after the crossing, none 0; 

## Per item

R7-0  RpmV2.h: comment lines only. Proof: clang++ -dump-raw-tokens of feb4640 and of the working-tree header, parsed
      with the token tool of the verification (review2/work/reverify-r6-fw-rpm/toks.py; comments and whitespace
      dropped): feb4640 15012 records / 8909 code tokens / 238 comments, working tree 15052 / 8909 / 258; md5 of the
      code-token stream cae8766a17879d139cc35a9e9e561db5 in both (= the md5 the verification reported for feb4640);
      cmp of the two streams: identical. Files: SCR/fix/work-r7-rpm/tok/{base,new}.toks.
R7-1a P18al: "not qualified at the start of the run"; per share "qualified during the run N" (10 %: 32, 20 %: 1,
      others 0) next to E07 (16 / 1 / 0 / 0 / 0); worst "n/a" when no run of the share has an E06 after the crossing
      (50 %: was "-1000 ms"). Text also names the noise width.
R7-1b P18am: the E07 rule as the code does it (evaluate(), "E07 qualification and loss"): loss run = consecutive
      LOST_NOISY / NO_SIGNAL evaluations while qualified and fuel on; started at the first one (lostSinceMs_); trip
      at the first such evaluation with now - start > LOSS_MS (1500); any VALID or STALE evaluation (and fuel off)
      ends the run (lostRun_ = false), so STALE evaluations (at most 3 x 100 ms after a VALID one) do not count and a
      sporadic VALID restarts it; fast rule: lostFast_ counts consecutive evaluations with qualified, state != VALID
      (STALE included), edgesGo and lastValid_ >= 0.85 x limit, trip at 2. "before the crossing" split into
      "(by E07 x, by E06 y)".
R7-2a P18ap (INFO) + P18aq (PASS/FAIL), group noiseThrough. Grid: qualified at idle 31k, limits 60k / 80k / 100k,
      +50k / 100k / 150k RPM/s, share 20 / 25 / 30 / 50 %, noise from f = 0.60 / 0.70 / 0.80 / 0.90 / 0.95 x limit,
      offsets 16..23 (contains offset 21), 1440 runs (480 per rate). Same generator as the verification's qual3 /
      qtrace2 (distRun with D = 0, q = -(f L - S0) / rate, tS = 8.0). Reproducer printed by the row:
      60k / 31k / 25 % / 150k / 0.80 / offset 21 -> E07 1862 ms after the crossing (= verification).
      Grid kept small because P18aq (FAIL-able) must run in mutate.sh (idle 40k dropped: the latest cuts do not
      depend on the idle speed, verification qual2/qual3 by S0).
      P18aq: P18am grid (1280 runs) + P18ap grid (1440): every run qualified before the noise, no trip before the
      noise, cut by E07 or E06 <= 2.5 s after the crossing. Measured: 1476 ms / 1862 ms.
      Fails under (probe, noiseThrough only, SCR/fix/work-r7-rpm/probe/probe1.txt):
        N11 fast E07 disabled        -> FAIL (cut missing in both grids)
        V_Q1 E07 ignores LOST_NOISY  -> FAIL (missing in both)
        L01 (new) loss run 2.0 s     -> FAIL (P18am 1994 ms, P18ap missing)
        L02 (new) fast E07 at the 4th non-VALID evaluation -> FAIL (P18ap missing)
        loss run 2.5 s (probe E1)    -> FAIL (missing)
      Passes (do not make the cut later than 2.5 s): fast E07 from 95 % (1721 / 1862 ms), fast rule without STALE
      (1476 / 1862), N13 fast E07 from 30 % (202 / 355 ms), N12, T4.
      L01 and L02 added to mutate.sh (section "E07 timing").
R7-2b P18ar (INFO, group pairLoss): the verification's lat.cpp grid (pair 1 s, q 1 / 3 s, limits 60k / 100k / 152k,
      idle 0.15..0.30, 32 offsets, real pulse 20 % at 152k, window 6 s), 768 runs per level. Reproduces exactly:
      20 %: later than 2 s 11, none 0, worst 3652 ms; 30 %: 145, none 10, worst 6170 ms; 40 %: 237, none 238, worst
      6234 ms.
R7-2c P18as (INFO, group noiseEndedLong): the verification's wide_ended grid with offsets 0..15 instead of 0..31
      (cost), contains both traced runs: mode 1 / limit 100k / idle 0.25 / rise right after / offset 14 -> 5749 ms
      (40 %), mode 2 / 100k / 0.15 / rise 1 s after / offset 7 -> 5339 ms (40 %), 2766 ms (30 %). 1728 runs per
      level after noise + 576 loss alone. 40 %: later than 1 s 8, none 2, worst 5749 ms; loss alone worst 691 ms.
      30 %: later than 1 s 1, none 0, worst 2766 ms; loss alone worst 261 ms.
R7-2d P18at (INFO, group noiseWithThrottle): estn3 set-up (share 50 %, D = q = 0, tS 6.0, TAIL 10), 32 runs per rate.
      +50k: first non-VALID 0.7..1.5 s, first W07 0.8..1.6 s before the crossing, no E06 within the window 32 of 32;
      +20k: 2.0..3.9 s / 2.1..4.0 s, no E06 31 of 32 (= verification).
R7-2e P18au (INFO, group denseWidth): DI_THREE continuing, fixed 60 / 100 us (DistOpt.nwUs), limits 60k..140k,
      +20k / 50k, 16 runs per cell: no E06 in 15..16 of 16 in every cell (= verification); for comparison 4 % of the
      period: 0..1 of 16. Real pulse 20 % at 140k (10 % = 39 us at 1.1 x 140k would fall below the floor).
      Audit of the existing rows for the width artifact: the DI_* generator family is the only one with noise as a
      fraction of the period through an acceleration to the limit. P18al / P18am / P18ap: 8 % >= 43.6 us up to 1.1 x
      100k (row texts now say so); P18an / P18as: the noise ends at idle (8 % / 4 % of 2.4..6.7 ms >= 96 us);
      P18ak: 16 % at <= 73.5k; P18ah / P18ai: fixed 50 us; P18aj / P18ar / P18ao / P18av: the pair pulse (12 %) at
      <= 1.1 x L (>= 43 us; the real pulse is 20 % at 152k in P18ar / P18av). No existing number depends on a
      vanishing noise pulse. (Other groups put extra pulses into shaftIntervals at fixed speeds, at ppr 2 with a
      20 us floor, or as the real second pulse of a ppr-2 sensor; not noise that must survive to the limit.)
R7-2 extra: P18av (INFO, group pairState): the verification's pairstate grid without +20k RPM/s (1584 runs), the
      source of the numbers in R7-3 a / b (a row prints every number the comment states).
R7-3  Header comment rewritten in two places (pair state / pair + loss / noise that ended; E07 rule; "Limit:"
      paragraph). See the table below.
Skip variable: RPM_POLICY_SKIP_INFO=1 skips the groups ppr1Limits, noiseEnded, pairLoss, noiseEndedLong,
      noiseWithThrottle, denseWidth, pairState (rows P18aj P18ak P18an P18ar P18as P18at P18au P18av - all INFO).
      main() fails the run when a listed group prints a PASS / FAIL row. mutate.sh sets the variable (RUN_ENV).
      Rows with the variable: 103 PASS + 11 INFO; without: 103 PASS + 19 INFO; the difference is the 8 INFO rows
      above (sorted id lists compared).

## Statement in the comment -> row that prints it (or code)

| statement (RpmV2.h header) | source |
|---|---|
| halving state lasts while each value is 0.8..1.25 x the one before (0.4..0.625 x the renewed reference) | code: step check ratio 0.40..0.625 against refV_ = 2 x the previous value |
| at constant speed without end | P18ao (0 VALID in 2880 rows) |
| +50k RPM/s from 22,500 RPM or more in every run; 20,000 RPM 38 of 48; 15,000 or less none | P18av |
| +100k RPM/s from 35,000..40,000 RPM in 58 of 96 (10 + 17 + 31) | P18av |
| +150k RPM/s from 40,000 RPM or less in none | P18av |
| E06 at about half the limit (0.51..0.56 x) while it lasts | P18av |
| measurement 1.6..2.5 x the kept reference still an occurrence | code (pairHyp_ == 2 branch) |
| first VALID up to 8.3 x the idle speed at +150k | P18av |
| E06 at most 39 ms after the crossing at +50k (90 ms at +150k), none missing | P18av |
| pair + loss: 20 % up to 3.7 s, none missing; 30 % up to 6.2 s, > 2 s in 145, none in 10; 40 % none in 238 (768 runs, 6 s) | P18ar |
| noise that ended: loss alone at most 0.7 s at 40 % | P18an / P18as (691 ms) |
| noise that ended, 40 %: > 1 s in 8 of 1728, worst 5.7 s, none in 2; 30 %: worst 2.8 s | P18as |
| E07 loss run: first LOST/NONE more than 1.5 s after the first of an uninterrupted run; VALID or STALE ends it | code |
| E06 value 0: stormed / no measurement, no self-consistent train <= PLAUSIBLE_MAX_RPM (8 singles +-15 %, newest pulse <= 3 periods), no pair (none for CHATTER) / ppr-1 first occurrence of a contradicting pair | code: evaluate() E06 value block, fitAcq(), contradicts() |
| continuing noise 20 % - 1.3 s; 30 % none in 21; 50 % none in 32; 100 % none in 20, early E06 in 5 | P18al (100 %: none 23, 3 of them after an early E06) |
| dense noise wider than the floor: no E06 in 15..16 of 16 per limit 60k..140k and rate | P18au |
| qualified: every run cut; <= 1.5 s with the noise before the rise | P18am (1476 ms) |
| <= 1.9 s (1862 ms) with the noise during the rise; > 1.5 s in 3 / 29 / 89 of 480 at 50k / 100k / 150k | P18ap |
| P18aq checks <= 2.5 s | P18aq |
| not qualified, noise with the acceleration: first non-VALID 0.7..1.5 s (W07 0.8..1.6 s) before the crossing at +50k; 2.0..3.9 s at +20k | P18at |

## For the README (exact numbers and grids of the new rows; ppr 1, minimum pulse 40 us, fuel on)

- P18ap / P18aq - qualified engine, continuing random-phase noise (one extra pulse, 8 % of the period, in 20 / 25 /
  30 / 50 % of the periods) that STARTS during the acceleration, when the true speed passes 0.60 / 0.70 / 0.80 /
  0.90 / 0.95 x the limit; idle 31k, limits 60k / 80k / 100k, 8 offsets, 480 runs per rate. Every run cut by E07 or
  E06. Latest cut after the crossing: +50k RPM/s 1560 ms (later than 1.5 s in 3 of 480), +100k 1658 ms (29 of 480),
  +150k 1862 ms (89 of 480). Worst / reproducer: limit 60k, idle 31k, 25 %, +150k RPM/s, noise from 0.80 x, offset 21:
  E07 1862 ms after the crossing. With the noise already present before the rise (P18am, 1280 runs): latest 1476 ms.
  P18aq (check): on both grids every run qualified, no trip before the noise, cut at most 2.5 s after the crossing.
  Mechanism: during a fast rise the last VALID value lags the true speed and stays below 85 % of the limit (fast E07
  not armed); the STALE evaluations after it (up to 0.3 s) do not count for the 1.5 s run; a sporadic VALID
  evaluation restarts the run.
- P18ar - established pair (1 s) then random pulse loss, +50k RPM/s 1 or 3 s after the pair; idle 0.15 / 0.20 / 0.25 /
  0.30 x limit, limits 60k / 100k / 152k, 32 offsets = 768 runs per loss level; window 6 s after reaching 1.1 x limit:
  20 % loss: later than 2 s 11, none 0, worst 3.65 s; 30 %: later than 2 s 145, no E06 within 6 s 10, worst 6.17 s;
  40 %: later than 2 s 237, no E06 within 6 s 238, worst 6.23 s.
- P18as - random-phase noise for 1 s that ENDS (one per period / in half of the periods / three per period), then
  random pulse loss, +50k RPM/s 0 / 0.1 / 1.0 s after the noise; idle 0.15..0.30 x limit, limits 60k / 100k / 152k,
  16 offsets = 1728 runs per level (+ 576 with the loss alone); window 6 s:
  40 % loss: later than 1 s 8, no E06 within 6 s 2, worst 5.75 s (one per period, limit 100k, idle 0.25 x, rise
  right after the noise); loss alone: worst 0.69 s, never missing. 30 % loss: later than 1 s 1, none 0, worst 2.77 s;
  loss alone worst 0.26 s. Second traced run (half of the periods, limit 100k, idle 0.15 x, rise 1 s after the noise,
  offset 7): 5.34 s at 40 %, 2.77 s at 30 %.
- P18at - not qualified, noise (one extra pulse in 50 % of the periods) that starts TOGETHER with the acceleration
  (idle 0.20 / 0.25 x, limits 60k / 100k, 8 offsets = 32 runs per rate), window 10 s: +50k RPM/s - first evaluation
  not VALID 0.7..1.5 s and first W07 0.8..1.6 s before the crossing, no E06 in 32 of 32; +20k RPM/s - 2.0..3.9 s and
  2.1..4.0 s, no E06 in 31 of 32. (Operator rule of A25 b.7.)
- P18au - not qualified, dense continuing noise (three extra pulses per period) with a fixed width of 60 / 100 us,
  limits 60k / 100k / 120k / 140k, +20k / 50k RPM/s, 16 runs per cell: no E06 in 15..16 of 16 in every cell. For
  comparison, a noise width of 4 % of the period (below the 40 us floor above 60,000 RPM, so the noise vanishes
  during the rise): no E06 in 0..1 of 16.
- P18av - established pair (1 s), clean train 1 / 3 s, then the rise, no loss; idle 10k..40k (<= 0.45 x limit),
  limits 60k / 100k / 152k, 8 offsets: the halving state lasts (no VALID after the pair) at +50k RPM/s from 22.5k in
  every run (20k: 38 of 48; 17.5k: 9 of 48; 15k or less: 0), at +100k RPM/s from 35k / 37.5k / 40k in 10 / 17 / 31 of
  32, at +150k in no run (idle <= 40k); E06 then at 0.51..0.56 x limit; otherwise E06 at most 39 / 63 / 90 ms after
  the crossing (+50k / 100k / 150k RPM/s), never missing; first VALID at up to 4.6 / 7.2 / 8.3 x the idle speed.

## Open issues (owner decisions; NOT implemented - no behaviour change in this round)

1. E07 under continuing noise rests on the fast rule. Evidence: mutant N11 (fast E07 disabled) leaves qualified runs
   of the P18am and P18ap grids uncut within the run window (P18aq "cut missing"), and so does V_Q1. The 1.5 s loss
   run alone is restarted by every sporadic VALID evaluation and ignores the STALE evaluations after a VALID one;
   this is also what makes the latest cut 1.86 s (P18ap). Options for the owner: let STALE evaluations with
   continuing edges count for the loss run, and / or end the run only after more than one VALID evaluation.
2. Not qualified + continuing noise: no E06 (P18al, P18au, P18at); W07 precedes the crossing by only 0.7..1.5 s at
   +50k RPM/s when the noise starts with the throttle (P18at). A trip or a throttle interlock while the reading is
   unverified with fuel on is an owner decision (A25 c).
3. README / server prompt / final report sentences that quote the old header numbers are the lead's (separate
   clone): numbers to use are in "For the README" above.

## Run times (policy_tests, nice 10, load 3..4 from other jobs on the 4 CPUs)

| binary | 2 threads (run.sh) | 1 thread (mutate.sh) |
|---|---|---|
| feb4640 | 23.3 s wall / 43.8 s user | 45.0 s wall / 42.9 s user (all groups) |
| working tree | 40.1 s wall / 73.0 s user (+16.8 s wall) | 48.5 s wall / 46.9 s user with RPM_POLICY_SKIP_INFO=1 (+3.5 s, about +8 %) |

New group CPU (2-thread run): noiseThrough 4.0 -> 6.4 s (P18ap + P18aq; always runs), pairLoss 6.6 s, noiseEndedLong
~12 s, noiseWithThrottle 0.4 s, denseWidth 1.5 s, pairState 3.7 s (all INFO-only, skipped in mutate.sh).
tests/host/run.sh (taskset -c 2,3): 2 min 9 s wall.

## Rows with / without RPM_POLICY_SKIP_INFO=1 (final binary)

Without: 103 PASS, 0 FAIL, 19 INFO. With: 103 PASS, 0 FAIL, 11 INFO. Rows only in the run without the variable:
P18aj P18ak P18an P18ar P18as P18at P18au P18av - all INFO; no row appears only with the variable; every PASS / FAIL
row runs in both.

## Targeted mutate.sh (MUTATE_JOBS=2, nice 10; 29 min 26 s; log SCR/fix/work-r7-rpm/mut_targeted.txt)

Selection: E07 rules and qualification T4 T5 V_Q1 N03 N11 N12 N13 N17 Q2 + new L01 L02; pair state / halving after a
pair H05..H11 H18..H21 M07 M08 M10..M19 M24 M25 K10..K13 B05..B07 N10 N23.
Result: 45 mutants: 40 killed, 0 survived, 5 accepted survivors (H09 H19 M12 M14 M16, the existing ACCEPTED entries),
0 invalid, 0 inconclusive; exit 0. P18aq is among the failing rows of V_Q1 (P06b P06c P07a P12g P18aq), N11 (P05
P07b P16b P18aq), L01 (P06b P06c P07a P07b P10 P12g P18aq) and L02 (P05 P16b P18aq).
mutate.sh now has 189 mutants (187 + L01, L02).

## Suites (final working tree)

- tests/host/rpm/run.sh 2: C01 PASS, rpm_tests 49 PASS / 0 FAIL / 1 INFO, policy_tests 103 PASS / 0 FAIL / 19 INFO,
  "ALL RPM HOST TESTS PASSED".
- tests/host/run.sh: "Host tests: 3 suite(s) passed (egt rpm sim), 0 failed" (sim 118/118 in both builds).
- Not run (order): arduino-cli compile, dashboard harness, server check, complete mutate.sh.

Status: DONE (13:41 UTC).
