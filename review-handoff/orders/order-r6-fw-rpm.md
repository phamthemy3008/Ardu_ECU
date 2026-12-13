# Work order r6-fw-rpm - RPM module, SIXTH round: tests and comments only (SPEC addendum A24)

Files you own: `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` (COMMENT LINES ONLY), `tests/host/rpm/**`.
Commit before this round for your files: `bcb1068` (code identical to `85a7fe9`). Read first: SPEC addendum A24 (and
A22, A23 for the background), the lead's measurement `SCR/lead_noise/summary.txt` and its tool
`SCR/lead_noise/estn.cpp` (a variant of `fix/work-r5-rpm/exp/est.cpp`; it includes `edges.h` / `sim.h` of
`fix/work-r5-rpm/exp/`; build line at the top of the summary). The notes of the previous round:
`fix/notes/X-r5-fw-rpm.md`. Your own work directory: `fix/work-r6-rpm/` (copy what you need; do not edit the lead's
or the previous engineer's directories).

Why this round exists: an independent fact check of the documentation found that the header comment understates a
measured limit, and the lead's follow-up measurement found (1) that the limit is tied to an ESTABLISHED PAIR, not to
"any reading that is not VALID", and (2) a limit that no test states: noise that continues through an acceleration
leaves the E06 value at 0, so that only E07 protects - and E07 needs a qualified engine.

## LEAD DECISIONS (binding)

R6-0  NO functional change of `RpmV2.h`. Only comment lines may change: the header with comments stripped must be
      identical to the one of `bcb1068` (show it in your result, e.g. `g++ -fpreprocessed -dD -E -P` on both and a
      checksum, or `python3 -I SCR/cmp_nocomment.py <old> <new>`). If you become convinced that a code change is
      needed, do NOT make it: describe it under open_issues with the evidence.

R6-1  Header comment, the part that describes the pair hypothesis and its limit at ppr 1 (the sentences "Limit at
      ppr 1 ..." up to "... which also defeats the acquisition"), and the comment on `contradicts()` where it
      repeats them. Reproduce before you write (your own runs; the lead's numbers are a claim to check):
      (a) "with random pulse loss after an established pair (20 % of the pulses) the E06 value can then be 0 for
          about 1 s" understates the result. Lead numbers (32 runs per loss level; a 1 s pair at idle, +50k RPM/s
          to 1.1 x limit 1 s later): 20 % loss - E06 up to 1256 ms late, later than 1 s in 2 runs, none within 2 s
          in 1; 30 % - up to 2045 ms, none in 8; 40 % - none in 23. State the size honestly and briefly (for
          example "E06 up to about 2 s late or absent; measured: ...").
      (b) The state after an established pair does not end with RELOCK_MS: after a pair that lasted longer than
          PAIR_FACT_MS the single train at CONSTANT speed stays ambiguous (reading not VALID, E06 on 2 x its
          value) for as long as the train continues, and becomes VALID again when the speed changes (lead trace:
          section 7 of the summary; acceleration 1 / 2 / 3 s after the pair gives the same loss results). Check
          this against the code path and say it correctly in the comment. If the code does something else than
          the lead's description, say what, with a trace.
      (c) Noise that has ENDED before the loss sets in (random-phase extra pulses, not a regular pair) behaves like
          pulse loss alone (summary sections 1 and 2). The comment must not suggest that any non-VALID reading
          has the long delay.
      Neutral wording: what the module does and what the limit is; no history, no ids of reviews or rounds.

R6-2  Header comment, protection paragraph: state the limit of A24 b. While there is neither a self-consistent
      train nor a pair candidate (for example an extra pulse at a random phase in about a third or more of the
      periods), the E06 value is 0 and E06 cannot trip, however fast the shaft turns; the protection is then E07,
      which needs a qualified engine (and EV:W07 when it is not qualified). Check where the code sets the E06
      value in that state and name the condition precisely.

R6-3  `policy_tests.cpp`, new rows after P18ak (same style as P18ai..P18ak; ppr 1; keep the added run time of
      `policy_tests` below about 15 s on this machine - reduce the grids rather than the number of shares):
      (a) INFO "[known limit]": one extra pulse at a random phase (0.15..0.85 of the period, width 0.08) in a
          share of the periods, starting at idle (0.20 / 0.25 x limit; limit 60k / 100k; reading VALID before) and
          CONTINUING, +50k RPM/s to 1.1 x limit from 2 s after the start of the noise, no pulse loss, engine not
          qualified: for the shares 10 / 20 / 30 / 50 / 100 % the number of runs with an E06 later than 1 s after
          the true speed crossed the limit, and with none within 2 s after reaching 1.1 x limit (E06 trips before
          the crossing are cleared and counted separately, as in estn.cpp). Lead numbers with 32 runs per share
          (2 limits x 2 idle speeds x 8 offsets): none in 0 / 0 / 21 / 32 / 20 (the last with 5 early false E06).
          Port the generator of estn.cpp with its seeds so that the counts can be compared; if yours differ, find
          out why before you write them down.
      (b) The same with a QUALIFIED engine (idle at or above 31,000 RPM with fuel on long enough to qualify before
          the noise starts; choose limit and pulse width so that the real pulse stays above the minimum pulse
          width up to 1.1 x limit - at limit 160k a 10 % pulse does not), shares 10..100 %, 50k and 150k RPM/s:
          "fuel is cut (E06 or E07) no later than 1 s after the true speed crosses the limit". Lead result: holds
          in every run. If it holds on your whole grid, make it a PIN (a check that can fail); if not, report
          where it fails and make it an INFO row. State in the row text which of E06 / E07 did the cutting.
      (c) INFO: noise that ENDS (the three kinds of estn.cpp modes 1..3 for 1 s), then 10..40 % random pulse loss,
          acceleration 0 / 0.1 / 1.0 s after the end of the noise: worst E06 latency and runs without E06 per loss
          level, next to the same numbers for loss alone (mode 4).
      (d) After an established pair (1 s) on a clean single train at constant speed for 3 s: per evaluation the
          state and the E06 value against the true speed. If "never VALID above 1.25 x the true speed, and the E06
          value is never below the true speed except for at most N evaluations right after the pair ends" holds
          on your grid with a small fixed N, pin it; otherwise an INFO row with the counts (the lead's trace shows
          one evaluation with E06 value 0 right after the pair ends, then 2 x).
      Do not change, weaken or re-word any existing check. New rows only.

R6-4  Notes: `fix/notes/X-r6-fw-rpm.md` (what you measured, the grids, the counts, where your numbers differ from
      the lead's and why).

## ACCEPTANCE

 (a) `tests/host/rpm/run.sh` green; report the new totals of `policy_tests` (PASS / FAIL / INFO) and its run time
     before / after.
 (b) R6-0 shown: comment-only change of the header (checksums of the stripped headers).
 (c) Mutation, targeted only: from `tests/host/rpm/mutate.sh` pick the mutants that touch E07 / qualification /
     the loss time and the E06 value while not VALID (list their ids and descriptions in your notes) and run them
     (`MUTATE_JOBS=2 tests/host/rpm/mutate.sh <ids>`): everything that was killed before must still be killed. If a
     new PIN kills a mutant that is on the ACCEPTED list, remove it from that list and say so. Do NOT run the
     complete `mutate.sh` (about 70 minutes): the lead runs it in a clean clone after your result.
 (d) `tests/host/run.sh` (all three suites) once at the end: green. No arduino-cli compile (the lead builds both
     images; with a comment-only change their sizes must stay 1,229,200 B and 1,282,416 B).

This order is deliberately small. Anything else you notice goes under open_issues, not into the files.
