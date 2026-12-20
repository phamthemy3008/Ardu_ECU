# Final review - curated findings for the SERVER / CI owner group (lead decisions are binding)

Scope: `server.js`, `.env.example`, `.github/workflows/*.yml`, `scripts/bump-version.js`, `tests/host/run.sh`,
server check script `fix/server/check.sh`.

## A. Carried over from the firmware stages
- S-A1 `AI_SYSTEM_PROMPT` in server.js predates SPEC addenda A11/A13: E02 = 2 of the last 3 accepted samples (not "2
  consecutive"), E03 also trips on a flapping sensor (13 of the last 24 reads), RNOISE values AMBIG / UNTRUSTED, EV:W08
  (RPM untrusted), EV:TRIP2 (second trip code while latched), fast E07 rule, W07 = "RPM not VALID or not trusted".
  Source of truth: the firmware code and `fix/notes/F6-protocol-table.md` (+ `fix/notes/X-fw.md` after the firmware
  fix-up). Add check.sh assertions for the corrected statements.
- S-A2 (F5 O2 / fw-ota-wifi-1) The firmware's default OTA URL becomes empty; the verified OTA source is this server.
  Confirm (and test in check.sh) that the firmware download route answers the ECU check correctly: `x-MD5` header on
  200, `304` when the request header `x-ESP32-sketch-md5` equals the file's MD5, no redirect, correct content type and
  length; document the exact URL path for `set ota url` in `.env.example`/README notes (docs owner).
- S-A3 CI: `tests/host/run.sh` now also runs the whole-firmware simulation (~80 s) - job time-out is 45 min: fine.

## B. Contract review  (reports: contract.md, contract.verify.md)

### contract-4 (low, CONFIRMED) - the assistant's system prompt contradicts the firmware in 10 statements
The two reports list the 10 statements with file:line (server.js 569-609; contract.md item 4 and the verifier's
check of each point). LEAD DECISION: text-only update, same work as S-A1, with these rules:
 - source of truth = the firmware code AFTER the firmware fix-up (`fix/notes/X-fw-*.md` behaviour_changes, SPEC
   addendum A14, `fix/notes/F6-protocol-table.md`): besides the 10 statements the prompt must know: E03's third rule
   (no confirmed EGT sample for 1.8 s with fuel on); the E-STOP table of A14 (when a purge runs, when the starter is
   left running, `stop/off/shutdown/alloff` and the 3 s button hold never purge); `ERR:REFUSED|BUSY` /
   `EV:RX_BUSY|DROPPED=n` (commands not executed - check state and resend); OTA (`EV:OTA_ERR|NO_URL`, `NO_MD5`,
   UNVERIFIED = may be an OLDER build, the corrected error tokens, default URL empty); RNOISE=AMBIG incl. the
   pair-sum case (two unequal pulses per revolution: E06 is evaluated conservatively, the value is not shown as
   valid); the reconnect / auto-reset caveat (a reconnect can reboot the ECU on boards with the DTR/RTS reset circuit);
 - keep every safety rule of the prompt (never advise raising limits, never advise `set linktimeout 0`, never advise
   bypassing a refusal);
 - recommend only actions the operator can perform: dashboard buttons, or the page's "Lệnh nâng cao" line (engine
   stopped) for `set ppr|rpmfilter|rpmedge`, `rpmdetail`, `set sdlog`, `sdstatus` (if the dashboard owner's notes say
   that line was not added, say "serial terminal with the dashboard disconnected and the engine stopped" instead);
 - the prompt must still parse as a template literal (escape backticks / `${`), check.sh asserts the corrected
   statements and that none of the 10 old ones is left.

(End of the server list.)
