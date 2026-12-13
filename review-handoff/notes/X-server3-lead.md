# X-server3-lead - assistant prompt and server check after the verification of the second prompt round (lead's own work)

Source: `fix/review2/reverify-server2-lead.md` (five new low points). Commit: `9764ee5` (files `server.js`,
`review-handoff/server/check.sh`). Done by the lead in a scratch clone of `0ce23bc`; not independently verified
(the corrected sentences are mostly the verifier's own proposals; the docs check is asked to read them once more).

Prompt (`AI_SYSTEM_PROMPT`), changed sentences:
- trips, first line: ack - the dashboard button needs LIVE=0; the firmware refuses `ack` while fuel is on;
- E06: at ppr 2 the pair value counts from its first occurrence, two over-limit pair values within 1.5 s trip (not
  necessarily consecutive); a trip at about half the limit: ppr 1 with two pulses per revolution / a lasting pair,
  ppr 2 with a burst of one extra pulse per period (longer than about 20 ms) above half the limit;
- E07: while pulses continue it can come from an ambiguous or noisy signal - still a real stop, check the RPM
  circuit, never advise changing ppr to avoid it;
- stop button: a LOW level from any boot (power-on or any restart) is not a press;
- EV:BOOT: RST=SW right after a confirmed update, RST=POWERON / EXT right after a USB flash from the dashboard = a
  restart the operator asked for (banner text "Nguyên nhân: khởi động lại theo yêu cầu (...)"); "ECU ĐANG KHỞI ĐỘNG"
  for at most 7 s after connecting, then link lost;
- AMBIG: also a value that drops to about half or rises to about twice faster than the shaft can; never valid while
  ambiguous; pair value at ppr 2 from the first occurrence; established pair: about twice the last valid value is not
  valid; longer than 1.5 s with fuel on (qualified engine) becomes E07;
- OTA: confirm with the button "✅ Cập Nhật Firmware Ngay" (second click while the hot warning shows); the ECU
  restarts after download and check (EV:BOOT|RST=SW);
- advanced command line: `loadcfg`, `ota confirm force` (and `ota confirm` while the hot warning shows) are sent
  only when the same line is submitted a second time within 5 s;
- `set ppr`: ppr 2 with one pulse per revolution reads half the speed, E06 only at about twice the limit.
NOT taken from the verifier's proposal: "the ECU switches every output off" before the download (not checked in the
sketch by the lead; an update is refused while the engine is live anyway).

Server check: 13 new prompt assertions + 2 changed ones (all 15 are false on the prompt of `0ce23bc`); memory
measurement: "server N was alive at every RSS reading" (R1, R2 and, when taken, R3 non-empty) and a health probe of
server N after the floods. Logic of the alive assertion tried in a shell for the three cases (dead after the first
flood, dead during the second measurement, alive).

Result in the scratch clone (= clean clone of `0ce23bc` + the two files): `node --check server.js` OK;
`check.sh --slow`: 461 passed, 0 failed (446 before + 15), 1 SKIP (IPv6 dual-stack, not available on this machine).
