# contract.verify - independent verification of contract.md (firmware <-> dashboard <-> server)

Work dir: SCR/fix/review2/work/contract-verify/
- sim/ and web/ are copies of the reviewer's harness (bridge.js re-pointed to this dir; it builds its own server run dir
  here). The harness still includes the real /home/user/Ardu_ECU/PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino.
- web/i04.verify.out.txt: my rerun of i04 (reboot + link loss), 10 pass / 1 fail, the same failure as the reviewer.
- redact_check.js: the page's AI-upload filter (index.html 3884-3887) applied to firmware line formats (missed item M1).
Repository not modified. No outside service was contacted with project details. One WebFetch to the Chromium
source host (to read the Windows serial code for contract-2) was blocked by the session network policy; nothing was sent.

## Verdicts

| id | verdict | severity (reviewer -> mine) | short reason |
|---|---|---|---|
| contract-1 | CONFIRMED | medium -> medium | rerun i04: RST=POWERON at EGT 496-510 C: no banner, no cooling button, only an info toast |
| contract-2 | PARTIAL | medium -> medium (unproven, bench test required) | page code verified; the reset depends on how Chromium on Windows applies the two lines, which could not be checked |
| contract-3 | CONFIRMED | medium -> medium (owner decision) | updateButton 2381-2386: allOff on hold; allOff 1431 purgeActive=false, starter 1000 at once |
| contract-4 | CONFIRMED | low -> low | all 10 points match code (EgtGuard.h 24-27, RpmV2.h 28-37/729-731, refuseNoRotation 1515) |
| contract-5 | PARTIAL | low -> low | gap is real; the E04 consequence is wrong (all these commands are refused while live, so no engine runs when you use a terminal) |
| contract-6 | CONFIRMED | low -> low | first press refused (known item 9), second press accepted with START=1020 us (A5/A11c policy) |
| contract-7 | CONFIRMED | low -> low | raw SSID print 2423; effects are mostly transient (trip banner only via a fake WEB_DATA, about 500 ms); fake EV:BOOT banner persists |
| contract-8 | PARTIAL | low -> low (UX) | mismatch is real, but the page rule is a deliberate, safer policy; the suggested fix would allow refuelling a hot engine sooner |
| contract-9 | PARTIAL | low -> low | only internal runs of spaces are changed; leading/trailing spaces are already removed by the page (.trim(), 3463-3464) and by the firmware (cmd.trim() 1893, leading-space strip 2034-2035) |

### contract-1 - CONFIRMED, medium
- Code: index.html 1233 `ABNORMAL_RESET = {PANIC, INT_WDT, TASK_WDT, WDT, BROWNOUT}`; handleBoot 2458-2467 shows the red
  banner and calls updateBootCool() only for those reasons. Every other reason (POWERON, EXT, SW, DEEPSLEEP, SDIO, OTHER)
  gets showToast(..., 'info', 5000). updateBootCool (1668-1673) returns at once when bootInfo is null, so the cooling
  button never appears for POWERON.
- Firmware: resetReasonName 1633-1646. On the ESP32 (classic) an EN-pin reset (auto-reset transistors, reset button)
  and a power cycle are both reported by the ROM as POWERON_RESET -> ESP_RST_POWERON. ESP_RST_EXT is not produced by this
  chip. With the brown-out detector enabled (ECU_DISABLE_BROWNOUT 0), a short supply sag is reported as BROWNOUT, which
  the page does handle. So POWERON is the reason for exactly the two most likely mid-run resets on this hardware:
  a supply that drops completely, and EN pulled by the USB control lines.
- Rerun (web/i04.verify.out.txt): engine on fuel at EGT 480 C, RPM 45000. ECU killed and restarted with RST=POWERON,
  EGT 510. Page: `{"boot":"","cool":false,...}`. Toasts: "ECU vừa khởi động (RST=POWERON, VER=8.0)." and a W08 toast.
  Identical run with RST=PANIC: red banner and cooling button. Telemetry after the reboot: PURGE=0, LIVE=0,
  START=1000us, EGT=496 C. The firmware does not purge after a boot (by design), and the trip latch and purge state
  are gone (RAM).
- Mitigation that does exist: the assistant panel says "CÒN NÓNG ... Chạy đề (~1.200–1.300 µs) để thổi nguội", and the
  gauge shows 496 C. That is why I keep medium and not higher.
- Fix: decide the banner on heat, not only on the reset reason. Show the red banner and the cooling button when
  (a) the last telemetry before the boot had LIVE=1 or PURGE=1, or (b) the first post-boot WEB_DATA has a valid EGT > 100 C
  (the threshold updateBootCool already uses). Hazard to test: do NOT raise it on every bench power-on where the
  thermocouple is unplugged (EGT invalid). Use "EGT invalid" only together with (a). Test cold boot, unplugged
  thermocouple boot, and a hot reboot (i04).

### contract-2 - PARTIAL, medium if real (needs a bench test)
- Verified: connectSerial 2199-2200 calls `p.open(...)` and then ONE `p.setSignals({dataTerminalReady:false,
  requestToSend:false})` on every connect. That includes the link-lost "reconnect" path (connectSerial disposes of the
  old port first, 2192). Rerun i04: `reconnect setSignals: [{dataTerminalReady:false, requestToSend:false}]`.
- Verified: the circuit convention. The page's own flasher uses exactly `{dataTerminalReady:false, requestToSend:true}`
  as its EN-low reset pulse (fwPulseReset 4407-4411, comment "EN thấp ... DTR=0"). So the intermediate state
  DTR deasserted / RTS asserted is the reset state on this board.
- Supporting: the vendored esptool-js source (work/web-sec/dl/esptool/package/lib/webserial.js 287-293) works around
  Windows drivers that send DTR and RTS as separate control requests.
- NOT verified: whether Chromium on Windows applies DTR before RTS in setSignals (one EscapeCommFunction per line), and
  whether the port is opened with both lines asserted. The Chromium source host is blocked here, and there is no Windows
  machine. On Linux/macOS (TIOCMSET) the call is atomic and harmless. Also not controllable from the page: whatever the
  OS driver does inside `open()` itself.
- Fix is safe: two calls, RTS first: `setSignals({requestToSend:false})`, then `setSignals({dataTerminalReady:false})`.
  From DTR=1/RTS=1 the intermediate state is DTR=1/RTS=0, which pulls IO0 low with EN high. GPIO0 is not used by this
  firmware (pin list 65-81), and IO0 is sampled only at reset, so a running chip is not affected. Must be tested on the
  owner's Windows PC with an LED or scope on EN: (1) first connect, (2) reconnect after a cable pull, (3) the reconnect
  button with the ECU running on the bench. Until that is done, the docs should say that reconnecting during a run may
  reset boards that have the auto-reset circuit. Any such reset then lands in contract-1.

### contract-3 - CONFIRMED, medium (spec-conforming; owner decision)
- updateButton 2366-2387: debounced press -> emergencyStop("BUTTON") and the console line "...purge if hot." Held for 3 s
  or more -> allOff("BUTTON") + EV:A05. allOff 1423-1435: starter target and startUs 1000 at once, purgeActive=false.
  engineLive 243-245 ignores EGT and rotation, so LIVE=0 at 400 C.
- Reviewer's i03 log (i03.out.txt) shows `EV:A03|START=1200`, the BUTTON line, `EV:A05`, then
  `EGT=400.0C | START=1000us | PURGE=0 | LIVE=0`. The page shows only "ĐÃ TẮT TOÀN BỘ" (index.html 2521) for EV:A05.
- This matches SPEC 2.2 ("held >= 3 s = allOff()", "alloff cancels the automatic purge"). It is an owner decision, but
  it is the most likely way a normal panic gesture leaves a hot engine without a purge.
- Fix options (owner): a long press does allOff only when EGT is valid and <= 80 C, otherwise it keeps or starts the
  purge and logs EV:A05 without stopping the starter. Or the page shows a danger banner with the cooling button on EV:A05
  while EGT > 100 C. Hazard: the long press exists to stop the starter (for example someone near the intake). If it no
  longer stops a purge, the operator needs another starter-stop path: Shift+Space, ALL-OFF, `starter off`. Document it,
  and test both cases on the bench.

### contract-4 - CONFIRMED, low
I checked each statement against the code:
1. E02: EgtGuard.h 24-25: the current sample is over AND >= 2 of the last 3 samples are over, for both rules. The prompt
   (server.js 581) says "2 mẫu liên tiếp". The error is small, but the prompt also claims to state only facts.
2. E03: EgtGuard.h 26-27 has the flapping rule (>= 13 of the last 24 reads, about 2.9 s). It is missing from 582.
3. E06: RpmV2.h 31-35: every VALID value counts, trusted or not; an AMBIG train is evaluated at 2x, so it trips at about
   half the limit. Both are missing from 585.
4. E07: RpmV2.h 35-37 and 718-727: qualification needs a TRUSTED VALID value; the fast rule (>= 0.85 x limit, 2
   evaluations) is missing from 586.
5. W07: RpmV2.h 730 `!(state_ == VALID && trusted_)`. The prompt (593) "SIG khác OK" is wrong for SIG=OK + UNTRUSTED.
6. and 7. RNOISE AMBIG/UNTRUSTED are missing (597); "RPM = RPM đã kiểm chứng" (596) has no caveat for an untrusted value.
8. EV:W08 (firmware 585) and EV:TRIP2 (1447) are absent from the event list (594).
9. NO_ROTATION: refuseNoRotation 1515-1518 = starter output > 1000 us OR rotationProven() (trusted VALID > 1000).
   Not stated in 587.
10. PEGT: EgtGuard.h 15 projected3s() returns c when the gradient is unknown; 600 says only "EGT + 3 x dEGT".
Also: 602 recommends `set rpmfilter|ppr|rpmedge|linktimeout`, which the dashboard cannot send (contract-5). Extra
omissions: E05 fires only with fuel or igniter on, and EV:BOOT POWERON is not explained (power loss / EN reset).
Fix: text only. Low risk, but the prompt must keep the safety rules (never advise raising limits or linktimeout 0).

### contract-5 - PARTIAL, low
- Gap confirmed: index.html has no free-text input, and no sendCmd for sdlog, sdstatus, esccal start,
  set ppr/rpmfilter/rpmedge/linktimeout, rpmdetail, or `ota confirm force` (grep: 0 send sites). The firmware tells the
  operator to "send 'set sdlog on'" (printSdStatus 1355). The AI prompt recommends the RPM settings (server.js 602).
  Without `ota confirm force` there is no OTA from the dashboard while the thermocouple is unplugged or faulty
  (EGT_INVALID refusal).
- The stated consequence is wrong. Every one of these commands except sdstatus/rpmdetail is refused while LIVE (SPEC 1.2,
  refuseLive). E04 trips only when fuel, igniter or starter is on (updateLink 274). So closing the page to use a terminal
  happens with the engine stopped and cannot trip E04. The cost is inconvenience, not a safety issue.
- Fix: a small LIVE-locked console input (STOP commands still through issueStop; `set wifi` masked), or buttons for
  sdlog / sdstatus / RPM settings. Hazard: a free console bypasses the page's live guard for limit setters. Keep the
  firmware refusals as the authority, and never let it send esccal while LIVE.

### contract-6 - CONFIRMED, low
- adjustDual 2705-2726 always sends starter and pump. The toast at 2725 claims both changed before the ECU answers.
  The pump is refused NO_ROTATION when it reaches the ECU before startUs ramps above 1000 (refuseNoRotation 1516 reads
  startUs, not the target). That is known item (9), but the lead asked in (b) whether the page handles it: it does not.
  The second press is accepted with START=1020 us because any startUs > 1000 counts as rotation (A5/A11c). The reviewer's
  i03 log shows `starter 1020`, `pump 1010` accepted, telemetry RPM=0 / SIG=NONE before it.
- In practice pump 1010 us is probably inside the pump ESC dead band. The risk grows with repeated presses (both values
  rise together with IGN on). W07 warns after 3 s.
- Fix (page): in adjustDual, raise only the starter while telemetry START <= 1000, or while the RPM is not
  trusted/valid and the pump target is 1000 with IGN on. Say why in the toast, and show the toast only after the send
  succeeds. Reword the NO_ROTATION text (2424), because "đề chưa chạy" is confusing right after the operator raised the
  starter. Hazard: do not block lowering the pump with '[' (direction -1 must always pass), and do not block raising a
  pump that is already running. Test both keys at rest, during the start, and while running.

### contract-7 - CONFIRMED, low
- Firmware 2420-2427 prints `WiFi.SSID(i)` verbatim between `|` and `,`. The SSID buffer holds raw octets (CR/LF
  allowed, NUL ends it). The page splits on `\n` only (readLoop 2352) and dispatches each part (handleLine 2385-2403).
- Correction to the reviewer: the trip banner is driven by `TRIP=` in WEB_DATA (updateTripBanner 1653-1665). An injected
  `ERR:E04|...` gives a danger toast and a beep only. A banner needs a fake `WEB_DATA|TRIP=E06|LIVE=0` (26 bytes, fits
  in 32), and it is overwritten by the next real frame within 500 ms. A fake `EV:BOOT|RST=PANIC` banner stays until
  dismissed. A fake `EV:A04` or `-> [RX OK]: estop` could confirm a pending E-stop (checkStopConfirm 1432-1446) and
  suppress the "no confirmation" alarm. That needs a stop pending during the scan window, which is unlikely.
  Precondition: someone nearby broadcasts the SSID while the operator runs a scan (`wifi scan` is LIVE-refused).
- Fix: in the firmware, map bytes < 0x20 and > 0x7E, `|` and `,` to `?` (as cfgFieldCopy already does for CONFIG_DATA),
  and build the line in one buffer (one Serial.write). Hazard: a mapped SSID cannot be selected for `set wifi` exactly,
  so the page should tell the operator to type such an SSID by hand.

### contract-8 - PARTIAL, low (UX)
- Mismatch confirmed: page canAck = `!tele.live` (1661) and sendAck 2814. The firmware ack is refused only while
  fuelOn() (2238-2239). During a purge LIVE=1 (startUs > 1000), so ACK is disabled until COOL_DONE / COOL_TIMEOUT
  (<= 120 s).
- It is not a defect in the safety sense. The page's stricter rule stops a hot engine from being re-energised before
  it has cooled. The reviewer's fix (enable ACK during the purge) would allow exactly that sooner. Keep the page rule.
  Improve the disabled tooltip, "Chỉ ACK được khi động cơ đã dừng hẳn (LIVE=0)" (1663): say "đợi thổi làm mát xong (PURGE=1)",
  so the operator does not end the purge with ALL-OFF just to clear the banner.

### contract-9 - PARTIAL, low
- normCmd 1272 collapses every whitespace run, and sendCmd 1347 applies it to `set wifi <ssid> <pass>` (3476) and to a
  quoted SSID. Leading and trailing spaces are not the issue: saveWifiConfig already trims both fields (3463-3464), and
  the firmware trims the line (1893) and removes leading spaces from the password (2034-2035). So the firmware cannot
  store such passwords anyway. Only internal runs ("a  b") are changed, in the password and in a quoted SSID. That is
  rare. Fix: normalise only the keyword part of `set wifi` / `set ota host|url`. The CRC is computed over the sent text,
  so nothing else changes. Test with "p  w" and a quoted SSID with a double space.

## Lead questions in this dimension - my check of the reviewer's answers
- (b) Agreed. The page's own sequences are manual. The assistant's start flow (index.html 3286-3311) follows
  starter -> V1 + IGN -> pump, so it never asks for an order that NO_ROTATION refuses. Only the dual-sync key collides
  with item (9) (contract-6). The NO_ROTATION toast arrives together with a "ECU chưa thực hiện lệnh" pending-dot toast
  for `ign on`: two toasts, but consistent.
- (c) Agreed with contract-2 (PARTIAL). Positive finding (code reading, rxSetupDone 492 + rxDispatch): an E-STOP pressed
  while the ECU is in its 4.4 s boot is kept as a STOP line. It runs right after setup, so a hot rebooted engine does
  get a purge if the operator presses Space during the link-lost overlay.
- (e) Confirmed, see contract-4.
- (g) Confirmed: E-STOP button / Space / estop / coolstop / button press / every trip / E04 -> purge. ALL-OFF /
  Shift+Space / alloff|stop|off|shutdown / E-STOP within 2 s of ALL-OFF (index.html 1451) / button hold >= 3 s /
  `starter off` / any `starter <us>` (operator takes over, no auto-stop) -> no automatic purge. E04 during a purge keeps
  the purge (emergencyStop leaves a running starter; with a latched trip only EV:TRIP2). OTA confirm cannot cancel a
  purge, because a purge means LIVE=1 and OTA is refused while live.
- (h) Not covered by the reviewer. Answer: the dashboard has NO import of SD CSV files (only .bin file inputs, 623/893).
  /api/analyze-logs receives only the page's live session buffers (index.html 3884-3931; server.js 642-650). So a
  mixed ECU999.CSV (initSdLogging 1326-1335: header only into a new file; when every slot is used, rows are appended to
  ECU999 with `ms` restarting at 0) affects only the owner's offline analysis. The boundary is visible as an EVENT row
  "BOOT SD_LOG_READY (slots full)" plus the ms reset. The "all 1000 slots full" warning is a console line at boot, before
  the page is normally connected, and telemetry still shows SD=OK, so the dashboard does not tell the operator. Card
  inserted after a boot without a card: telemetry SD=- (red on the page). The only remedy is `set sdlog on` (no
  dashboard path, contract-5) or a reboot. No data mixing, but the whole session is unlogged if SD=- is overlooked. Low.

## Missed by the reviewer

M1 (low, CONFIRMED) - The AI-upload filter does not match the firmware's line formats: SSID, local IP and OTA URL are
  sent to /api/analyze-logs (and on to the AI provider), although the page says it drops them.
  index.html 3884-3887: `// ... bỏ dòng Wi-Fi (SSID/mật khẩu) và che IP`. redact() masks only `WIFI=<ip>`,
  `WIFI_SSID=` and `OTA_URL=`; keep() drops only `WIFISCAN|set wifi|set ota (host|url)`. The firmware's own lines go
  through unchanged: "WIFI: Connecting to '<ssid>'..." (ECU_ManualV1.ino 658), "WIFI: Connected! Local IP: <ip>" (2443),
  "HTTP OTA: checking <url>" (938), "HTTP OTA: outputs safe - downloading and flashing <url>" (1029), and showcfg
  "wifi ssid=<ssid> | ota url=<url>" (1882). Proof: work/contract-verify/redact_check.js prints SENT for all of them
  unredacted. These lines are among the last 60 console lines after a WiFi set-up or an OTA check.
  Fix: in redact(), mask `Connecting to '...'`, `Local IP: <ip>`, `ssid=`, `ota url=` and `https?://\S+`. Better, have
  the firmware print these lines with the same keys the page already masks. Test with the six sample lines in
  redact_check.js.

M2 (note, owner decision) - The safety-limit form is LIVE-locked on the page (saveAndSendSafetySettings 4007,
  liveGuard). SPEC 1.2 and the firmware allow `set egtmax|pegtmax|maxrpm` while live, applied in RAM, so an operator
  cannot LOWER a limit during a run from the dashboard. This is consistent with SPEC W1 ("While LIVE=1 disable config"),
  so it is not a defect. Listed because the two sides differ on purpose.

M3 (nit) - `EV:A03|EGT=ERR` (emergencyStop 1407) is shown as "... (EGT ERR °C)" (index.html 2516). Cosmetic: use
  "EGT không hợp lệ".

M4 (low, note for fw-boot-safety) - `EV:A03|START=<startUs>` is printed when the starter target is above 1000 by any
  amount (emergencyStop 1402-1403), for example 1010-1020 us after the dual-sync key. The page then says "giữ mô-tơ đề
  đang chạy (1010 µs) để thổi làm mát" (2517). A starter inside the ESC dead band gives no airflow, so the claimed purge
  is not effective. SPEC 2.2 says "if the starter is already running leave its setting". A floor (purge at least
  PURGE_STARTER_US when hot) is an owner decision.

## Not re-done
- i01/i02/i03/i05 were not rerun. i03 and the reviewer's logs were read, and every claim used above was re-derived from
  code. Only i04 (contract-1) was rerun.
- F6-protocol-table.md: no full re-check. The EV/ERR extraction (grep of every "EV:"/"ERR:" literal and every refuse()
  reason) matched the page's handlers: all OTA_ERR tokens (NOT_FIRMWARE, BAD_MD5, MD5_MISMATCH, NO_SIZE, TOO_BIG,
  HTTP_404/403/nnn, HTTP_CODE, NETWORK, FLASH, REDIRECT, NO_WIFI, NO_URL, BAD_URL) have a text, and all 8 refusal
  reasons have Vietnamese text. Every command the page can send is accepted by handleCommand.
