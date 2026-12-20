# WORK ORDER r7-fw-rpm  (round 7, RPM module: comments and tests only)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` - COMMENT LINES ONLY - and `tests/host/rpm/**`.
Nothing else (no sketch, no dashboard, no server, no docs). State to start from: the branch tip `feb4640`.

Source: two independent verifications of rounds 5 and 6 and of the lead's measurements:
- `fix/review2/reverify-r6-fw-rpm.md` (structured result `fix/notes/reverify-r6-fw-rpm.result.json`; work directory
  `fix/review2/work/reverify-r6-fw-rpm/`: `src/`, `bin/`, `lat` (noise that ended / pair + loss with a 6 s window),
  `pairstate.txt`, `qual*.txt` (qualified engine), `b.sh`);
- `fix/review2/reverify-v6-lead-measure.md` (result `fix/notes/reverify-v6-lead-measure.result.json`; work directory
  `fix/review2/work/reverify-v6-lead-measure/`: `estn3.cpp` + `ind.py` (noise that starts with the throttle opening,
  indications before the crossing, `TAIL`), `cfg_dense.txt` / `cfg_width.txt` + `cmpgrid.py` (dense noise with a
  realistic pulse width), `gen.h`).
Result of those verifications: no code defect; both rounds are comment-only in the header and additions-only in the
tests; the pins can fail. But several statements of the header comment (repeated in the README) are too optimistic
on wider grids or longer windows. This round corrects the comment, corrects the presentation of two rows and adds
rows that make the corrected numbers reproducible. NO functional change: the code of `RpmV2.h` stays token-identical
to `feb4640`. SPEC addendum A25 = the decisions below.

## Items (binding)

R7-0  No code change in `RpmV2.h`. Prove it at the end (comment-free token stream or object code identical to
      `feb4640`).

R7-1  Presentation of existing rows in `policy_tests.cpp`:
      (a) P18al: where a share has no run with an E06 after the crossing, print "n/a" for the worst latency (today
          "-1000 ms"); the row says "not qualified at the start of the run" and reports per share in how many runs
          the engine qualified during the run / E07 tripped.
      (b) P18am: the description of the E07 rule is exact - read the code and state what it does (which evaluations
          count for the 1.5 s run, that STALE evaluations do not count, that the trip comes at the first counting
          evaluation after more than 1.5 s, what restarts the run); the counts "cut before the crossing" are split
          into "by E07" and "by E06".
      No number of an existing row may change other than through these splits. List the old and the new text of
      every changed row in your notes.

R7-2  New rows (INFO unless stated; fixed seeds; reuse the verifiers' generators and reproducers - copy them, do not
      rebuild them; each row prints its grid, the counts and the worst case so that the comment and the README can
      quote it):
      (a) QUALIFIED engine, noise that STARTS DURING the rise (at 0.6..0.95 x the limit), rises of 50k / 100k /
          150k RPM/s: latest cut after the crossing, number of runs later than 1.5 s. The grid contains the
          verifier's reproducer (`qtrace2 60000 31000 0.25 150000 0.10 0.08 21 0.8` -> E07 1862 ms after the
          crossing). Verifier: 185,792 runs, all cut, worst 1862 ms, more than 1.5 s in 8,033 of 68,480 runs at
          100k..150k RPM/s.
          Plus one CHECK row (PASS / FAIL): on this grid and on the grid of P18am every run is cut (E07 or E06)
          within 2.5 s after the crossing. Show that it fails under at least two mutants of the E07 rules (name
          the mutants of `mutate.sh` that do it, or add them).
      (b) Pair for 1 s + random loss of 20 / 30 / 40 %, window 6 s after reaching 1.1 x the limit: runs later than
          2 s, runs with no E06 within 6 s, worst. Verifier (768 runs per level): 20 % up to 3.7 s, none missing;
          30 % up to 6.2 s, more than 2 s in 145, none in 10; 40 % none in 238.
      (c) Noise that ENDED, then 30 / 40 % loss, window 6 s, on a grid that contains the verifier's two traced runs
          (a random-phase pulse that establishes a pair: 5.75 s late; a reference stretched to 1.8 x: 5.34 s late):
          runs later than 1 s, runs with no E06 within 6 s, worst. Verifier (3,456 runs per level): 40 %: worst
          5749 ms, more than 1 s in 17, none in 4; 30 %: worst 2766 ms; loss alone on the same grid: worst 691 ms.
      (d) Noise that starts TOGETHER WITH the throttle opening (share 50 %, not qualified, +20k and +50k RPM/s,
          limits 60k / 100k): how long before the crossing the reading is first not VALID and the first `W07`
          would be reported (min .. max), and in how many runs there is no E06 within 10 s. Verifier (32 runs per
          cell): +50k RPM/s: 0.7..1.5 s and 0.8..1.6 s; +20k RPM/s: 2.0..3.9 s; no E06 in 31..32 of 32.
      (e) Dense continuing noise (three random-phase extra pulses per period) with a noise pulse that stays above
          the minimum pulse width (fixed 60 us and 100 us), not qualified: runs with no E06 within 2 s. Verifier:
          15..16 of 16 per cell at limits 60k..140k. Check the existing rows and generators for the same artifact
          (a noise width given as a fraction of the period that falls below the 40 us minimum pulse width before
          the limit is reached); where it matters, say in the row text which width the row uses. Do not change the
          numbers of existing rows - add the fixed-width variant next to them.
      Run time: `policy_tests` may take about 20 s longer (2 threads). If the new groups cost more, shrink the grids
      but keep the reproducers. To keep `mutate.sh` at its present duration you may let INFO-ONLY groups be skipped
      when an environment variable is set, and set it in `mutate.sh` - only if no row that can FAIL is skipped (show
      the list of rows with and without the variable).

R7-3  Header comment of `RpmV2.h` (comment lines only). Every sentence that states a number is printed by a row of
      `policy_tests` or follows from the code; neutral wording, no history:
      (a) "Limit at ppr 1", the state after an established pair: at +50k RPM/s it persists in every run from about
          22,500 RPM (at 20,000 RPM in 38 of 48 runs); "a faster relative rise ends it" is not general (+100k RPM/s
          from 35,000..40,000 RPM stays in it in 58 of 96 runs) - give the condition (each value within
          0.8..1.25 x of the one before) and one example on each side that a row or the code supports; correct the
          sentence about when the reading is VALID again (the pair rule releases above 2.5 x the kept reference;
          VALID can come later - the verifier saw the first VALID at up to 6.4 x the kept reference).
      (b) Pair + loss: E06 can be several seconds late (measured up to about 6 s) or absent - with the numbers of
          R7-2 b; without loss: at most 40 ms after the crossing, or an early trip at about half the limit.
      (c) Noise that ended before the loss: usually the latencies of pulse loss alone; in rare runs (the share from
          R7-2 c) several seconds late or absent, because random-phase noise can itself establish a pair or stretch
          the reference.
      (d) The "Limit:" paragraph of the protection section: the list of evaluations with E06 value 0 is complete
          (verifier: add an evaluation inside an edge storm; at ppr 1 the first occurrence of a pair that
          contradicts a VALID reference; a self-consistent train above the plausible maximum; "self-consistent"
          includes freshness) - verify each against `evaluate()` before you write it.
      (e) Qualified engine: cut by E07 or E06; latest measured cut about 1.9 s after the crossing (noise that starts
          during a rise of 100k..150k RPM/s), on the grid of P18am 1.5 s - with the numbers of R7-2 a and one
          sentence on the mechanism (the last VALID lags the true speed and is below 85 % of the limit; STALE
          evaluations do not count; a sporadic VALID restarts the run).
      (f) Dense continuing noise: the comment must not say or imply that the module trips there (R7-2 e).

## Not in this round

No change of behaviour. If you are convinced that a behaviour should change (for example how STALE evaluations
count for E07, or a trip on a reading that stays unverified), write it under open_issues with the evidence - do not
implement it.

## Suites

`tests/host/rpm/run.sh` and `tests/host/run.sh` (all green). A targeted `mutate.sh` run: the mutants that touch the
E07 rules and the pair state (name them) plus the mutants of the new check; NOT the complete `mutate.sh` (the lead
runs it in a clean clone) and no arduino-cli compile (comment-only change; the lead builds both images). The machine
has 4 CPUs and other jobs are running: `nice -n 10`, at most 2 jobs at a time.

## Notes file

`fix/notes/X-r7-fw-rpm.md`: per item what you did; a table "statement in the comment -> row that prints it"; old /
new text of changed rows; run times before / after; and a section "for the README" with the exact numbers and grids
of the new rows (the lead copies them into the operator documentation).
