# WORK ORDER fw-main-a  (main sketch, part 1 of 2: stop paths, serial gate, E-STOP table)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`, `tests/host/sim/**`, `tests/host/run.sh`.
YOU MUST NOT EDIT: `RpmV2.h`, `EgtGuard.h`, `tests/host/rpm/**`, `tests/host/egt/**` (finished by the two module
engineers just before you - read their notes `fix/notes/X-fw-rpm.md` and `fix/notes/X-fw-egt.md` FIRST: their
open_issues list the sketch-side changes and the sim scenarios you must adapt; do those first and get
`tests/host/run.sh` green before you start your own items). If a module must change, write it under open_issues.
A second engineer (part 2: OTA / WiFi / SD) works on the same sketch AFTER you - leave those areas alone.

BINDING TEXT: `SCR/fix/review2/curated-final-fw.md` and SPEC addendum A14.
Handle, in this order:
  1. section D: fw-boot-safety-5 (sim UART model first), fw-boot-safety-1 incl. the additions from fw-proto-1 and the
     `txmin=` / `rxdrop=` diagnostic (TOP PRIORITY), fw-boot-safety-4, MISSED-1 (button in the supervisor tick),
     items -2/-3 (only the `help` line), MISSED-3 (E04 while latched bounds a running starter);
  2. section B: fw-egt-3 + MISSED + regression-3 = the E-STOP decision table (A14 a), incl. the "raise a slow starter
     to the purge speed" rule of section G (contract MISSED-3);
  3. section G: the two text changes of contract-3;
  4. section F: fw-proto-3 (STOP rescue after a control byte).
NOT yours (part 2): all of section A (OTA / WiFi, incl. the scan line), section C items regression-5 and MISSED-1,
section F items fw-proto-4 and MISSED-1 (SD queue), section D MISSED-4 (OTA_BUSY).
Reports to read for your items: `fix/review2/fw-boot-safety.md` / `.verify.md`, `fw-proto.md` / `.verify.md`,
`fw-egt.md` / `.verify.md` (item 3 + the missed item), `regression.md` / `.verify.md` (item 3), `contract.verify.md`
(item 3, missed item 3); prototypes and experiments under `fix/review2/work/fw-boot-safety*/`, `work/fw-proto*/`.

SUITES: CI-toolchain compile (default build AND the ArduinoOTA bench build if the repo has a switch for it; report
image sizes; flash budget 1,290,000 bytes) + the complete `tests/host/run.sh`. Every acceptance number asked for in
section D item 1 goes into your notes (before / after).
Notes file: `fix/notes/X-fw-main-a.md`. List EVERY operator-visible change under behaviour_changes (the dashboard and
server engineers work from that list and from A14).
