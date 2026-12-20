# Verification order v6-lead-measure - the lead's over-speed measurements at ppr 1 and the port of the original algorithm

This is an order for an INDEPENDENT VERIFIER, not for an engineer. Nothing is to be fixed. The repository is
read-only for you. Your work directory: `fix/review2/work/reverify-v6-lead-measure/`. State to check: the branch tip
`feb4640` (the RPM header has been unchanged in code since `85a7fe9`).

What was done and by whom:
- The LEAD measured the over-speed behaviour of the RPM module at ppr 1 with a tool of his own
  (`SCR/lead_noise/estn.cpp`, results and build line in `SCR/lead_noise/summary.txt`) and ported the RPM algorithm
  of the ORIGINAL firmware to the host (`SCR/lead_noise/estold.cpp`; the original sketch is
  `SCR/old_main.ino` = `git show origin/main:PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`) to compare
  old and new (`cmp_old_new.sh`, `cmp_old_new2.sh`, `cmp_old_new3.sh` and their `.out` files; summary section 9).
  Nobody but the lead has checked the tool, the port or these tables.
- The numbers are quoted in `PROJECT_CURRENT/README.md` (bullet "`ppr 1`"), the header comment of `RpmV2.h`, the
  final report for the owner (`review-handoff/BAO_CAO_CUOI.md`, section 4 A-C with the old-versus-new table),
  `review-handoff/SPEC.md` addendum A24 e and the pull-request description (`SCR/pr44_body_final.md`).
  The lead's map of which claim rests on which file: `fix/notes/X-v6-lead-measure.md`.
- The test rows that an engineer added from these measurements (P18al..P18ao of
  `tests/host/rpm/policy_tests.cpp`) are checked by ANOTHER verifier working in parallel (`reverify-r6-fw-rpm`).

Why it matters: the owner of the engine will decide on the basis of these numbers whether the over-speed protection
needs a functional change before a run with fuel. A wrong or too optimistic number can cost hardware; a wrong "the
old firmware did better here" costs the owner's trust in the new module for no reason. Try to REFUTE each claim.

Verdicts for this order: FIXED = the claim / the work holds as stated; PARTLY_FIXED = holds only with a correction
(give the corrected statement and the numbers); NOT_FIXED = wrong (give the proof); FIX_INTRODUCED_DEFECT = the round
introduced a defect. Anything else you find goes under new_defects.

## Items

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

V6-8  The statements built on these tables, each against your own runs (give the corrected sentence where one does
      not hold): (1) "E06 is blind under continuing noise while the engine is not qualified: no E06 within 2 s in
      21 of 32 runs at a 30 % share and in 32 of 32 at 50 %"; (2) "after an established pair + pulse loss E06 can be
      up to about 2 s late or absent"; (3) "loss alone: E06 at most about 0.7 s late at 40 % loss, never missing";
      (4) "`EV:W07` is reported in every run of the continuing-noise case" (32 of 32 at every share) - is the
      warning really there before the true speed crosses the limit, and how long before; (5) the operator rule
      "with fuel on, if `SIG` is not `OK` or `EV:W07` appears, do not open the throttle; if it lasts longer than
      1-2 s, stop": in the runs where E06 is late or absent, does the operator see `SIG` != OK or `W07` early
      enough for this rule to work? Give the numbers (how long before the crossing each indication is present).

V6-9  Free hunt, at most a fifth of your effort: a case at ppr 1 or ppr 2 in which the new module gives NO over-speed
      trip and NO warning (`SIG` = OK, no `W07`) while the true speed is above the limit for more than 0.5 s.

## Suites

- Build and run only your own experiments and the lead's tools (`estn`, `estold`, the `cmp_old_new*.sh` scripts);
  `tests/host/rpm/run.sh` once if you need the rows. This section replaces the generic instruction to run the
  complete suites.
- Do NOT run: `tests/host/rpm/mutate.sh`, the arduino-cli compile, the dashboard harness, the server check.
- The machine has 4 CPUs and other long jobs are running: start your own loops with `nice -n 10` and at most
  2 jobs at a time. Long grids: write the outputs to files in your work directory as you go.

## Report

`fix/review2/reverify-v6-lead-measure.md`: one section per item with the commands, the numbers and the verdict; a
table "claim / lead's number / your number" for V6-4, V6-5 and V6-8; the list of deviations of the port. The report
may be committed to a public repository later: write neutrally, no host names, no e-mail addresses, no model names.
