# Verification order v7-rpm - seventh RPM round (header comment and tests only)

This is an order for an INDEPENDENT VERIFIER, not for an engineer. Nothing is to be fixed. The repository is
read-only for you. Your work directory: `fix/review2/work/reverify-v7-rpm/`. State to check: the branch tip
`7e12dfd`.

What was done and by whom (none of it has been seen by anyone but the lead):
- An engineer carried out `fix/orders/order-r7-fw-rpm.md` on top of `feb4640` (= the last state of these files an
  independent verifier checked: `fix/review2/reverify-r6-fw-rpm.md`). Commit `c905b9d`. Files:
  `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` (comment lines), `tests/host/rpm/policy_tests.cpp` (text of two
  rows, seven new rows P18ap..P18av, an environment variable that skips INFO-only groups),
  `tests/host/rpm/mutate.sh` (sets that variable; two new mutants L01, L02). Notes `fix/notes/X-r7-fw-rpm.md`,
  structured result `fix/notes/fix-r7-fw-rpm.result.json`, work directory `fix/work-r7-rpm/`.
- The lead's own check of that round (`SCR/fix7/verify_r7rpm_run1.out`) ran seven mutants of the E07 rules of his
  own. One of them survived every row: the fast rule tripping at the 3rd instead of the 2nd consecutive non-VALID
  evaluation (P18aq then measures 1963 ms instead of 1862 ms). The lead therefore added, in the same commit, two pin
  rows to `policy_tests.cpp` - P07c (the fast rule trips at the 2nd consecutive non-VALID evaluation) and P07d (the
  loss run: E07 at the first LOST / NO_SIGNAL evaluation more than 1.5 s after the first one of the run; the STALE
  evaluations before it do not count) - and four mutants to `mutate.sh`: L03 (3rd evaluation), L04 / L05 (loss run
  1.6 s / 1.4 s), L06 (the run starts at the first non-VALID evaluation). Nobody but the lead has seen these two
  rows. The lead's check of the final state: `SCR/fix7/verify_r7rpm.out`.
- The numbers the round quotes come from two verification reports of the state before it:
  `fix/review2/reverify-r6-fw-rpm.md` and `fix/review2/reverify-v6-lead-measure.md` (work directories
  `fix/review2/work/reverify-r6-fw-rpm/`, `fix/review2/work/reverify-v6-lead-measure/`). You may use their tools as
  a cross-check; your proof must be your own.
- The operator texts that quote these rows (README, assistant prompt, final report) are checked by ANOTHER verifier
  working in parallel (`reverify-v7-text`).

Why it matters: the owner of the engine decides on the basis of the header comment and of these rows whether the
over-speed protection needs a functional change before a run with fuel. The last verification found that several
statements were more optimistic than the measurements. A wrong or too optimistic number can cost hardware. Try to
REFUTE each claim.

Verdicts for this order: FIXED = the claim / the work holds as stated; PARTLY_FIXED = holds only with a correction
(give the corrected statement and the numbers); NOT_FIXED = wrong (give the proof); FIX_INTRODUCED_DEFECT = the round
introduced a defect. Anything else you find goes under new_defects.

## Items

V7-0  `RpmV2.h` is a comment-only change against `feb4640`. Show it with a method of your own (not the engineer's
      token dump, not the lead's `cmp_nocomment.py`): for example `g++ -fpreprocessed -dD -E -P` on both, or the
      object code / the complete output of `rpm_tests` and `policy_tests` built against each header.

V7-1  The changed comment text: `git diff feb4640 7e12dfd -- PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h`.
      Take EVERY sentence that states a behaviour or a number and check it (1) against the code path and (2) against
      the row of `policy_tests` that the notes name for it (table "Statement in the comment -> row" in the notes) -
      number by number against the printed row - and (3) for at least six of them against a measurement of your own
      on a grid of your own. In particular:
      (a) the state after an established pair: the condition that keeps it (ratios 0.8..1.25 x per value, 0.4..0.625
          x of the renewed reference), the examples on both sides (+50k RPM/s from 22,500 RPM in every run, 20,000
          RPM 38 of 48, 15,000 RPM or less none; +100k RPM/s from 35,000..40,000 RPM in 58 of 96; +150k RPM/s from
          40,000 RPM or less in none), "E06 at about half the limit (0.51..0.56 x)", the sentence on when the
          reading is VALID again ("first VALID up to 8.3 x the idle speed at +150k"), "E06 at most 39 ms after the
          crossing at +50k (90 ms at +150k), none missing";
      (b) pair + loss and noise that ended (numbers of P18ar / P18as; "loss alone at most 0.7 s at 40 %");
      (c) the E07 rule as stated (which evaluations count for the 1.5 s run, what ends and what restarts it, the
          fast rule: which evaluations count, the 85 % condition, "2nd consecutive") - against `evaluate()`;
      (d) the list of evaluations with E06 value 0 - complete and precise? Find an evaluation with fuel on in which
          the E06 value is 0 and that the list does not cover, or a listed case in which the value is not 0;
      (e) the qualified engine: "every run cut; at most 1.5 s with the noise before the rise; at most 1.9 s (1862
          ms) with the noise starting during the rise; later than 1.5 s in 3 / 29 / 89 of 480 at 50k / 100k / 150k
          RPM/s" - and the sentence on the mechanism. Hunt for a later cut or a missing cut on a grid WIDER than
          P18am + P18ap (other idle speeds from 31,000 RPM, limits 60k..152k, shares 5..100 %, +20k..+200k RPM/s,
          noise start 0.3..1.0 x the limit, noise width 8 % and fixed 60 / 100 us, more offsets; also noise that
          pauses and resumes). State the latest cut you find and whether any qualified run is not cut;
      (f) dense continuing noise and noise that starts with the throttle (P18au, P18at): does the comment say or
          imply anywhere that the module trips there, or that an indication precedes the crossing by more than
          measured?
      (g) neutral wording (no ids of rounds or reviews, no history); no sentence left over from the earlier text
          that contradicts the new one (read the WHOLE header comment once, not only the diff).

V7-2  `git diff feb4640 7e12dfd -- tests/host/rpm/policy_tests.cpp`:
      (a) every row of `feb4640` is still there with the same printed text and result, except P18al and P18am; for
          these two: no number changed (compare the printed rows of both versions; the splits must add up), and the
          new wording is right (P18al "not qualified at the start of the run", "qualified during the run N";
          P18am: the E07 rule, "before the crossing (by E07 x, by E06 y)");
      (b) the generators of the new rows produce the trains their text describes (read the code: share of the
          periods, random phase range, pulse width in us at the highest speed against the 40 us floor, where the
          noise starts and whether it continues to the end, pair timing, loss model, definition of the crossing
          time, the window after reaching 1.1 x the limit, how an early E06 is handled, when a run counts as
          qualified). Name every point where a row measures something else than its text says;
      (c) where the notes say "= verification", compare the row with the numbers in the two reports of the state
          before (P18ap reproducer 60k / 31k / 25 % / 150k / 0.80 / offset 21 -> 1862 ms; P18ar; P18as both traced
          runs; P18at; P18au; P18av);
      (d) the change to the shared helper (`distRun` got options with defaults): old rows unchanged is shown by (a);
          say whether a default could silently change a train of an old row that prints no number.

V7-3  P18aq (PASS / FAIL: on the grids of P18am and P18ap every run qualified, no trip before the noise, cut by E07
      or E06 at most 2.5 s after the crossing):
      (a) it can fail: at least five mutants of the header of your own that delay or remove the cut of a qualified
          engine under continuing noise (examples: the loss run restarts at every STALE evaluation; the 1.5 s
          becomes 2.2 s; the fast rule needs 3 evaluations; the fast rule is armed only above 95 %; LOST_NOISY does
          not count; qualification is cleared by a noisy evaluation; the E06 value stays 0 for a pair candidate).
          For each: does P18aq fail; if not, which row of `tests/host/rpm/run.sh` fails; a mutant that makes the
          protection of a qualified engine weaker and survives the whole of `run.sh` is a finding - say how much
          weaker (latest cut under the mutant);
      (b) the bound: measured 1862 ms against the limit 2.5 s - which delays between the two pass unnoticed, and is
          there a row that pins the 1.5 s / 2-evaluation constants themselves (name it);
      (c) the new mutants L01..L06 of `mutate.sh`: `nice -n 10 bash tests/host/rpm/mutate.sh L01 L02 L03 L04 L05 L06`
          - they apply and are KILLED, by which rows;
      (d) the lead's rows P07c and P07d: read the code of both. Do they state what the code does (which evaluations
          count, what "the 17th" and "one evaluation period after the first" rest on - the 100 ms evaluation period
          and the row recording of `runEdges`)? Are they robust (same result with a loop jitter, another idle speed,
          another seed of the noise - try it in a copy) or do they pin an accident of this one train? Can each fail:
          at least three mutants of your own per row (other than L03..L06). Is the statement in the header comment
          and in the README (`PROJECT_CURRENT/README.md`, the sentence that defines E07 in the paragraph "Trạng thái
          và ngưỡng") the same rule?

V7-4  The skip variable `RPM_POLICY_SKIP_INFO`:
      (a) with the variable set no row that can FAIL is skipped: compare the sorted lists of row ids and kinds of a
          run with and without it; the guard in `main()` really fails the run when a listed group prints a PASS /
          FAIL row (make one do so in a copy);
      (b) `mutate.sh` with the variable: can a mutant that the complete run at `feb4640` KILLED now survive because
          the rows it failed in are skipped? INFO rows cannot fail, but a mutant can hang or crash in one: look at
          how `mutate.sh` classifies a time-out or a crash and at the lead's two complete runs
          (`SCR/tip2_mutate.log` = `feb4640` without the variable, `SCR/tip3_mutate.log` = the tip, if it is there
          when you read this): every mutant KILLED before is KILLED now; list the differences;
      (c) `git diff feb4640 7e12dfd -- tests/host/rpm/mutate.sh`: nothing else changed (the table of accepted
          survivors is the same; no mutant removed).

V7-5  Run time and totals: `tests/host/rpm/run.sh` once (PASS / FAIL / INFO totals of `rpm_tests`, `policy_tests`;
      the documents say 49 / 0 / 1 and 105 / 0 / 19); the wall time of `policy_tests` with 2 threads against
      `feb4640` (the order allowed about +20 s).

V7-6  Free hunt, at most a fifth of your effort: any statement in the header comment or in a row text that is still
      more optimistic than what you can measure, with the numbers.

## Suites

- `tests/host/run.sh` once (it also runs `tests/host/rpm/run.sh`; keep the log). Report the totals.
- Do NOT run: the complete `tests/host/rpm/mutate.sh` (the lead runs it in a clean clone), the arduino-cli compile
  (comment-only change; the lead builds both images), the dashboard harness, the server check. This section replaces
  the generic instruction to run the complete suites.
- The machine has 4 CPUs and other long jobs are running: start your own loops with `nice -n 10` and at most
  2 jobs at a time.

## Report

`fix/review2/reverify-v7-rpm.md`: one section per item with the commands, the numbers and the verdict. The report
may be committed to a public repository later: write neutrally, no host names, no e-mail addresses, no model names.
