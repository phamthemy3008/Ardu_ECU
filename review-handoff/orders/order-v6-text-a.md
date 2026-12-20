# Verification order v6-text-a - operator-facing texts against the evidence: README, assistant prompt, pull-request description (SPEC addendum A24)

This is an order for an INDEPENDENT CHECKER, not for an engineer. Nothing is to be fixed and nothing is to be
written into the repository. Your work directory: `fix/review2/work/reverify-v6-text-a/`. State to check: the branch tip
`feb4640` (`git log --oneline origin/main..HEAD` lists the commits).

Why: the owner of the engine decides on the basis of these texts whether and how to run the engine with fuel. In
this project the lead's own wording was wrong several times (a delay stated as "about 1 s" that is up to about 2 s
or never; "the weak spot is any reading that is not valid" that was too wide; "not a regression" stated without a
comparison). A wrong or too optimistic sentence can cost hardware or cause a fire; a too pessimistic one makes the
owner distrust protections that work. Try to REFUTE every factual claim. Assume nothing is right until you have seen
the evidence yourself.

Verdicts for this order: FIXED = every claim of the item that you checked holds; PARTLY_FIXED = the item has wrong
or misleading claims (list each: where, what it says, what the evidence says, a corrected sentence); NOT_FIXED = the
item is wrong in substance. Put every wrong claim also under new_defects (severity high = could lead the owner to an
unsafe decision or to a wrong decision about the open questions; medium = a wrong number or a wrong statement about
what was verified; low = imprecise wording) with the evidence location.

Verdicts for this order: FIXED = every claim of the item that you checked holds; PARTLY_FIXED = the item has wrong
or misleading claims (list each: where, what it says, what the evidence says, a corrected sentence); NOT_FIXED = the
item is wrong in substance. Put every wrong claim also under new_defects (severity high = could lead the owner to an
unsafe decision or to a wrong decision about the open questions; medium = a wrong number or a wrong statement about
what was verified; low = imprecise wording) with the evidence location.

## The texts

T1  `PROJECT_CURRENT/README.md`:
    (a) section "Cảm biến RPM: chọn `ppr` và giới hạn đã biết" - the bullet "`ppr 1`" with all its sub-bullets and
        the bold operator rule; the bullet "`ppr 2`" only for consistency with (a);
    (b) the description of `RNOISE` in the serial-protocol section (search "`NOISY`");
    (c) section "Giới hạn đã biết": the bullets "RPM", "Nút dừng cứng", "Dừng";
    (d) the test numbers quoted in this README and in `tests/host/README.md` (numbers of tests, PASS / FAIL / INFO,
        mutants, image sizes).
T2  `server.js`: the assistant prompt, the lines about `RNOISE` (AMBIG, UNTRUSTED, NOISY), about the delay of E06
    after an established pair, and about `EV:W07` (search "Sau một đợt xung đôi", "NOISY =", "W07"). Does each
    sentence say what the firmware does (`ECU_ManualV1.ino`, `RpmV2.h`) and what was measured?
    The lead changed the prompt three times after its last independent verification
    (`review-handoff/review2/reverify-server2-lead.md`, state `0776669`): commits `9764ee5`, `918bbd8`, `e16f957`.
    Nobody else has read these changes. `git diff 0776669 feb4640 -- server.js`: (i) only prompt text and comments
    changed - no route, header, limit, handler or constant; (ii) EVERY changed or added sentence against the
    firmware and the dashboard at the tip, not only the lines named above; (iii) the changes of
    `review-handoff/server/` in the same commits only add or tighten checks (none removed or weakened), and the
    new checks can fail (read them; you may run `review-handoff/server/check.sh` WITHOUT `--slow` once, localhost
    only, with `CHECK_WORK=<a directory under your work directory>`).
T3  `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h`: the header passages "Limit at ppr 1 ..." and the "Limit:"
    paragraph of the protection section, only for CONSISTENCY with T1 / T2 / T4 (their truth against the code is
    checked by another verifier): do the four texts give the same numbers for the same case, and where they differ,
    which one is right?
T7  The pull-request description as published: `SCR/pr44_body_final.md` (written at `7a54a8e`; the commits after it
    only added the final report to the repository and removed one stale entry of the mutation table). Every factual
    claim and number against the repository and the logs; consistency with T1 and with the final report; is there a
    sentence a reader would take as "verified" that only the lead checked?

## Where the evidence is

- The repository at the tip (firmware `PROJECT_CURRENT/Firmware/ECU_ManualV1/{ECU_ManualV1.ino,RpmV2.h,EgtGuard.h}`,
  dashboard `PROJECT_CURRENT/Tools/index.html`, server `server.js`, tests `tests/host/`).
- RPM numbers: the rows of `tests/host/rpm/policy_tests` (build and run it: `tests/host/rpm/run.sh`, about 1 minute;
  the rows P18ai..P18ao and the "[known limit]" INFO rows print the measured numbers) and the lead's measurement
  `SCR/lead_noise/summary.txt` with the raw outputs next to it (`*.out`, `*.txt`; tool `estn.cpp` for the new
  module, `estold.cpp` for the algorithm of the original firmware). The lead's notes for this order:
  `fix/notes/X-v6-text.md` (which claim rests on which file - a map, not a proof).
- What was verified by whom: `review-handoff/review2/reverify-*.md`, `review-handoff/notes/*.result.json`,
  `review-handoff/README.md`, `SCR/LEAD_LOG.md`.
- The last complete run of the check suites that the texts quote: `SCR/final_suites.out` and `SCR/final_*.log` (clean clone
  of `1ef4325`); the lead's check of the last RPM round: `SCR/verify_r6rpm.out`. A new complete run at the tip is in
  progress (`SCR/tip2_suites.out`, `SCR/tip2_*.log`) - it may not be finished while you work.
- The original firmware (for statements about "the old version"): `SCR/old_main.ino`
  (= `git show origin/main:PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`).

- Other verifiers work in parallel on the RPM test rows (`reverify-r6-fw-rpm`), on the lead's measurement tool and
  the port of the original algorithm (`reverify-v6-lead-measure`) and on the dashboard (`reverify-r3-web`). Their
  reports may not exist yet: do not wait for them. For you the lead's numbers are claims: check them against the
  raw outputs and the test rows.

## How to work

- Read-only for the repository; no git command that writes. No outside service. Do not run the dashboard harness,
  the server check, `mutate.sh` or an arduino-cli compile (the lead ran them; their logs are named above). Small
  runs are fine (`tests/host/rpm/run.sh`, one scenario of `tests/host/sim`, single cells of `estn` / `estold` with
  `nice -n 10`).
- For each text go sentence by sentence. For every number find the source line and compare the number, the unit,
  the denominators (runs per cell), and the CONDITIONS (which limit, which acceleration, qualified or not, with or
  without pulse loss): a right number under a wrong description is a wrong claim.
- Statements of the form "never", "always", "in every run", "cannot" deserve the most suspicion: look for the
  counter-example in the raw outputs.
- Budget: about 150 tool calls. If you run short, say which parts you did not get to (under "summary").

## Report

`fix/review2/reverify-v6-text-a.md`: per item the lists WRONG / UNSUPPORTED / MISLEADING (with a corrected sentence) /
MISSING / CONFIRMED (one line each with the evidence location) / NOT CHECKED. The report may be committed to a
public repository later: neutral wording, no host names, no e-mail addresses, no model names.
