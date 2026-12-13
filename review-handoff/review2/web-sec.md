# Final review - dimension web-sec (dashboard security / robustness)

Scope: `PROJECT_CURRENT/Tools/index.html` (4665 lines, committed in d231819, working tree clean), `Tools/vendor/*`,
against SPEC section 3 W2/W3 + A10, plus lead question (c) (DTR/RTS auto-reset on connect / reconnect).
Work dir: `SCR/fix/review2/work/web-sec/` (harness copy in `harness/`, experiments
`harness/x01..x07_*.js`, real-server fixture `realsrv/`, replay `exp/replay_w3.js`).

## Plan (checks I intended to run) and status
1. Sink inventory: every innerHTML / insertAdjacentHTML / outerHTML / document.write / setAttribute / href / src /
   download / eval / new Function / timers-with-strings / location / window.open; classify static vs data-bearing - DONE.
2. Full dashboard harness (29 scenarios incl. s17 XSS payloads, s21 exact CSP, s19 real esptool-js) once - DONE: 630/630 pass.
3. Real `server.js` (its own CSP / nosniff / express.static MIME) serving the dashboard offline: CSP violations, Chart.js,
   esptool-js module import, admin token 401 flow, token never logged - DONE (x03).
4. Vendored libraries: recompute SHA-256 from the npm tarballs in `work/web-sec/dl/`, licences, no CDN - DONE.
5. Flasher code review (module load, API of 0.4.3, image checks, LIVE refusal, success only after writeFlash, port
   handling afterwards) - DONE (code + s19/s23 results).
6. Admin token: storage, logging, URL, 401/503 - DONE (code, s20, x03 with the real server).
7. Smart Assistant: replay of the SD logs incl. the 200 auto-start-format files the W3 replay skipped; no command sent - DONE.
8. CSV export completeness - DONE (code + x06).
9. Long session: 9 h of 2 Hz telemetry + events (x02) - DONE.
10. Lead question (c): DTR/RTS on connect / reconnect, running engine during a reconnect - DONE (code + x01 model).
11. Robustness extras: storage blocked (x05), file drop on the page (x07, inconclusive headless).

## Results of the checks that found nothing
- Sinks (index.html): data-free `innerHTML` only at 3075/3086/3088 (static WiFi-scan placeholders); 3938 `box.innerHTML =
  renderSimpleMarkdown(...)` - escapeHtml (5 chars) runs FIRST, then only attribute-free tags (h1-3, blockquote, li,
  strong, em, code, br); text capped at 200,000 chars. Everything else that carries ECU / server / file / storage data uses
  textContent / text nodes / `.value` (SSID list 3098-3120, toasts 2641-2652, assistant 3407-3422, consoles 3668-3681,
  versions 4172-4191, BUILD 2819-2834, CONFIG_DATA -> input `.value` 3029/3033, fw log, file name `confirmFileName`).
  `a.href` only `URL.createObjectURL(blob)` (3845); `a.download` = locally built name; `title` only static strings; no
  document.write / outerHTML / insertAdjacentHTML / eval / new Function / string timers / window.open / location
  assignment / `<form>`. `className` built from fixed strings only. -> no ECU-, server-, URL-, storage- or file-derived
  string reaches markup unescaped. s17 (hostile SSID / console / ERR / EV / EV:BOOT / CONFIG_DATA / WEB_DATA / version /
  AI markdown / localStorage) passes.
- CSP: real server header `default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline';
  img-src 'self' data: blob:; connect-src 'self'; worker-src 'self' blob:; frame-ancestors 'none'`. Page served by the
  real server.js (x03): 0 violations, Chart.js loaded, `loadEsptool()` -> ESPLoader function, no external request.
  s21 (same string) 12/12.
- Vendor: chart-4.6.2.umd.min.js 3f288f4f...e113 = `package/dist/chart.umd.min.js`; esptool-js-0.4.3.bundle.js
  9a7ba7bc...ea9a = `package/bundle.js`; chart.js.LICENSE.md 41a84aa2... and esptool-js.LICENSE 1c25f292... identical to
  the tarball files; tarballs 24bdaa65... / 0875fc57... as in vendor/README.md. pako notice kept inside the bundle.
  No http(s) URL / CDN left in index.html (only the placeholder text `https://.../firmware.bin`).
- Flasher: ES-module import with Buffer shim, file:// refused with text; checkAppImage (0xE9, chip id 0, app descriptor
  @32, 64 KiB..1,310,720); flashBlockReason re-checked right before the port is taken; success toast only when
  `ok` (set after `writeFlash` resolved with the stub MD5 equal to the file); errors mapped to text; port closed after
  esptool-js finished (<= 5 s), reopened, RTS reset pulse; BUILD compared after reboot. s19 62/62, s23 6/6.
- Admin token: sessionStorage key `ecuAdminToken` only, never in localStorage / URL / console; Bearer header only on the
  two admin calls (same-origin); with the real server: wrong token -> 401 JSON -> modal asks again -> correct token -> 200;
  server log does not contain the token (x03). 503 `admin_token_not_configured` explained (s20).
- Smart Assistant: decision block 3127-3387 contains no sendCmd/rawWrite/issueStop/writer/DOM access. Replay on the final
  page: 65 manual-format logs -> DANGEROUS 0, hot-start frames 34 all alarmed; the 200 auto-start-format logs the W3 replay
  skipped (39 with DATA rows, 1,611 frames, mapped columns egtC/dEgtCps/rpm/pumpUs/starterUs/ign/valve1/valve2) ->
  DANGEROUS 0, fuel-up advice 0 (`exp/replay_w3.js`, env ONLY_AUTO=1).
- Long session (x02, 64,800 frames = 9 h at 2 Hz + echo/W08/REFUSED lines, fed in 191 s): JS heap 3.3 -> 5.5 (1 h) ->
  7.2 (6 h) -> 7.3 MB (9 h); telemetry DOM capped at 2000, serial console DOM < 2000 cap, chart 30 points, toasts <= 6,
  session ring 43,200 rows, string table 12 entries, event map 72; CSV export of 43,200 rows 231 ms; no page error.

## Findings

### web-sec-1 (high, confidence medium) - Reconnect reboots the ECU on the owner's auto-reset hardware: kills a running engine / the E04 cooling purge, erases the trip latch, and the dashboard reports it as a normal power-on (lead question c)
- What the page does: `connectSerial()` (index.html:2186-2226) = `port.open({baudRate:115200})` then
  `setSignals({dataTerminalReady:false, requestToSend:false})` (2200), used by the connect button (2175) and the
  link-lost banner button (2084) without any confirmation, whatever the last known engine state was. The flasher resets
  deliberately (esptool-js classic reset; `fwPulseReset` 4408-4412 after the flash). No other setSignals.
- Why it reboots: NodeMCU-32S auto-reset = EN pulled low while RTS asserted and DTR not (EN = !(RTS && !DTR)).
  (1) Owner evidence (review web-logic-14 + verify): with the OLD page (open only, no setSignals) 26 of 27 SD sessions with
  CONFIG_LOADED show the connect itself rebooting the ECU -> on the owner's PC/driver the open already produces the edge.
  (2) Chromium on Windows applies setSignals as two driver calls, DTR first then RTS (EscapeCommFunction CLRDTR, then
  CLRRTS - from memory of serial_io_handler_win.cc, could not fetch the source here: proxy 403), so after open (DTR=RTS=1)
  the page's own `setSignals(false,false)` passes through DTR=0/RTS=1 = EN low = reset. On Linux/macOS (TIOCMBIC with both
  bits in one ioctl) the page's call is atomic.
- Experiment `harness/x01_reconnect_reset.js` (copy of the W harness, lib.js extended with OS modem-line models; run:
  `cd .../work/web-sec/harness && node x01_reconnect_reset.js`). Engine on fuel (PUMP 1300, V1, V2, EGT 650, RPM 95k,
  LIVE=1) -> USB lost -> ECU trips E04 and purges (START 1300, PURGE=1, EGT 600) -> operator clicks "Kết nối lại":
  - harness default / linux-like: 0 resets, page shows TRIP E04 banner, PURGE chip, assistant "ECU đã ngắt khẩn cấp (E04)".
  - windows-like and owner-log-like: ONE click, 1 ECU reset -> ECU state `start=1000, purge=0, trip=NONE` with EGT 600 °C;
    page: bootBanner NOT shown, bootCoolBtn hidden, tripBanner gone, safety chips "ĐÃ KẾT NỐI · HB ARMED","ĐẦU RA AN TOÀN",
    only toast "ℹ️ECU vừa khởi động (RST=POWERON, VER=8.1)." (blue, 5 s). The E04 line itself was emitted while the port
    was down, so the operator never sees that a trip happened. Only the assistant card says "Đã dừng nhưng EGT còn 600 °C -
    Chạy đề ... để thổi nguội".
- Why the operator is misled: an EN reset is reported by the ESP32 as POWERON (`esp_reset_reason()` = ESP_RST_POWERON),
  which `ABNORMAL_RESET` (1233) treats as normal -> `handleBoot` (2448-2467) shows the info toast only; `connectSerial`
  calls `resetTelemetryState()` (2206) which removes the trip banner. Same if the operator reconnects within the 3 s link
  time-out while the engine is still on fuel (abrupt stop, no purge) or after a page reload during a run.
- Related path: a deliberate "Ngắt kết nối" while live (2 clicks) runs `resetTelemetryState()` (2266) -> `flashBlockReason`
  (4353-4361) only remembers `link.fatal`, so the USB flasher (which resets the ECU) is then allowed with only the generic
  "Trang CHƯA kết nối ECU" note although the page knew LIVE=1 a few seconds earlier.
- Test gap: the harness FakePort.open (fix/web/harness/lib.js:371) never changes DTR/RTS, so s09 "reconnect from the
  banner" passes without modelling the reboot the earlier review established.
- Fix (bounded): (a) split the call into `setSignals({requestToSend:false})` THEN `setSignals({dataTerminalReady:false})`
  (from DTR=RTS=1 that passes through DTR=1/RTS=0 = only IO0 low, EN stays high) - removes the page-made reset on Windows;
  (b) remember the last telemetry state across link loss / disconnect (LIVE, PURGE, EGT, TRIP): if it was not "stopped and
  cold", the reconnect / connect / flash buttons need a second click with the text "Kết nối lại có thể KHỞI ĐỘNG LẠI ECU
  (mạch tự reset DTR/RTS): động cơ / thổi làm mát sẽ dừng ngay"; (c) an EV:BOOT (any RST) within ~10 s after a connect that
  followed such a state -> red boot banner + cooling button + "chốt lỗi trước đó đã mất do ECU khởi động lại"; (d) owner
  hardware: disable auto-reset on the flight ECU (as already recommended); (e) harness: model open()/setSignals modem-line
  sequencing.

### web-sec-2 (low, confidence high) - AI payload sends WiFi SSID, LAN IP and the OTA URL/host to the server / Gemini; the redaction test passes only because the fake ECU never prints the real firmware's lines
- Code: `redact` / `keep` (index.html:3885-3887) remove only `WIFI=<ip>`, `WIFI_SSID=`, `OTA_URL=`, WIFISCAN and the page's
  own `set wifi` / `set ota host|url` TX lines. The real firmware prints SSID / URL / IP in other formats:
  ECU_ManualV1.ino:658 `WIFI: Connecting to '%s'...`, 938 `HTTP OTA: checking <url>`, 1029, 1884 `wifi ssid=.. | ota
  url=..`, 2047 `CONNECTED | IP=..`, 2127 `HTTP OTA: Host URL set to -> <url>`, 2444 (IP).
- Experiment `harness/x04_ai_redaction.js`: leaked strings in the /api/analyze-logs body:
  `["MyHomeNet","192.168.1.77","owner-host.example","secret-path"]` (s23 checks only CONFIG_DATA keys + a page TX line).
- Impact: privacy (home SSID, LAN IP, the owner's public host / secret path go to a third-party AI provider); no password.
- Fix: drop or mask any line matching `/WIFI:|wifi ssid=|IP=|HTTP OTA: (checking|Host URL|outputs safe)|https?:\/\//i`
  (or mask URLs / quoted SSIDs generically) before building the payload; extend s23 with the firmware's real lines.

### web-sec-3 (low, confidence high; pre-existing pattern) - With site storage blocked the dashboard is dead and says nothing
- index.html:3623-3624 read `localStorage` at script top level without try/catch (sessionStorage is wrapped). When Chrome
  blocks site data for the origin ("Block all cookies"/site setting) the getter throws SecurityError; the rest of the
  inline script never runs, later `let/const` stay in TDZ.
- Experiment `harness/x05_storage_blocked.js`: page errors `SecurityError ...localStorage`, then `ReferenceError: Cannot
  access 'isFlashingInProgess' before initialization` on clicking Connect; nothing is sent (no hb, no estop), no message.
  Fails safe (no control at all) but blocks normal use with no explanation.
- Fix: wrap both reads/writes in try/catch (default true), as done for sessionStorage.

### web-sec-4 (low, confidence high) - CSV "Events" column silently drops everything after 8 ERR/EV lines between two telemetry rows
- index.html:3757 `if (tok && r.pendingEv.length < 8) r.pendingEv.push(tok);` - no count, no marker, first-come wins.
- Experiment `harness/x06_csv_events.js`: 8 × `ERR:REFUSED|ESTOP_HOLD|pump` then `ERR:E06|...`, `EV:A03|EGT=612.0`,
  `EV:TRIP2|E02`, then WEB_DATA -> exported Events cell `EV:LINK:ARMED REFUSED:ESTOP_HOLD ×7`: the trip report, the purge
  start and the TRIP2 are missing from the CSV (the TRIP column still shows the latched code from WEB_DATA, A03/TRIP2 are
  lost; the console download still has them).
- Fix: raise the cap (e.g. 64) and/or keep ERR:E0x / EV:A0x / EV:TRIP2 / EV:BOOT ahead of REFUSED tokens and append
  `+N` for dropped tokens.

### web-sec-5 (low, confidence low) - No dragover/drop handler: a file dropped outside the two file inputs uses the browser default (open the file in the tab)
- No `dragover`/`drop` listener in index.html. Desktop Chrome opens a dropped displayable file (txt/image/html) in the
  tab; while LIVE the beforeunload guard (1594-1596) then shows the native "Leave site?" dialog, which blocks the main
  thread (hb writes stop -> E04 after 3 s); "Leave" drops the serial link.
- x07 (CDP Input.dispatchDragEvent in headless Chromium) did NOT navigate -> not reproduced here; listed only because the
  default is well known for desktop Chrome. Fix: `window.addEventListener('dragover', e => e.preventDefault())` and a
  `drop` handler that prevents default outside the file inputs.

## Answer to lead question (c) (summary)
- connect and every reconnect: `open(115200, 64 KiB)` + one `setSignals({DTR:false, RTS:false})` (2200), no warning, no
  memory of the previous engine state; flasher: esptool-js reset sequence + explicit RTS pulse afterwards.
- running engine on reconnect: on the owner's hardware (log evidence) and on Windows (page's own setSignals ordering) the
  ECU reboots -> engine stops abruptly / the E04 cooling purge stops at EGT ~600 °C, trip latch erased, page shows a
  POWERON info toast only (web-sec-1). On Linux/macOS with an atomic open the ECU keeps running its E04 stop + purge and
  the page shows TRIP E04 correctly.

## Coverage notes / not checked
- Not run on real hardware or real Windows Chromium: the DTR-then-RTS order of Chromium's Windows setSignals is from
  memory (source fetch blocked).
- Drag-and-drop navigation not reproducible headless (web-sec-5 low confidence).
- SSID line injection (raw SSID bytes incl. newline in WIFISCAN) is the curated firmware item fw-ota-wifi-6 / W-B3 -
  not re-reported. W-A*/W-B* dashboard items in curated-final-web.md are pending by design, not reviewed.
- Lead questions (a), (b), (d)-(h) belong to other dimensions.
