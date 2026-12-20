# WORK ORDER fw-rpm  (module engineer: RPM chain)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` and `tests/host/rpm/**`.
YOU MUST NOT EDIT: `ECU_ManualV1.ino`, `EgtGuard.h`, `tests/host/sim/**`, `tests/host/egt/**`, `tests/host/run.sh`
(another engineer is editing `EgtGuard.h` + `tests/host/egt/**` at the same time; the main-sketch engineer starts
after both of you). The public interface of the module that the sketch uses must stay source compatible; if an item
needs a change in the sketch (a new argument, a new telemetry value), do NOT make it - write the exact change needed
under open_issues (the next engineer reads your notes file).

BINDING TEXT: `SCR/fix/review2/curated-final-fw.md` - handle EVERY item of
  - section E (RPM chain): fw-rpm-1 + MISSED-1 (TOP PRIORITY, the two HIGH items), fw-rpm-2, MISSED-2, fw-rpm-3,
    fw-rpm-4 + MISSED-3, fw-rpm-6, fw-rpm-5;
  - section C: regression-2 (test C01 / A02 robustness - same work as fw-rpm-6).
Read the full reports for these items: `fix/review2/fw-rpm.md`, `fix/review2/fw-rpm.verify.md`,
`fix/review2/regression.md` / `.verify.md` (item 2), experiments under `fix/review2/work/fw-rpm*/` and
`work/regression*/`. SPEC: section 2.4, addenda A11, A12, A14 (h); policy `fix/review2/curated-mod-rpm.md`.
The accepted hazards (1)-(7) in `fix/review_final_note.txt` stay accepted - do not "fix" them, and prove with the
existing tests that none got worse.

SUITES: while working use `tests/host/rpm/run.sh` (and `mutate.sh`). At the end run ONCE: the CI-toolchain compile
(report the image size) and the complete `tests/host/run.sh`. If the egt suite or a sim scenario fails at that moment,
the parallel engineer may be mid-edit: wait 3 minutes, re-run once, then report exactly which sim scenarios fail
BECAUSE OF YOUR CHANGE (expected-behaviour changes the main-sketch engineer must adapt) under open_issues, each with
the scenario name, old vs new behaviour and why the new one is right.
Notes file: `fix/notes/X-fw-rpm.md`.
