# WORK ORDER fw-main-b  (main sketch, part 2 of 2: OTA / WiFi, SD logging, remaining items)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`, `tests/host/sim/**`, `tests/host/run.sh`.
YOU MUST NOT EDIT: `RpmV2.h`, `EgtGuard.h`, `tests/host/rpm/**`, `tests/host/egt/**`.
Part 1 (stop paths, serial gate, E-STOP table) was finished just before you by another engineer: read
`fix/notes/X-fw-main-a.md` first. Everything you print must follow the serial rules that part 1 introduced
(section D item 1 of the binding text: one reply = one write, non-essential output only when the TX reserve allows,
ERR: / EV: lines never dropped) - use the helpers part 1 added, do not invent a second mechanism. Do not change the
part-1 code paths except where one of your items requires it; say so in your notes.

BINDING TEXT: `SCR/fix/review2/curated-final-fw.md` and SPEC addendum A14.
Handle:
  1. section A completely (fw-ota-wifi-1 .. -7, MISSED-1, the OTA token set, the percent-encoded one-write scan line
     of fw-ota-wifi-6 / fw-proto-2 / contract-7);
  2. section D MISSED-4 (`ERR:REFUSED|OTA_BUSY|<cmd>` in the bench build);
  3. section C: regression-5 (SD re-mount / all names taken) and MISSED-1 (one sim scenario with the recorded
     interference pattern + what the E06 line / SD row show);
  4. section F: MISSED-1 (refusal rows rate-limited, 4 reserved queue slots), fw-proto-4 (nothing to change - confirm
     the boot line and the `SD=` values are as the binding text says).
Reports to read: `fix/review2/fw-ota-wifi.md` / `.verify.md`, `regression.md` / `.verify.md` (items 5, missed 1),
`fw-proto.md` / `.verify.md` (items 2, 4, missed 1), `fw-boot-safety.verify.md` (missed 4); experiments under
`fix/review2/work/fw-ota-wifi*/`, `work/regression*/`, `work/fw-proto*/`.

SUITES: CI-toolchain compile (default build AND the ArduinoOTA bench build; report image sizes; flash budget
1,290,000 bytes) + the complete `tests/host/run.sh`.
Notes file: `fix/notes/X-fw-main-b.md`. List EVERY operator-visible change under behaviour_changes.
