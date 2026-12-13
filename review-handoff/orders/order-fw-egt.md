# WORK ORDER fw-egt  (module engineer: EGT chain)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h` and `tests/host/egt/**`.
YOU MUST NOT EDIT: `ECU_ManualV1.ino`, `RpmV2.h`, `tests/host/sim/**`, `tests/host/rpm/**`, `tests/host/run.sh`
(another engineer is editing `RpmV2.h` + `tests/host/rpm/**` at the same time; the main-sketch engineer starts after
both of you). Keep the module interface source compatible; if an item needs a change in the sketch (for example a
"fuel on" argument or a new cause text), do NOT make it - write the exact change needed under open_issues.

BINDING TEXT: `SCR/fix/review2/curated-final-fw.md`, section B - handle:
  fw-egt-1 (third E03 rule, the VERIFIER's fix2), fw-egt-2, fw-egt-4.
  NOT yours: fw-egt-3 (the E-STOP table lives in the sketch).
Read the full reports: `fix/review2/fw-egt.md`, `fix/review2/fw-egt.verify.md`, experiments under
`fix/review2/work/fw-egt*/` (log replay, mutation script). SPEC: section 2.3, addenda A12, A13, A14 (d); decisions
`fix/review2/curated-mod-egt.md`.
If the third E03 rule cannot be implemented inside the module with the data it already gets, implement as much as
belongs in the module (the "time since the last CONFIRMED sample" bookkeeping and an accessor) and describe the sketch
side precisely under open_issues.

SUITES: while working use the egt unit tests and the log replay. At the end run ONCE: the CI-toolchain compile
(report the image size) and the complete `tests/host/run.sh`. If the rpm suite or a sim scenario fails at that moment,
the parallel engineer may be mid-edit: wait 3 minutes, re-run once, then report exactly which sim scenarios fail
BECAUSE OF YOUR CHANGE under open_issues (scenario name, old vs new behaviour, why the new one is right).
Notes file: `fix/notes/X-fw-egt.md`.
