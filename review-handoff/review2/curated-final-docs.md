# Final review - additions for the DOCUMENTATION stage (lead decisions; complements curated-docs.md)

Source of truth for every statement: the code after the fix-ups (`fix/notes/X-*.md`, SPEC addendum A14,
`fix/notes/F6-protocol-table.md`). Public-repository wording rules of SPEC section 0 apply (neutral description of what
the software does now; no host names, no personal data, no description of how an earlier version could be misused).

## 1. Bench checklist (PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md) - items that MUST be in it
- Serial reconnect / auto-reset check (regression-1, web-sec-1, contract-2): on EVERY PC / OS / browser used, with the
  engine dry (no fuel, igniter unplugged), starter running: first connect, disconnect + connect, cable pull + "Kết nối
  lại". Expected: no `EV:BOOT` line, starter keeps running, no red banner. An LED or scope on the EN pin shows a reset
  pulse directly. If the ECU resets: do not run with fuel until the board's auto-reset path is removed or a separate
  USB-UART adapter wired TX / RX / GND only is used for running (the on-board USB stays for flashing).
- Serial output margin (fw-boot-safety-1): after connecting the dashboard and pressing every configuration button
  once, send `status` and note the `txmin=` value and the dropped-line counter (expected: counter 0).
- RPM pickup before any fuelled run: `rpmdetail on` (dashboard "Lệnh nâng cao", engine stopped), then crank on the
  starter: `RNOISE=CLEAN`, `SIG=OK`, plausible RPM, no `EV:W08`; with the starter off: RPM decays to 0, no value at
  rest. Record `ppr`, `rpmfilter`, `rpmedge`. Any `RNOISE=AMBIG / NOISY / UNTRUSTED` at cranking speed = fix the pickup
  first (over-speed protection is then conservative or blind - see known limitations).
- EGT: the T1 / T1b / T2 measurements of the grounding document; `EGT` valid and at ambient; unplug the thermocouple:
  `E03` only with fuel on, `EGT_INVALID` refusals with fuel off.
- Stops, each tried dry: Space / E-STOP (what happens with the starter: A14 table), Shift+Space / ALL-OFF (everything
  off, no purge), hardware button short press and 3 s hold, cable pull (E04 after the link time-out), page reload
  while cranking (no dialog for F5, E04 only when the page really goes away).
- Hot-engine rule: after ALL-OFF / long press / `stop` on a hot engine the page shows "Máy còn nóng" with the cooling
  button - use it.
- OTA set-up: `set ota url` pointing at the owner's own server path that answers with a checksum; an access wall in
  front of that path needs a bypass rule for the firmware file; flash and test every image over USB before publishing
  it for OTA (there is no automatic rollback).
- SD: card inserted BEFORE power-on (or `set sdlog on` before starting); `SD=OK` in the header.

## 2. Known limitations (README section) - each with what the operator sees
Accepted items (1)-(9) of fix/review_final_note.txt, plus: a short pulse dropout followed by a much lower speed is not
re-acquired until the signal is clean again (fw-rpm-3); an interference tone on the pickup can cause E06 or hide a
real over-speed (hardware rework needed - HW documents); a starter command just above 1000 us counts as "rotation"
for the start interlock; `stop` / `off` / `shutdown` / ALL-OFF / 3 s button hold never purge; a card inserted after
boot is not used until `set sdlog on`; when all 1000 log names exist rows are appended to the last file after a
separator and header; no bootloader rollback after an OTA; WiFi credentials stored by earlier firmware remain in the
radio's own storage area until the flash is erased; the published firmware binary is rebuilt by CI on the default
branch only; reconnecting can reboot the ECU on boards with the DTR/RTS reset circuit; nothing in this change-set
was run on the real engine.

## 3. Protocol / command tables (README)
New or changed strings: `ERR:REFUSED|BUSY|<cmd>`, `EV:RX_BUSY|DROPPED=<n>`, `ERR:REFUSED|OTA_BUSY|<cmd>` (bench build),
`EV:OTA_ERR|NO_URL`, `EV:OTA_ERR|NO_MD5`, the corrected OTA error tokens, percent-encoded SSIDs in the scan result,
the E-STOP decision table (A14 a), the third E03 rule, `RNOISE=AMBIG` for unequal two-pulse trains, the `status`
additions, the "Lệnh nâng cao" line of the dashboard (if added), the 2-click reconnect rule.

## 4. Hardware notes (HW documents)
- The DTR/RTS auto-reset circuit of the NodeMCU-32S board and the two ways to keep a serial (re)connect from
  resetting a running ECU (see 1.). State clearly that the page orders the signal changes to avoid the reset state
  but cannot control what the driver does while opening the port.
- RPM front end: the recorded logs show an interference tone in 6 of 17 fuelled sessions; the rework guidance
  already in the HW documents is a precondition for trusting the over-speed protection.
