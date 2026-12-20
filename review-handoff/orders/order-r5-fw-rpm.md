# Work order r5-fw-rpm - RPM module, FIFTH round: tests and comments only (SPEC addendum A22)

Files you own: `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` (COMMENT LINES ONLY), `tests/host/rpm/**`.
Commit before this round for your files: `85a7fe9`. Its independent verification: `fix/review2/reverify-r4-fw-rpm.md`
(verdicts R4-1 FIXED, R4-2 FIXED, R4-3 PARTLY_FIXED; three new low points). The verifier's experiments are under
`fix/review2/work/reverify-r4-fw-rpm/` (read-only; `NOTES.md` explains them; `exp/dd.cpp` = differential random
driver, `exp/est.cpp` / `estt.cpp` = pair at idle then acceleration with pulse loss, `exp/gap.cpp` / `gapt.cpp` = real
acceleration across a noise gap; `v/<name>/` = header variants). Copy what you need into your own work directory
`fix/work-r5-rpm/`.

## LEAD DECISIONS (binding)

R5-0  NO functional change of `RpmV2.h` in this round. Only comment lines may change: the header with comments
      stripped must be identical to the one of `85a7fe9` (show it: `g++ -fpreprocessed -dD -E -P` on both, or an
      equivalent comparison, in your result). If you become convinced that a code change is needed, do NOT make it:
      describe it under open_issues with the evidence. The lead decided to keep the ppr-1 rule of round 4 and to
      document its cost (R5-2).

R5-1  Mutant B06 (`keepRef = true; refMs_ = nowMs;` - a ppr-1 doubled train refreshes the reference time) is NOT an
      acceptable survivor. The report (Q4) shows that it is worse than the header: VALID rows at 2 x the true speed
      (dd family 4, seed 1, run 2236: 57389 while the truth is 28694; the refreshed reference never dies and an evenly
      spaced lead-out is then taken as VALID), more wrong VALID rows (run 413), an E06 136 ms later (family 3,
      run 1823, limit 40k) and 2 more E07.
      (a) Add a pin to `policy_tests.cpp` that passes on the current header and FAILS on B06: at ppr 1 a doubled
          train at idle speed that lasts longer than RELOCK_MS, followed by an evenly spaced lead-out, gives no
          VALID row more than 25 % above the true speed. Start from the reported run, then vary it (at least two
          speeds and three offsets) so that the check does not hang on one phase; every run of the grid must pass
          on the current header. If part of a reasonable grid fails on the current header too, do not hide it:
          report the counts (current header against B06), pin the part that separates the two and put the rest
          into an INFO row.
      (b) Remove B06 from ACCEPTED in `mutate.sh`. Re-read the reasons of the other accepted mutants of round 4
          (B08, B09): the report found them identical to the header in 20,000 ppr-2 runs each - nothing to change
          unless you find otherwise.

R5-2  The limit of "new defect 1" of the report is ACCEPTED and gets documented, not fixed: at ppr 1 a real step of
      1.8..2.2 x across a signal gap, or while a pair is established, is not believed until the reference expires
      (RELOCK_MS). The reading stays not VALID (E07 when qualified; qualification is delayed); the E06 value
      follows the higher candidate, so over-speed protection is unaffected on a clean train; with random pulse
      loss after an established pair the E06 value can be 0 for up to about 1 s (est family: worst 35 ms -> 1044 ms
      at limit 60k with 20 % loss; more than 1 s late in 186 of 3708 measured runs without the rule and 188 with it).
      (a) `RpmV2.h`, comment lines only: state this next to the ppr-1 rule - in the comment on `contradicts()` and
          in the part of the header comment that describes the pair hypothesis and the limits. Correct the
          rationale there: `contradicts()` is also applied to a self-consistent single train on the ppr-1 path for
          ambiguous trains, and that train can be the real speed after a fast acceleration across a gap (the
          report, section "gap.cpp", shows it from traces). Neutral wording: what the module does and what the
          limit is; no history, no ids of reviews or rounds.
      (b) `policy_tests.cpp`: one INFO row "[known limit]" for the est family (ppr 1, a pair at idle, then an
          acceleration above the limit with random pulse loss): how many runs of a small grid have the E06 more
          than 100 ms / more than 1 s after the true speed crosses the limit, and how many have none.
      (c) `policy_tests.cpp`: the gap case (ppr 1, a real acceleration of about 2 x across a noise gap, clean train
          afterwards). Preferred: a PIN "while the reading is not VALID after the gap, the E06 value follows the
          true speed (within the usual tolerance)", if that holds in every run of your grid, plus the counts of
          E07 in an INFO row. If the pin does not hold everywhere, report where and make all of it an INFO row.
      Keep the added run time of `policy_tests` small (a few seconds on this machine).

R5-3  Notes: `fix/notes/X-r5-fw-rpm.md` (what you measured, the grids, the counts on the current header and on B06).
      State there that the explanation of the 7 additional E07 runs of the gap experiment in the round-4 notes is
      corrected by the report: the first candidate after the gap is the real accelerated train, not a pair formed
      by noise.

## ACCEPTANCE

 (a) `tests/host/rpm/run.sh` green; report the new totals of `policy_tests` (PASS / FAIL / INFO) and its run time.
 (b) The new pin of R5-1 fails on B06 (quote the failing line) and passes on the current header; say which other
     mutants of `mutate.sh` it kills, if any.
 (c) Targeted mutation run only: `MUTATE_JOBS=2 tests/host/rpm/mutate.sh B01 B02 B03 B04 B05 B06 B07 B08 B09 J01 J02
     J03 J04 J05 J06 J07 K06` - B06 KILLED, the others as before (B08, B09 accepted survivors). Do NOT run the complete
     `mutate.sh` (about 70 minutes): the lead runs it in a clean clone after your result.
 (d) R5-0 shown: comment-only change of the header.
 (e) `tests/host/run.sh` (all three suites) once at the end: green. No arduino-cli compile (the lead builds both
     images; with a comment-only change their sizes must stay 1,229,200 B and 1,282,416 B).

This order is deliberately small. Anything else you notice goes under open_issues, not into the files.
