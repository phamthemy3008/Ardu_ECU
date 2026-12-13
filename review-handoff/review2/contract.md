# contract review (final round) - firmware <-> dashboard <-> server

Work dir: SCR/fix/review2/work/contract/

## Planned checks
1. Mechanical extraction (firmware): every emitted ERR:/EV:/WEB_DATA|/CONFIG_DATA|/WIFISCAN/"-> [" line and every
   accepted command form (handleCommand). Verify fix/notes/F6-protocol-table.md against the code.
2. Mechanical extraction (dashboard): every parsed pattern (handleLine, handleEventCode, parseEcuStatus, parseEcuConfig,
   checkStopConfirm, handleRefused, OTA texts) and every command the page can send (sendCmd/issueStop/rawWrite).
3. Diff both directions + against SPEC section 1 and addenda A1..A13 (strings waited for but never sent, commands
   refused/unknown, wrong key formats, refusal reasons without Vietnamese text).
4. Integration test: real firmware (tests/host/sim harness, new `serve` mode, real-time paced, stdio framed) bridged
   into the REAL index.html in headless Chromium through a fake Web Serial port. Sessions: connect -> getcfg -> hb;
   normal start sequence from the SD logs; E-stop by key / button / hardware button; trips E02..E07 -> banner -> ack;
   refusals; ECU reboot mid-session; link loss -> E04; settings round trip; OTA check against local server.js.
5. HTTP contract server.js <-> dashboard fetch() <-> firmware OTA client (endpoints, headers, shapes).
6. Lead questions in my dimension: (b) NO_ROTATION after a ramped starter, (c) DTR/RTS on connect/reconnect,
   (e) AI system prompt vs A11/A13, (g) stop/off/shutdown vs estop paths (purge or not).
7. Docs/help text vs behaviour: only dangerous instructions (lead note).


## Results

### Integration harness (how to rerun)
Work dir W=SCR/fix/review2/work/contract
- W/sim: copy of tests/host/sim with `#include` of the REAL ECU_ManualV1.ino and a new `serve` mode (W/sim/serve.inc):
  firmware paced in real time on stdio; control lines `C egt|egtfault|rpm|sensor|button|stall|wifi|http|state`.
- W/web/bridge.js: REAL server.js started from a private run dir on 127.0.0.1 (ADMIN_TOKEN test value), REAL index.html
  served by it, headless Chromium (Playwright), fake Web Serial port bridged to the sim (page TX -> sim RX, sim lines ->
  page readable stream). All non-localhost requests are blocked and counted (0 in every run).
- Scenarios: `node W/web/i01_session.js` ... `i05_ota.js`. Firmware line logs: W/web/i0N.ecu.txt; console: i03.out.txt,
  i04.out.txt.

| run | result | what it proves |
|---|---|---|
| i01 session | 22 pass; the only fails are test timing (starter ramp-down after COOL_DONE keeps LIVE=1 for ~1 s) | connect writes only getcfg + hb (CRC), one EV:LINK\|ARMED, one CONFIG_DATA, form shows 740/800/160000; owner start sequence (starter 1200 -> valve1 -> ign -> pump steps -> valve2 -> ign off -> starter off) with no ERR line; Space -> exactly one EV:A03\|EGT=..; purge toast; no stop alarm; COOL_DONE ends purge; limits round trip 700/780/150000 confirmed from CONFIG_DATA |
| i02 trips | 47/47 | E02 (`egt 900 150`), E03 (`egtfault 1`), E04 (heartbeat worker killed), E05 (`stall 1200`), E06 (`rpm 175000`), E07 (`sensor 0`): exact ERR formats, banner + code + text, fuel/ign off, ACK disabled while LIVE=1, ACK -> EV:ACK\|code, banner cleared, link re-armed after E04 |
| i03 refusals | 8 pass, 1 fail (= contract-3) | NO_ROTATION (ign on), EGT_INVALID, ESTOP_HOLD after hardware button press, Vietnamese texts; dual-sync key (contract-6); button hold on a hot engine (contract-3) |
| i04 reboot/link | 10 pass, 1 fail (= contract-1) | POWERON vs PANIC reboot of a running engine; page re-arms link and re-reads config; page closed with fuel on -> ERR:E04 after 2.6 s + EV:A03 purge; new page shows latched E04 + purge |
| i05 OTA | 9/9 | real server.js: GET /firmware.bin with the sim's sketch MD5 -> 200 + x-MD5 + application/octet-stream + Content-Length -> firmware EV:OTA_NEW_VER, OTA=PENDING_30S, page pending modal; `ota cancel` -> EV:OTA_CANCELED; GET with the server's MD5 -> 304 -> EV:OTA_NO_NEW_VER + page text; 302 -> EV:OTA_ERR\|REDIRECT + page text "bị chặn bởi trang đăng nhập"; 200 text/html -> EV:OTA_ERR\|NOT_FIRMWARE. Page wrote `set ota host <url>` then `ota check` (both CRC'd, echoed RX OK) |

### Mechanical protocol diff (firmware <-> dashboard <-> SPEC 1, F6 table)
- Every `ERR:` / `EV:` token the firmware can print (E01..E07, REFUSED reasons TRIP_LATCHED, ESTOP_HOLD, EGT_INVALID,
  ENGINE_LIVE, ENGINE_HOT, NO_ROTATION, RANGE, DISABLED; A01..A06, BOOT, ACK, LINK, TRIP2, W07, W08, OTA_*) has a
  handler and (for refusals and OTA errors) a Vietnamese text in index.html. No pattern the page waits for is missing
  in the firmware. Stop confirmation uses the `-> [RX OK]: <cmd>` / `-> [RX Received]: <cmd>` echo, which the
  firmware prints for every STOP command (hb is never echoed). Every command the page sends is accepted by
  handleCommand. fix/notes/F6-protocol-table.md matches the code (spot-checked every row).
- Gaps (contract-5, -7, -9 below): commands with no UI path; SSID text unsanitised in WIFISCAN; whitespace collapse.

### Answers to the lead questions in this dimension
(b) NO_ROTATION after a ramped starter: the refusal text is shown in Vietnamese and is understandable for the
    ordinary case (starter not running). Two contract problems: the dual-sync key produces "starter 1010 accepted,
    pump 1010 refused" on the first press and "fuel accepted with START=1020 us, RPM=0, SIG=NONE" on the second press
    (contract-6); the text says "RPM <= 1000" also when the gauge shows an untrusted RPM > 1000. The assistant has no
    rule for NO_ROTATION (it only shows the toast).
(c) DTR/RTS: the page calls `setSignals({dataTerminalReady:false, requestToSend:false})` once right after `open()`
    on every connect and reconnect (recorded by the fake port; no other signal writes). On POSIX Chromium writes both
    bits atomically (no reset). On Windows the two bits are applied by separate calls, DTR first; if the port was
    opened with both asserted, the intermediate state DTR=0/RTS=1 is exactly the "EN low" state of the usual
    two-transistor auto-reset circuit (contract-2, not provable with a fake port, low confidence). Any such reset of a
    running ECU is then shown as a normal boot (contract-1, proven).
(e) AI system prompt (server.js 569-609) vs A11/A13 - wrong or missing statements: see contract-4 (10 items).
(g) Purge vs no purge. emergencyStop (purge when EGT invalid or > 80 C): dashboard E-STOP button / sticky bar /
    Space, `estop`/`coolstop`, hardware button PRESS, every trip E02..E07. allOff (cancels a running purge, starter to
    1000): dashboard ALL-OFF button / sticky bar / Shift+Space, `alloff|stop|off|shutdown`, E-STOP pressed < 2 s after
    ALL-OFF (page converts it to alloff), hardware button HELD >= 3 s, OTA confirm (EGT <= 100 enforced), `starter off`.
    Yes, a hot engine is left without purge by normal actions; the most surprising one is holding the physical E-stop
    button (contract-3). After allOff LIVE=0 although EGT=400 C and the shaft still turns, so the LIVE lock on
    config/OTA/WiFi/flash actions is released while hot.

## Findings

contract-1 (medium, high confidence) - A mid-run ECU reset that reports RST=POWERON (EN reset by USB control lines,
  supply connector glitch, reset button) is shown as a normal boot: info toast only, no red banner, no cooling button.
  Evidence: index.html 1233 ABNORMAL_RESET = {PANIC, INT_WDT, TASK_WDT, WDT, BROWNOUT}; handleBoot 2448-2468 shows the
  red banner + updateBootCool() only for those, else `showToast('ECU vừa khởi động (RST=..)', 'info')`. On ESP32 an
  EN-pin reset or a power cycle reports POWERON. i04 (real firmware + page): engine at EGT 480/RPM 45000 on fuel, ECU
  killed and restarted with SRV_RST=POWERON, EGT 510, shaft 38000: firmware prints `Boot EGT=510.0C` and
  `EV:BOOT|RST=POWERON|...`, no purge after the reboot; page: boot banner empty, cool button absent, toast
  "ECU vừa khởi động (RST=POWERON, VER=8.0)." Same run with RST=PANIC: red banner + cooling button. Also the trip latch
  and purge state are lost with the reboot (RAM). Mitigation present: the assistant shows "CÒN NÓNG ... Chạy đề".
  SPEC W1 (line 259) asks for "if EGT is hot offer the cooling button".
  Fix: decide the banner on heat, not only on the reset reason: in handleBoot (or on the first WEB_DATA after it) show
  the red banner + cooling button when the last telemetry before the boot had LIVE=1 or PURGE=1, or the first
  post-boot EGT is > 80 C or invalid; optionally add `EGT=` to EV:BOOT so the decision needs no second frame.

contract-2 (medium, low confidence - not testable with a fake port) - The single setSignals call on connect can
  reset a running ECU on Windows. index.html 2200 `p.setSignals({ dataTerminalReady: false, requestToSend: false })`
  after every open (connect button and link-lost "reconnect", 2084/2175). If the OS/driver opened the port with DTR
  and RTS asserted and the implementation clears DTR before RTS (Chromium on Windows uses separate EscapeCommFunction
  calls), the transient DTR=0/RTS=1 pulls EN low on the standard NodeMCU/DevKit auto-reset -> ECU reset during a
  reconnect, i.e. while the engine may be purging or running -> outputs off, no purge, shown as POWERON
  (contract-1). Fix: two calls in a non-resetting order: `setSignals({requestToSend:false})` then
  `setSignals({dataTerminalReady:false})` (intermediate state DTR=1/RTS=0 = IO0 low, EN high, no reset); verify on the
  owner's Windows PC with a scope/LED on EN; document that reconnecting during a run may reset boards with auto-reset.

contract-3 (medium, high confidence; spec-conforming, owner decision) - Holding the physical E-stop button >= 3 s
  cancels the cooling purge of a hot engine. ECU_ManualV1.ino updateButton 2366-2387: PRESS -> emergencyStop("BUTTON")
  (purge), HOLD >= 3 s -> allOff("BUTTON") + EV:A05 (allOff cancels the purge, SPEC 161-162). i03: EGT 400, starter
  1200, fuel on; button held 3.6 s -> `EV:A03|START=1200`, `-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot).`,
  3 s later `EV:A05`; telemetry `EGT=400.0C | RPM=5000 | START=1000us | PURGE=0 | LIVE=0`. Page toasts: "ĐÃ DỪNG KHẨN
  CẤP — giữ mô-tơ đề ... để thổi làm mát" then "ĐÃ TẮT TOÀN BỘ" (warning, nothing about heat); assistant "CÒN NÓNG".
  Press-and-hold is the natural panic gesture on an E-stop button and its own console text promises "purge if hot".
  LIVE=0 at 400 C also unlocks config/OTA/WiFi/flash buttons (engineLive() ignores heat and rotation).
  Fix (owner): make the long press keep the purge when EGT is invalid or > 80 C (long press = all-off only when cold),
  or require release + second long press; on EV:A05 with hot EGT the page should show a danger banner with the cooling
  button.

contract-4 (low-medium, high confidence) - AI system prompt (server.js 569-609) contradicts A11/A13 and the code:
  1. 581 E02 "EGT > egtmax trên 2 mẫu liên tiếp ... PEGT > pegtmax trên 2 mẫu liên tiếp" - code (EgtGuard.h 27-28):
     current sample over AND >= 2 of the last 3 over, for both rules.
  2. 582 E03 only "không hợp lệ liên tục >= 1 s" - missing the flapping rule (>= 13 of the last 24 reads, ~2.9 s, A13a).
  3. 585 E06 missing: every VALID value counts, trusted or not, and an AMBIG 2-pulse train trips at about HALF the limit
     (RpmV2.h 22, 29-33; A11d). An AI seeing E06 at ~80000 rpm will call it a real over-speed.
  4. 586 E07 missing TRUSTED in the qualification and the fast rule (last VALID >= 0.85 x maxrpm, edges continue,
     ~400 ms, A11e).
  5. 593 W07 "RPM hiện không hợp lệ (SIG khác OK ...)" - wrong: W07 also fires with SIG=OK when the value is UNTRUSTED
     (RpmV2.h 730 `!(state_ == VALID && trusted_)`, A11f); the AI may call SIG=OK + W07 a contradiction.
  6. 597 RNOISE set "CLEAN / WARN / NOISY / NO_SIGNAL" - missing AMBIG and UNTRUSTED (A11a).
  7. 596 "RPM = RPM đã kiểm chứng" - with RNOISE=UNTRUSTED the value is shown with SIG=OK but is no proof of rotation.
  8. 594 event list lacks EV:W08|RPM_UNTRUSTED (A11b) and EV:TRIP2|<code> (A11g); the prompt says "chỉ dùng các sự
     thật sau", so the AI cannot interpret them.
  9. 587 NO_ROTATION "bugi + nhiên liệu khi trục chưa quay" - definition is starter output > 1000 us or trusted VALID
     RPM > 1000 (A11c), an untrusted RPM does not count.
  10. 600 "PEGT = EGT + 3 x dEGT" - PEGT equals EGT when no gradient exists (A13c).
  Also 602 recommends `set rpmfilter|ppr|rpmedge|linktimeout`, which the dashboard cannot send (contract-5).
  Fix: update the prompt lines above (text only); add W08/TRIP2/AMBIG/UNTRUSTED.

contract-5 (low, high confidence) - Firmware commands with no dashboard path: `set sdlog on|off` (the firmware's own
  SD status text tells the operator to "send 'set sdlog on'", ECU_ManualV1.ino printSdStatus 1346-1357), `sdstatus`,
  `esccal start`, `set ppr|rpmfilter|rpmedge|linktimeout` (recommended by the AI prompt), `rpmdetail`,
  `ota confirm force`. index.html has no free-text command input; a second serial terminal cannot open the port while
  the page holds it. Fix: a guarded console input (LIVE-locked, STOP commands excluded) or buttons for these.

contract-6 (low, high confidence) - Dual-sync key ']' at rest: i03 with valve1 open, IGN on, starter and pump 1000:
  first ']' -> `starter 1010` accepted, `pump 1010` 9 ms later -> `ERR:REFUSED|NO_ROTATION|pump` (startUs not yet
  ramped above 1000), while the page had already toasted "ĐỒNG BỘ: Đã TĂNG Đề (1010µs) & Bơm (1010µs)"; second ']' ->
  `starter 1020` and `pump 1010` accepted with telemetry RPM=0, SIG=NONE: fuel + ignition with a starter at 1020 us
  (inside most ESC dead-bands) counts as rotation (A11c); `EV:W07|RPM_UNVERIFIED` follows after 3 s. REFUSE_TEXT
  NO_ROTATION ("đề chưa chạy, RPM <= 1000") is also shown when the gauge displays an untrusted RPM > 1000.
  Fix: adjustDual (2705-2726) should not raise the pump while telemetry START <= 1000 or SIG is not OK/trusted (raise
  the starter only and say why); text: "chưa có bằng chứng trục quay (đề <= 1000 µs và RPM chưa hợp lệ/đáng tin)".

contract-7 (low, high confidence) - WIFISCAN prints raw SSIDs (ECU_ManualV1.ino 2423 `Serial.print(WiFi.SSID(i))`),
  separators `|` and `,`. An SSID (32 bytes, any octets, broadcast by anyone nearby) with CR/LF injects a full line
  into the dashboard parser (e.g. `\nERR:E04|LINK_LOST|MS=1` -> trip banner, `\nEV:BOOT|RST=PANIC` -> red banner, a fake
  `WEB_DATA|` frame); `|`/`,` in an SSID split the list. Only when a scan is requested (LIVE-locked). Fix: replace
  bytes < 0x20, `|`, `,` in the SSID before printing (or hex-encode).

contract-8 (low, high confidence) - ACK is disabled while LIVE=1 (index.html sendAck 2813-2817 / button state) but the
  firmware accepts `ack` whenever fuel is off (2238-2249). After a trip the purge keeps LIVE=1 for up to the cool-down
  time; the only way for the operator to clear the banner sooner is `starter off`/ALL-OFF, which ends the purge.
  Fix: enable ACK when TRIP!=NONE and PUMP=1000/IGN=0/V1=V2=0 (fuel off), independent of the purge.

contract-9 (low, high confidence) - normCmd (index.html 1272) collapses every whitespace run and trims, and is applied
  to `set wifi <ssid> <password>` (3476): a password with double spaces or leading/trailing spaces is changed before it
  reaches the ECU -> WiFi/OTA silently fails. Fix: do not normalise the argument part of `set wifi`.

## Coverage / not covered
- Covered: mechanical diff both ways + SPEC 1 + F6 table; live integration i01..i05 (real firmware <-> real page <->
  real server.js, localhost only); HTTP contract for /firmware.bin (304 / 200 + x-MD5 / redirect / text/html) and
  /api/firmware/info; docs only for dangerous instructions (HELP_TEXT, printSdStatus).
- Not covered: (h) CSV import / server analysis of a mixed SD file; real Windows DTR/RTS behaviour (contract-2 is
  reasoning only); flasher (esptool) path; AI endpoint round trip (no outside service).
