# Verification order r6-fw-rpm - fifth and sixth RPM round (tests and comments only) and the accepted-mutant table

This is an order for an INDEPENDENT VERIFIER, not for an engineer. Nothing is to be fixed. The repository is
read-only for you. Your work directory: `fix/review2/work/reverify-r6-fw-rpm/`. State to check: the branch tip
`feb4640`.

What was done and by whom (none of it has been seen by anyone but the lead):
- Round 5: an engineer carried out `fix/orders/order-r5-fw-rpm.md`. Commit `bcb1068`; the commit before it for
  these files is `85a7fe9` = the last state of the RPM module that an independent verifier checked
  (`fix/review2/reverify-r4-fw-rpm.md`). Notes `fix/notes/X-r5-fw-rpm.md`, structured result
  `fix/notes/fix-r5-fw-rpm.result.json`, work directory `fix/work-r5-rpm/`.
- Round 6: an engineer carried out `fix/orders/order-r6-fw-rpm.md` (comment lines of `RpmV2.h`, new rows in
  `tests/host/rpm/policy_tests.cpp`). Commit `527dabb`. Notes `fix/notes/X-r6-fw-rpm.md`, result
  `fix/notes/fix-r6-fw-rpm.result.json`, work directory `fix/work-r6-rpm/`; the lead's own check of that round:
  `SCR/verify_r6rpm.out`.
- `feb4640`: the lead removed the entry of mutant R02 from the table of accepted survivors in
  `tests/host/rpm/mutate.sh`.
- The lead's own measurement tool (`SCR/lead_noise/estn.cpp`) and the port of the original firmware's algorithm
  are checked by ANOTHER verifier working in parallel (`reverify-v6-lead-measure`). You may use those outputs as a
  cross-check, but your proof must be your own.

Why it matters: the owner of the engine will decide on the basis of the header comment, the numbers in the README
and these test rows whether the over-speed protection needs a functional change before a run with fuel. A wrong or
too optimistic number can cost hardware. Try to REFUTE each claim.

Verdicts for this order: FIXED = the claim / the work holds as stated; PARTLY_FIXED = holds only with a correction
(give the corrected statement and the numbers); NOT_FIXED = wrong (give the proof); FIX_INTRODUCED_DEFECT = the round
introduced a defect. Anything else you find goes under new_defects.

## Items

V6-0  Round 5: `git diff 85a7fe9 bcb1068 -- PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h tests/host/rpm/`.
      (a) The header change is comment-only (method of your own, as in V6-1).
      (b) `policy_tests.cpp`: which rows were added or changed; every row of `85a7fe9` is still there with the same
          text and the same kind of result (PASS / INFO) - except changes that the order of that round names: list
          each and say whether it is justified.
      (c) The pin row(s) of that round (the reference time after a doubled train at ppr 1; see the order) can fail:
          at least three mutants of your own of the code they guard; for each: does the pin fail, and if not,
          which row does. What do the INFO rows of that round measure against what their text says?
      (d) `mutate.sh` lost four lines in that round: what was removed, and is the removal right (run the mutant
          concerned)?

V6-1  Comment-only change of `RpmV2.h` (R6-0). Show with a method of your own (not the lead's
      `cmp_nocomment.py`, not the engineer's checksum) that the header of `527dabb` and the one of `bcb1068` (and, in one more comparison, `85a7fe9`) are
      identical once comments are removed (for example `g++ -fpreprocessed -dD -E -P` on both, or compare the
      object code / the output of the complete `rpm_tests` and `policy_tests` built against each header).
      Also: the header at the tip `feb4640` is byte-identical to the one of `527dabb`.

V6-2  The changed comment text (R6-1, R6-2): `git diff bcb1068 527dabb -- PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h`.
      Take every sentence that states a behaviour or a number and check it against the code path and against a
      measurement of your own (the engineer's rows of V6-3 are a claim, not a proof). In particular:
      (a) the state after an established pair: what exactly keeps it alive and what ends it (name the variables
          and the conditions); is "as long as the train continues and each value is 0.8..1.25 x the one before"
          the right condition; are the examples (constant speed: without end; +50k RPM/s from 20,000 RPM or more
          stays in it and E06 trips at about half the limit; a faster relative rise ends it) right?
      (b) the measured numbers of the pair + loss case (20 % / 30 % / 40 % loss; no loss);
      (c) the protection paragraph: in which evaluations is the E06 value 0 (no measurement / no self-consistent
          train / no pair candidate) - is the list complete and precise; the numbers of the continuing-noise case
          (shares 20 / 30 / 50 / 100 %);
      (d) the statement for a QUALIFIED engine ("fuel cut by E07 or E06 at most about 1.5 s after the true speed
          crossed the limit" or whatever the final text says): find the worst case yourself on a grid that is
          wider than the engineer's (limits, idle speeds from 31,000 RPM, shares, +20k / +50k / +150k RPM/s, pulse
          width, offsets) - is there a run in which a qualified engine is NOT cut, or cut later than stated?
          Explain the mechanism of the latest cut you find.
      (e) Neutral wording (no ids of rounds or reviews, no history).

V6-3  New test rows P18al, P18am, P18an (INFO) and P18ao (PIN) in `tests/host/rpm/policy_tests.cpp`:
      (a) `git diff bcb1068 527dabb -- tests/host/rpm/` consists of additions only; no existing check was changed,
          weakened, re-worded or re-ordered so that it can no longer fail (compare the PASS / FAIL / INFO names
          of the two versions: every old row must still be there with the same text and result).
      (b) P18ao can fail: write at least four mutants of the header of your own that break what the row states
          (for example: the reading becomes VALID at 2 x the true speed after an established pair; the E06 value
          stays 0 while the pair state persists; the persistence is removed; the kept reference is replaced by
          the pair value) and show for each whether P18ao fails, and if not, which other row fails. A mutant that
          changes behaviour and survives the whole of `tests/host/rpm/run.sh` is a finding.
      (c) The INFO rows print what the header comment, the README and the notes quote from them (run
          `policy_tests`, compare number by number; the README is `PROJECT_CURRENT/README.md`, the bullet
          "`ppr 1`" and the paragraph "Giới hạn đã biết").
      (d) The generators of the new rows produce the trains they describe (read the code: share of the periods,
          random phase range, pulse width, where the noise starts and whether it really continues to the end,
          the definition of the crossing time, how an E06 before the crossing is handled, when the engine counts
          as qualified). Name every point where a row measures something else than its text says.
      (e) Run time of `policy_tests` before / after (the order allowed about +15 s).

V6-6  Free hunt, at most a fifth of your effort: anything in these two rounds that makes one of these statements
      of the README / the final report wrong or too optimistic: "E06 is blind under continuing noise while the
      engine is not qualified"; "a qualified engine is cut by E07 or E06, at the latest about 1.5 s after the
      crossing"; "after an established pair + loss E06 can be up to about 2 s late or absent"; "loss alone: E06 at
      most about 0.7 s late at 40 % loss, never missing".

V6-7  `feb4640`: `git diff 527dabb feb4640 -- tests/host/rpm/` removes only the R02 entry of the ACCEPTED table.
      Run `nice -n 10 bash tests/host/rpm/mutate.sh R02` (about 3 minutes): the mutant still applies (not INVALID)
      and is KILLED - by which rows? Is there any reason why this mutant should have stayed an accepted survivor?

## Suites

- `tests/host/rpm/run.sh` and `tests/host/run.sh` once each (the second also runs the first: once is enough if you
  keep the log). Report the PASS / FAIL / INFO totals.
- Do NOT run: the complete `tests/host/rpm/mutate.sh` (80 minutes; the lead is running it in a clean clone right
  now), the arduino-cli compile (comment-only change; the lead builds both images), the dashboard harness, the
  server check. This section replaces the generic instruction to run the complete suites.
- The machine has 4 CPUs and other long jobs are running: start your own loops with `nice -n 10` and at most
  2 jobs at a time.

## Report

`fix/review2/reverify-r6-fw-rpm.md`: one section per item with the commands, the numbers and the verdict. The report
may be committed to a public repository later: write neutrally, no host names, no e-mail addresses, no model names.
