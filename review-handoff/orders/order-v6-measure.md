# Verification order r6-fw-rpm - sixth RPM round (tests and comments) and the lead's measurements (SPEC addendum A24)

This is an order for an INDEPENDENT VERIFIER, not for an engineer. Nothing is to be fixed. The repository is
read-only for you. Your work directory: `fix/review2/work/reverify-r6-fw-rpm/`.

What was done and by whom:
- An engineer carried out `fix/orders/order-r6-fw-rpm.md` (comment lines of `RpmV2.h`, new rows in
  `tests/host/rpm/policy_tests.cpp`). Commit of the round: `527dabb`; commit before it for these files: `bcb1068`.
  Notes: `fix/notes/X-r6-fw-rpm.md`; work directory `fix/work-r6-rpm/`.
- The LEAD measured the over-speed behaviour of the module at ppr 1 with a tool of his own
  (`SCR/lead_noise/estn.cpp`, results and build line in `SCR/lead_noise/summary.txt`) and ported the RPM algorithm
  of the ORIGINAL firmware to the host (`SCR/lead_noise/estold.cpp`; the original sketch is
  `SCR/old_main.ino` = `git show origin/main:PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`) to compare
  old and new (`cmp_old_new.sh`, `cmp_old_new2.sh`, `cmp_old_new3.sh` and their `.out` files; summary section 9).
  Nobody but the lead has checked the port or these tables. The owner of the engine will decide on the basis of
  these numbers whether the over-speed protection needs a functional change before a run with fuel. A wrong or too
  optimistic number can cost hardware; a wrong "the old firmware did better here" costs the owner's trust in the
  new module for no reason. Try to REFUTE each claim.

Verdicts for this order: FIXED = the claim / the work holds as stated; PARTLY_FIXED = holds only with a correction
(give the corrected statement and the numbers); NOT_FIXED = wrong (give the proof); FIX_INTRODUCED_DEFECT = the round
introduced a defect. Anything else you find goes under new_defects.

## Items

V6-1  Comment-only change of `RpmV2.h` (R6-0). Show with a method of your own (not the lead's
      `cmp_nocomment.py`, not the engineer's checksum) that the header of `527dabb` and the one of `bcb1068` are
      identical once comments are removed (for example `g++ -fpreprocessed -dD -E -P` on both, or compare the
      object code / the output of the complete `rpm_tests` and `policy_tests` built against each header).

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

V6-4  The lead's tool `SCR/lead_noise/estn.cpp` and the sections 1..8 of `SCR/lead_noise/summary.txt`:
      (a) read the tool: does each mode build the train the summary describes; are "late", "none within 2 s" and
          "early" computed as described; is anything in the set-up unrealistic in a way that would change a
          conclusion (pulse width against the minimum pulse width in force, the evaluation cadence, the fuel flag
          and the qualification, the reference time of the latency)?
      (b) rebuild it (build line at the top of the summary) and re-run the tables behind these statements;
          compare with the summary:
          - continuing noise, engine not qualified, no loss, +50k RPM/s: shares 5 / 10 / 20 / 30 / 50 / 75 /
            100 % -> E06 at most 68 / 382 / 1327 ms late, none within 2 s in 21 / 32 / 32 / 20 of 32 (5 early at
            100 %);
          - pair for 1 s + loss 0 / 10 / 20 / 30 / 40 %, +50k RPM/s: early 14 of 32 without loss; no E06 in
            0 / 1 / 8 / 23 of 32; worst 40 / 267 / 1256 / 2045 ms;
          - loss alone and noise that ended: none missing, worst latencies as in sections 1 and 2;
          - at +20k RPM/s: after a pair without loss E06 at about half the limit in 32 of 32.
      (c) the engineer says he reproduced sections 1, 2, 3, 5, 7 "exactly": is that an independent reproduction
          (own generator in `policy_tests.cpp`) or a re-run of the lead's binary? Say which.

V6-5  The port `SCR/lead_noise/estold.cpp` against the ORIGINAL sketch `SCR/old_main.ino`:
      (a) line by line: `rpmISR()`, `updateRpm()`, everything they call, the over-speed check and the cadence at
          which `loop()` calls them, for the case the port claims to model ("starter off, pump on above the safe
          pulse width, no start transition"). Types, integer widths and wrap-around, initial values, the default
          settings (`rpmMinPulseUs`, pulses per revolution, the limit, the mask ratio, the median length, the EMA
          constants, the slew limits, the outlier guard), the order of operations inside one evaluation. List
          EVERY deviation of the port and say whether it can change a result of section 9.
      (b) is the modelled case the relevant one? What changes in the original when the starter is on or in a
          transition (adaptive map, other slew limit) - would the old algorithm then behave differently in the
          compared scenarios (acceleration after a start)?
      (c) the three statements: (1) at the original default limit (160,000) the old over-speed check can never
          trip; (2) the 450 us raw-edge filter rejects every pulse above about 133,000 RPM; (3) on a clean train
          at limit 60,000, +50k RPM/s from 12,000..15,000 RPM, the old reading collapses to 0 and there is no E06
          (16 of 16), while at +20k RPM/s it trips about 0.3 s late. Prove or refute each from the original
          source and with a run.
      (d) rebuild `estold` and `estn`, re-run `cmp_old_new.sh`, `cmp_old_new2.sh`, `cmp_old_new3.sh` and compare
          with the `.out` files line by line.
      (e) the conclusion (SPEC A24 e, summary section 9, final report section 4 A table): "the new module is not
          worse than the original in any measured case except one band: a continuing sparse random-phase extra
          pulse (about 30..75 % of the periods), engine not qualified, a low limit (60k) and a gentle acceleration
          (+20k RPM/s), where the original cut in 16 / 16 / 12 of 16 runs and the new module has no E06 in
          10 / 16 / 13 of 16". Is the band described correctly? Look for OTHER cases in which the original cuts
          and the new module does not (other limits 40k..160k, +10k / +30k RPM/s, other pulse widths, a different
          `rpmfilter` setting of the original - the environment variable `FILT` of `estold`, noise bursts instead
          of one pulse, loss + noise together). Report each with the command line.

V6-6  Free hunt, at most a fifth of your effort: anything in this round or in the lead's measurement that makes one
      of these statements of the final report wrong or too optimistic: "E06 is blind under continuing noise while
      the engine is not qualified"; "a qualified engine is cut by E07 or E06"; "after an established pair + loss
      E06 can be up to about 2 s late or absent"; "loss alone: E06 at most about 0.5 s late at 40 % loss, never
      missing".

## Suites

- `tests/host/rpm/run.sh` and `tests/host/run.sh` once each (the second also runs the first: once is enough if you
  keep the log). Report the PASS / FAIL / INFO totals.
- Do NOT run: the complete `tests/host/rpm/mutate.sh` (70 minutes; the lead runs it in a clean clone), the
  arduino-cli compile (comment-only change; the lead builds both images), the dashboard harness, the server check.
- The machine has 4 CPUs and another long job may be running: start your own loops with `nice -n 10` and at most
  2 jobs at a time.

## Report

`fix/review2/reverify-r6-fw-rpm.md`: one section per item with the commands, the numbers and the verdict; a table
"claim / lead's number / your number" for V6-4 and V6-5; the list of deviations of the port. The report may be
committed to a public repository later: write neutrally, no host names, no e-mail addresses, no model names.
