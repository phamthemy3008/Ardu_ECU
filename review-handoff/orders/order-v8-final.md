# Verification order v8-final - the follow-up of the second RPM verification (tests, comments) and the texts for the owner

> Status: this verification was started on 20/12 and stopped after about 7 minutes, before any report; it was not run
> again (see `review2/docs-carry-forward.md` N.13). The order is kept so that it can be run later against `88b7662`.

This is an order for an INDEPENDENT CHECKER, not for an engineer. Nothing is to be fixed and nothing is to be
written into the repository. Your work directory: `fix/review2/work/reverify-v8-final/`. State to check: the branch
tip `88b7662` (`git log --oneline feb4640..HEAD` lists the commits of 20/12; the last one that touches code, tests
or product documentation is `77fdba6`).

Why: the owner of the engine decides on the basis of these texts whether and how to run the engine with fuel. On
20/12 six independent verifications found 40 points in what the lead had written: wrong, too optimistic or
incomplete statements and, in the sixth report, a gap in the test coverage (reports below). The lead corrected all of it ALONE, twice: after the first
five reports (texts, commits `d285ce0`, `e57f29d`, the final report) and after the sixth, `reverify-v7-rpm.md`
(commits `e8e619d`, `77fdba6`: two test rows rewritten, a new row, new mutants, comment and README sentences).
Nobody else has read or run these corrections. The lead's record in this project: the lead wrote more optimistically than
the data, generalised from grids that were too narrow, mis-stated what a measurement window meant, and the lead's own pin
rows of the previous step were too weak to fail on two weakened variants of the protection. The lead may now have
mis-copied numbers, attached a number to the wrong experiment, written a test that again cannot fail, or
over-corrected (a sentence more alarming than the data makes the owner distrust protections that work).
Try to REFUTE. Assume nothing is right until you have seen the evidence yourself.

Verdicts: FIXED = every claim of the item that you checked holds; PARTLY_FIXED = the item has wrong or misleading
claims (list each: where, what it says, what the evidence says, a corrected sentence); NOT_FIXED = wrong in
substance. Put every wrong claim also under new_defects (severity high = could lead the owner to an unsafe decision
or a wrong decision about the open questions, or a pin that cannot fail on a weaker protection; medium = a wrong
number or a wrong statement about what was verified; low = imprecise wording) with the evidence location.

## Part A - tests and comments of commit `e8e619d` (do this part first; about a third of your effort)

A1  `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` against `7e12dfd`: comment lines only? (compare without
    comments, or compare the object files of a small translation unit).
A2  `tests/host/rpm/policy_tests.cpp`, helper `EvalTrace` / `runTraced` and the observer added to
    `tests/host/rpm/edges.h`: does the trace repeat the module's evaluation clock exactly (read `update()` in
    `RpmV2.h`)? Can its self-check (`sync`) fail on a correct module, or stay silent when the trace is off by one
    loop pass?
A3  Rows P07c and P07d as rewritten. The previous verifier (report `reverify-v7-rpm.md`, items "A2b", "A3e"; work
    dir `fix/review2/work/reverify-v7-rpm/`) showed that a loss run of 1.599 s and a fast rule armed from 86..87.4 %
    of the limit passed every row. Build your own variants of the two E07 rules (the block is quoted in the report)
    and run `policy_tests`: which fail, which pass? At least: loss run `>=`, +1 ms, +50 ms, +99 ms, -50 ms; fast
    rule threshold 85.1 %, 85.3 %, 86 %, 87.4 %, 84.9 %, 84.7 %; count 1 / 3; evaluation period 99 / 101 ms. Name
    the smallest deviation of each constant that is NOT caught and say whether it could matter for the engine. Are
    the rows deterministic (run them three times, with 1 and with 4 threads: `policy_tests 1`, `policy_tests 4`)?
    Does any assertion of the two rows depend on the host or on timing?
A4  New INFO row P18aw (group `noiseThrough`): does it run the grid it prints (1,728 runs; limit 60k; idle 31k /
    35k; shares 20 / 25 / 30 %; rise 0.5 / 1 / 2 s after the noise started; 100k / 150k / 200k RPM/s) and are the
    printed numbers what the runs give (latest 1774 ms; later than 1.5 s in 32 / 39 / 62 of 576)? Compare with the
    previous verifier's own grid (1759 ms, 166 of 50,400). Row P18aq: the bound is now 2.0 s over the grids of
    P18am, P18ap and P18aw (latest 1862 ms) - can the row fail (does it fail on a loss run of 1.7 s)?
A5  `tests/host/rpm/mutate.sh`: L08..L13 do what their text says. L13 is listed as ACCEPTED with the reason "E07
    comes at the same evaluation or earlier, never later; it differs only in a sequence no row has". Is that true?
    Try to construct an edge sequence in which the variant trips LATER than the unmodified module or not at all
    (that would make the acceptance wrong), and say how plausible the sequence is in which it trips earlier.
A6  The comment sentences of `RpmV2.h` changed in `e8e619d` (`git diff 7e12dfd e8e619d -- <header>`): every number
    against its source (a row of `policy_tests`, or the line of `reverify-v7-rpm.md` it was taken from).

## Part B - the texts (read the diffs: `git diff feb4640 HEAD -- <file>`; for the report read the file)

T1  `PROJECT_CURRENT/README.md`: section "Cảm biến RPM: chọn `ppr` và giới hạn đã biết" (the `ppr 1` bullets and
    the line about the reading lagging during a fast rise), the RPM bullet of "Giới hạn đã biết", the table of test
    results; `tests/host/README.md` (numbers).
T2  `server.js`: four sentences of the assistant prompt (cost of a real doubling after a gap; established pair +
    pulse loss; NOISY; the operator rule for `SIG` other than `OK` / `EV:W07`). `review-handoff/server/check.sh`:
    the pinned strings must be exactly the new sentences; no check removed or weakened
    (`git diff feb4640 HEAD -- review-handoff/server/check.sh`). Short check; do not run the server check.
T3  The final report for the owner (Vietnamese) `review-handoff/BAO_CAO_CUOI.md` - THE MOST IMPORTANT TEXT: the
    update box at the top; section 0 (all points); section 1 (both tables and the paragraph between them); section
    3 items 4 and 5; section 4 paragraphs (A), (B), (C), (D), "Cái giá của quy tắc vòng 4", "Hiếm"; section 5
    decisions 1 and 4; section 7 items 7, 9 and 10; sections 8 and 9.
T4  `review-handoff/SPEC.md` addenda A25 and A26 and `review-handoff/review2/docs-carry-forward.md` section N (N.1
    to N.12; the record for whoever continues): same facts as the sources; anything in sections A..M that N should
    have corrected and did not.
T5  The pull-request description that will replace the published one: `SCR/fix7/pr44_body_final.md` (Vietnamese).
T6  `review-handoff/README.md` (status block of 20/12) and `review-handoff/RESUME.md` (table "Kiểm tra mốc xuất
    phát", status paragraph): same facts as the logs of the runs.
T7  Consistency: the header comment of `RpmV2.h` must state the same facts and numbers as T1 / T3 for: the state
    after an established pair, pair + loss, noise that ended, continuing noise (not qualified / qualified), the
    warning time before the crossing, the evaluations with an E06 value of 0.

## Where the evidence is

- The six verification reports of 20/12: `review-handoff/review2/reverify-r6-fw-rpm.md`, `reverify-v6-lead-measure.md`,
  `reverify-v6-text-a.md`, `reverify-v6-text-b.md`, `reverify-r3-web.md` (state `feb4640`) and `reverify-v7-rpm.md`
  (state `7e12dfd`); their work directories `fix/review2/work/reverify-*/` (raw outputs, tools); structured results
  `review-handoff/notes/reverify-*.result.json` (`new_defects`).
- The rows of `tests/host/rpm/policy_tests` at the tip (build and run: `tests/host/rpm/run.sh`, about 2 minutes;
  rows P18ai..P18aw, P07a..P07d and the "[known limit]" INFO rows print measured numbers).
- The lead's check of this step: `SCR/fix8/verify_r8.out` (script `SCR/fix8/verify_r8.sh`; the accepted mutant was
  run afterwards: `SCR/fix8/verify_r8_l13.log`). The lead's quick measurement for decision 1 (c): `SCR/fix7/optc/`.
- The runs of the check suites that the texts quote: `SCR/tip4_suites.out` and `SCR/tip4_*.log` (clean clone of
  `77fdba6`; the complete mutation run may still be running while you work - say which numbers you could not
  check), `SCR/tip3_*.log` (`7e12dfd`), `SCR/tip2_*.log` (`feb4640`).
- The lead's measurement `SCR/lead_noise/summary.txt` with its raw outputs, tools `estn.cpp` / `estold.cpp`.
- The repository at the tip (firmware `PROJECT_CURRENT/Firmware/ECU_ManualV1/`, dashboard
  `PROJECT_CURRENT/Tools/index.html`, server `server.js`, tests `tests/host/`), the original firmware
  `SCR/old_main.ino`. Decision record: `review-handoff/SPEC.md` addenda A25, A26. Lead's log: `SCR/LEAD_LOG.md`.

## What to check in part B

(a) NUMBERS: every number in a changed sentence against its source (line of a report, a raw file, a test row).
    Name the source of each number you confirm; for each number you cannot find a source for, say so (new_defects,
    medium: "no evidence").
(b) SCOPE: every "every run", "never", "at most", "always", "from X on": does the grid behind it support it? Name the
    grid (limits, speeds, rates, runs, window). A number measured on one cell must not read as a general bound.
(c) DIRECTION: is anything still more optimistic than the data? Is anything now more pessimistic or more alarming
    than the data (a rare case worded as the usual one, "blind" where a late cut was measured)?
(d) CONSISTENCY: the same fact in README / assistant prompt / header comment / final report / PR description /
    carry-forward N / A25 / A26 must carry the same number and the same scope. List every difference.
(e) THE OPERATOR RULE (README, prompt, report sections 0 and 8, PR): one wording everywhere? Does the evidence
    support it as worded (lead times of `SIG` other than `OK` and of `EV:W07` before the crossing, including the
    shorter ones of `reverify-v7-rpm.md`)? Is there a measured situation in which an operator who follows the rule
    still gets an over-speed that nothing cuts and that the texts do not name?
(f) DECISION 1 of the report (section 5): are the options (a)..(d) described fairly, with their costs; is anything
    claimed about an option that nobody measured (the text must say "not measured"); does the recommendation follow
    from the evidence?
(g) WHAT WAS VERIFIED: section 1 of the report, its section 7 items 7, 9 and 10, the update box, the PR paragraph
    "Mức độ kiểm chứng", `review-handoff/README.md`: counts of findings (35 = 9 + 15 + 6 + 4 + 1 of the first five
    reports, 10 medium; 5 of `reverify-v7-rpm.md`), who verified what, and - important - that the corrections after
    `reverify-v7-rpm.md` and all rewritten texts had only the lead's own check when the texts were written. The
    texts must not claim more.
(h) MISSING: go through `new_defects` of `notes/reverify-v7-rpm.result.json` and of the five result files of the
    first batch. For EACH entry: addressed in the texts / in the tests - or not. List every entry that is not
    addressed or only half addressed.

## How to work

- Do not modify the repository; no git write command. Scratch files only in your work directory (copy the files you
  mutate there; build with the flags of `tests/host/rpm/run.sh`).
- You do not need to re-run the long grids of the RPM reports; their raw outputs are in the work directories.
  Re-run a single cell where a number looks doubtful. Do not run the dashboard harness, the server check, the
  complete `mutate.sh` or arduino-cli (the lead's suite run is using the machine: use `nice -n 10`, at most 2 jobs).
- Report: `fix/review2/reverify-v8-final.md` (English): part A item by item (with the table of your variants: caught
  by which row / not caught), then one section per text with CONFIRMED / WRONG / MISLEADING / NOT CHECKED lists,
  the table for (h), and the corrected sentences (in Vietnamese where the text is Vietnamese). Budget: about 130
  tool calls; say what you did not check.
