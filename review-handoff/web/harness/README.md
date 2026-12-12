# Dashboard harness (W1 control path + protocol v2, W2 security / flasher, W3 assistant / CSV / OTA)

Loads the REAL `PROJECT_CURRENT/Tools/index.html` (plus `vendor/`) from a local HTTP server on
`http://127.0.0.1:<random port>` into headless Chromium (Playwright, `chromium.launch()` without options).
Every request that is not to that origin (or `blob:`/`data:`) is aborted and recorded, so the page is tested
"offline". No remote host is ever contacted.

## Run

    node run_all.js            # all scenarios, exits 1 if any check FAILs / crashes / times out
    node run_all.js s03 s04    # selected scenarios
    node s06_heartbeat.js      # a single scenario

Each check prints `PASS <scenario>: ...` or `FAIL <scenario>: ... -> detail`; each scenario ends with
`SUMMARY`; `run_all.js` prints `TOTAL` and `ALL PASS` (exit 0) or the list of failed scenarios (exit 1).
Runtime about 11-12 minutes on an idle machine (s19 waits ~50 s for the "no bootloader answer" cases, run in parallel;
s32 ~100 s). s36 starts the full Chromium build (`channel: 'chromium'`, part of the Playwright install) for a profile that
blocks site data. On a shared machine run `nice -n -5 node run_all.js`.

## Files

- `server.js` - static server for `Tools/` + API stubs (`/api/version`, `/api/firmware/info` with `md5`,
  `/api/firmware/upload-bin`, `/api/analyze-logs`, `/firmware.bin`). Modes: `api: 'redirect'|'unauth'|'down'`;
  `csp: 'server'` (the CSP string read from the repo's `server.js`), `'task'` (the exact CSP string of the W2 task,
  `TASK_CSP`) or `'noworker'` (same without `worker-src`). Admin endpoints (upload, analyze) like the real server:
  `admin: 'ok'` (needs `Authorization: Bearer <ADMIN_TOKEN>`, else 401 JSON `{"error":"unauthorized"}`), `'503'`
  (`{"error":"admin_token_not_configured"}`); every admin request's Authorization header is recorded in `srv.auth`,
  bodies in `srv.bodies`; upload re-checks the image (magic, size, app descriptor). `/firmware.bin` serves the real
  build `PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin` (read only) unless `fwBin` is given;
  `fwInfoVersion` / `webVersion` / `analysis` inject hostile strings. `spa: true` answers `index.html` for an unknown
  GET without a file extension (deep links, like the repo server); every request is recorded in `srv.hits`.
- `lib.js` - page setup and the in-page init script:
  - fake Web Serial port (`navigator.serial`), records `setSignals` / `open` options; modem lines like current
    Chromium on every platform: `open()` asserts DTR and RTS, a `setSignals` call with both members is applied as two
    driver changes, DTR first (`atomicSignals: true` = one atomic change), `close()` drops both lines; every line
    change is logged (`window.__lines`), every moment in the auto-reset state DTR=0 / RTS=1 (EN low) in
    `window.__resetSeen`, call / open times in `window.__sigTimes` / `window.__openAt`. `openReset: true` = a driver
    that raises RTS before DTR on open (the board resets); `ecuPersist: true` = the fake firmware keeps its link state
    across a port open; after a reset the fake firmware sends no telemetry before `EV:BOOT` (300 ms); writes are delayed by
    `writeDelayMs` + 115200-baud serialisation time (one frame at a time, like a real `WritableStream` sink);
    every frame is logged with start time, end time, command and CRC check (`window.__ecu.tx`);
  - fake ECU, protocol v2 (`WEB_DATA` with `PROTO=2|TRIP|LINK|PURGE|LIVE|RQ|REDGE|LOOP`, `hb` arms a 3 s link
    watchdog -> `ERR:E04`, `ack`, `getcfg` -> `CONFIG_DATA`, `estop`/`coolstop` -> echo + `EV:A03|..`/`EV:A04`,
    `alloff` -> `EV:A05`, `ERR:REFUSED|TRIP_LATCHED|ESTOP_HOLD|NO_ROTATION`, `EV:A01`) or old firmware
    (`oldFw: true`: no PROTO, `hb`/`getcfg`/`ack` unknown); knobs: `ignoreStop`, `confirmAfter`, `echoStop`,
    `ignoreSet`, `ignoreIgn`, `dropConfig`, `noRotationCheck`, `telemetry`, `fields` (WEB_DATA overrides), `linkTo`
    (`LINK_TO` in CONFIG_DATA; 0 = watchdog off), `emit(line)`, `trip(code)`; the echo masks a Wi-Fi password like
    the firmware (`set wifi <ssid> ****`); serial gate of the firmware with its numbers (`txGate: { replyPad }`, other
    members overridable): 4096-byte TX ring drained at 115200 baud, every write costs its bytes + CR LF + a 28-byte ring
    item, free room reported as at most 2020 bytes while data is queued; while free room < `reserve` (RX_EXEC_RESERVE
    = 1536) a non-STOP line other than `hb` and a fuel-reducing `pump <us>` is not executed, the first one of an episode
    answered `ERR:REFUSED|BUSY|<word>`, one `EV:RX_BUSY|DROPPED=<n>` when room returns (`window.__ecu.gate`: `busy`,
    `maxUsed`); `help` = one write of ~1150 bytes (16 lines), printed only with `essReserve` (TX_ESS_RESERVE = 384)
    left free, else `help: serial output busy - send help again.`; `showcfg` = the firmware's SETUP block (one write);
    non-fatal (`failNonFatal(name)`) and fatal (`failFatal`) read errors, USB unplug (`__serialDisconnect()`);
    HTTP OTA like the firmware: `ota check [force]` (refused ENGINE_LIVE; without `force` EGT_INVALID when `egtInvalid`
    and ENGINE_HOT if EGT > 100; `EV:OTA_ERR|NO_URL` with an empty `otaUrl`; answer `otaCheck`: `'new'` / `'unverified'`
    -> pending + `OTA=PENDING_30S` + `EV:OTA_NEW_VER` / `EV:OTA_NEW_VER|UNVERIFIED`, any line, default
    `EV:OTA_ERR|NO_WIFI`), `ota confirm [force]` (same refusals, "No update pending"), `ota cancel` (`EV:OTA_CANCELED`),
    `set ota on|off` -> `ERR:REFUSED|DISABLED|set ota` (default build), `set ota host|url <u>` (ENGINE_LIVE, RANGE > 191
    chars, cancels a pending update, stores `otaUrl`, answers CONFIG_DATA); `egtInvalid: true` = telemetry
    `EGT=ERR(OPEN)` / `PEGT=ERR`; `wifi scan` -> `WIFI: Starting async scan...` then the `wifiScan` line (default
    `WIFISCAN: NONE`, refused ENGINE_LIVE);
  - background-tab emulation: `hidden: true` makes `document.visibilityState === 'hidden'`, `throttleMs: N` clamps
    every main-thread `setTimeout`/`setInterval` to >= N ms (Chromium headless cannot really hide a tab; timers inside
    a Worker are not clamped, exactly as in a real background tab). The fake ECU uses the unclamped timers;
  - keydown / pointerdown timestamps and write-queue length captured in the capture phase before the page's own
    listeners (for latency measurement); every page `WritableStreamDefaultWriter.write()` call is timestamped
    (`window.__wcalls`), every frame records its scheduled end `tDue` next to the real end `tDone` (timer lateness of the
    fake port under machine load); `alert/confirm/prompt` replaced by recorders;
  - CSP violations: `securitypolicyviolation` events (`window.__csp`) and console "Content Security Policy" messages
    (`log.csp`) — scenarios fail on any;
  - Chromium Web Serial semantics: `port.readable` is re-created after a cancelled stream while open, bytes that arrive
    while no stream exists are kept until the next one (dropped on close), `setSignals` on a closed port throws
    `InvalidStateError`, `close()` with a locked stream throws `TypeError`;
  - fake ESP32 for the flasher (`window.__rom`): auto-reset circuit (EN = !(RTS && !DTR), IO0 = !(DTR && !RTS),
    IO0 sampled 10 ms after EN rises), ROM banner, SLIP, SYNC / READ_REG (chip magic, efuse) / MEM_* (stub upload,
    "OHAI"), CHANGE_BAUDRATE (chip baud follows, wrong baud = no answer), FLASH_DEFL_* (inflated with
    `DecompressionStream`), SPI_FLASH_MD5 (MD5 computed in Node via `window.__nodeMd5`), ERASE_FLASH; after a reset
    into the app the fake firmware boots with `EV:BOOT|...|BUILD=<first 8 hex of the flashed MD5>`. Behaviours
    (`ecu: { rom }`): `'ok'`, `'silent'` / `'chatty'` (board without auto-reset; chatty = firmware keeps talking),
    `'badmd5'`, `'stall'` (`romStallAfter` blocks), `'esp32s3'`, `'nostub'`. The real vendored esptool-js 0.4.3 runs
    against it unmodified.

## Scenarios

| file | proves |
|---|---|
| s01_load_layout | zero console/page errors on load with the network blocked (and with the served CSP); Chart.js from `vendor/`; worker running; E-STOP and ALL-OFF visible, on top and really clickable with every modal (incl. the admin-token modal), every banner and a toast flood open, at 1366x768 and 390x844 |
| s02_connect_reads_only | after connect only `getcfg` (once) and `hb`; DTR and RTS released with two calls, `{requestToSend:false}` first, then `{dataTerminalReady:false}`; poisoned localStorage ignored; form shows CONFIG_DATA; BUILD vs server md5 (same / different); EV:BOOT re-reads config once |
| s03_estop_latency | Space / mouse E-stop while a 45-50 command write backlog and slider drags are in progress on a slow link (15 ms per write): the page calls `writer.write(estop)` within 5 ms of the key/click (measured < 0.5 ms), no frame starts between the key and the estop frame, estop is the very next frame after the one in flight, estop fully written within ~2 writes (<= 45 ms after subtracting the fake port's own timer lateness, which is bounded by the lateness the frames before the key already had; raw time printed and capped at 120 ms), queued/throttled slider commands dropped, no fuel command for 1.5 s |
| s04_estop_retry_alarm | no answer -> exactly 1+5 writes 300 ms apart then the persistent alarm "KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP" (also with hidden tab + 1 s timers); late answer clears it; answer on 2nd write; EV:A04-only and echo-only confirmations; foreign echoes / mid-line codes ignored; Shift+Space ALL-OFF; Space < 2 s after ALL-OFF re-sends alloff; never-connected and USB-lost cases |
| s05_fuel_hold | slider, custom value, toggles, `[`/`]`, pending throttled value, direct `sendCmd`: no fuel-direction frame for 1.5 s after estop or alloff; starter and STOP commands still pass; operator told; works again after the hold |
| s06_heartbeat | hb median 500 ms, max gap < 800 ms with a visible tab, hidden tab + 1 s timers, hidden tab + 10 s timers, served CSP; ECU watchdog never trips; nothing written after disconnect; CSP without `worker-src blob:` -> main-thread fallback + warning; `file://` works |
| s07_old_firmware | no PROTO -> notice after 3 s, never `hb`/`getcfg`/`ack`, `showcfg` for the WiFi dialog, sliders and E-stop work as before |
| s08_demo_exclusion | demo badge, demo never requests/writes the port, connecting ends demo, demo refused while connected |
| s09_read_loop | 4 kinds of non-fatal read errors, garbage/invalid UTF-8/10 kB line, throwing line handler: loop survives and E-stop confirmation still processed; fatal error and USB unplug -> link-lost banner, port released, E-stop alarm, reconnect from the banner; telemetry silence -> banner after 2 s, locks on |
| s10_protocol_ui | TRIP banner + ACK (disabled while LIVE=1), E02..E07 texts, EV:BOOT abnormal reset banner + cooling button (EGT > 100), ERR:REFUSED texts incl. NO_ROTATION, SIG OK/STALE/LOST/NONE, EGT fault, chart gaps (null not 0), A03/A04/A06/W07/OTA_ERR REDIRECT texts, PURGE/LIVE chips from telemetry, injection attempts in every ECU-provided field |
| s11_live_lock | LIVE=1 disables all 14 config/OTA/flash/WiFi/SD buttons with a tooltip and the functions refuse when called directly; beforeunload guard; disconnect needs a 2nd click while live; stale telemetry = locked |
| s12_no_dialogs | no `alert(`/`confirm(`/`prompt(`/navigation in the source; all former dialog paths exercised without any dialog (incl. a real 2-click erase session) |
| s13_space_focus | Space = one estop from body, sliders, buttons, checkbox, number input, safety-bar button, modal button, with the link-lost banner; text/password fields keep Space; auto-repeat ignored; `[` in number fields, End/PageUp on sliders ignored |
| s14_api_no_navigation | API redirect (login page) / 401 / network down (token preset, valid image so the server is really reached): never navigates or reloads, errors shown in-page as text, flasher reports the error, control and E-stop keep working; AI markdown rendered without server markup; upload only fills the OTA URL |
| s15_config_source_of_truth | no automatic config push; "Mặc Định" only fills; invalid values refused locally; manual send verified via CONFIG_DATA (match / mismatch / no answer); `loadcfg` needs 2 clicks |
| s16_status_from_telemetry | IGN/V1/V2 dots and sliders follow telemetry only; unexecuted toggle reported; toggle direction from telemetry |
| s17_xss_payloads | `<img onerror>`, `<script>`, attribute breakers, `<iframe srcdoc>` in SSID list, console lines, ERR/EV/EV:BOOT/CONFIG_DATA/WEB_DATA fields, server firmware version, `/api/version`, AI markdown and localStorage: no script runs, no markup/handler element created, no command written (clicking a hostile SSID only fills the field), AI markdown keeps only formatting tags without attributes, AI payload excludes WiFi scan lines; zero CSP violations under the task CSP |
| s18_console_bounded | 20,000 lines: DOM stays at 2000, append time flat, text only, auto-scroll to the newest line (and not forced when off), copy (clipboard) and download return the 20,000-line history with a "dropped" note, clear empties both; 10,000-line ECU flood: both consoles bounded, E-stop written < 250 ms |
| s19_flasher | real esptool-js 0.4.3 from `vendor/` (ES module, task CSP) against the fake ESP32: happy path reuses the open port (no 2nd picker), writes app @0x10000 (MD5 = image) + boot_app0 @0xE000 (byte-identical to core 3.3.11), MD5 verified by the stub, ECU reset into the app, telemetry reconnected at 115200, new BUILD confirmed, E-stop works; invalid images (magic, size, chip id, app descriptor, merged image, server image) refused before the port is touched; refusal while LIVE=1 / outputs on / PURGE / stale telemetry / demo, and at "XÁC NHẬN" if the engine started meanwhile; bad MD5, stalled stub, wrong chip -> error, never a success line, ECU reset, port reopened; silent board and chatty board without auto-reset -> clear "no bootloader" error within ~50 s; cancel while connecting stops in < 1 s and closes the port; cancel during the write refused; 2-click erase with an honest "no firmware now" message; `file://` -> clear refusal |
| s20_admin_token | missing token -> in-page password modal (no `prompt()`), cancel -> nothing sent, short token refused, valid token sent as `Authorization: Bearer`, kept only in sessionStorage (not localStorage / URL / logs), reused by AI analysis, "Quên token"; Escape cancels; wrong token -> 401 -> dropped and asked again -> retried once; 503 `admin_token_not_configured` -> "chủ máy chủ phải đặt ADMIN_TOKEN" for upload and AI; invalid image refused before any request; E-stop clickable over the modal |
| s21_csp_offline | task CSP byte-identical to the repo `server.js`; with exactly that CSP and all non-local requests blocked: Chart.js + blob: worker run, connect / commands / E-stop / modals / AI / upload / esptool module / log download / clipboard / demo work, zero CSP violations, zero console/page errors, no request to another host attempted |
| s22_ota_pending | OTA PENDING dialog shown while stopped, not re-opened after Hủy until the OTA state changes, never shown over the controls while LIVE=1 (one toast, nothing sent automatically) |
| s23_flasher_guards | USB link lost while the ECU reported LIVE=1 -> flash and erase refused until reconnected (port untouched), available again after a reconnect with the engine stopped (the first Connect click only warns: the last state seen was LIVE=1); oversized file (app image + 2 MB, > 1,310,720 B) refused by the flasher and by the upload before it is read (no port / server access); AI payload contains no SSID / OTA URL / `set ota host` line but still the error events |
| s24_assistant | Smart Assistant. Pure decision function (no DOM, no commands) checked directly: hot start, EGT invalid (danger with fuel/IGN), RPM invalid for 4 reasons (SIG LOST/NONE, AMBIG, UNTRUSTED/TONE, missing) x 7 phases never gives "open fuel / keep IGN", valid data gives advice, TRIP, LIVE=0, purge, near EGT_MAX / PEGT projection / RPM limit, assumed low limits before CONFIG_DATA, no light-off within 10 s, purge needed after a wet start, flame loss detected <= 2 s with "do NOT relight", alternating inputs -> 0 changes, noisy inputs <= 20 changes/min, danger shown immediately, 40,000-step random fuzz with 0 violations; wired card: standby, hot start from telemetry, hostile EGT fault text stays text, CONFIG limits, no command ever sent, NO_DATA on silence and recovery, no `innerHTML`/`sendCmd` inside the assistant code, no page errors |
| s25_rpm_trust_events | RNOISE=UNTRUSTED (and TONE): number shown marked "?" with the exact explanation, not plotted, not trusted by the assistant; AMBIG: "---" + exact text (also with SIG=OK); EV:W08 -> one warning toast per 30 s, every line logged, non-blocking; EV:TRIP2 -> exactly one console line "Thêm lỗi <code> trong lúc đã ngắt", trip banner unchanged; hostile TRIP2 code stays text |
| s26_csv_export | whole-session CSV: header with SIG/TRIP/LINK/PURGE/LIVE/RQ, RPM/FRPM empty (never 0) when the RPM is not valid, events column (USB/REFUSED/ERR/EV), formula-like ECU strings neutralised; ring bounded at 43,200 rows (6 h @ 2 Hz) with a "dropped" count; 43,200-row export with the CPU throttled 4x: no long task >= 200 ms, heartbeat gaps < 1 s, Space during the export -> estop written in < 50 ms, second click refused while busy; demo-only data -> `DEMO_*.csv`, no port touched |
| s27_demo_walkthrough | demo against the v2 contract without any serial port: boot event, standby advice, NO_ROTATION, starter -> valid RPM + advice, ENGINE_LIVE / RANGE / ArduinoOTA DISABLED / OTA_ERR texts, CONFIG limits used by the assistant, E02 trip (banner, trip advice, TRIP_LATCHED, ACK after stop), `DEMO_` CSV with the trip, stop resets state |
| s28_wifi_ota_modal | Wi-Fi / OTA modal: opening sends only `getcfg`; "Kiểm Tra Bản Mới" sends only `ota check`, or `set ota url <url>` then `ota check` when the URL was edited; invalid / > 191-char URL -> nothing sent; pending -> `ota confirm` (first click only warns while the hot-engine warning is shown); ENGINE_HOT / EGT_INVALID / RANGE (URL too long) / DISABLED (ArduinoOTA) explained; URL change while pending warns and EV:OTA_CANCELED is explained; ArduinoOTA buttons send only `set ota on|off`; OTA_ERR REDIRECT (exact text) / HTTP_404 / NOT_FIRMWARE; live lock; texts mention 30 s / 100 °C / 191 chars and no "Core 0" |
| s29_vendor_deeplink | page opened at `/a/b/c` with the SPA fallback: Chart.js and esptool-js fall back to `/vendor/` on the same server, chart and flasher usable, `/api/version` absolute; only the 404s of the relative attempt in the console, no external request; at `/` no console error at all |
| s30_reconnect_signals | modem lines on connect / disconnect / reconnect / banner reconnect after USB loss: never the reset state DTR=0/RTS=1, the ECU is never reset, one member per call (RTS then DTR), first call >= ~200 ms after open, `getcfg`/`hb` only after the sequence, E-STOP written during the settle time; board that resets on open: last state kept across USB loss (sessionStorage, 15 min), reconnect after a running / purging state needs a 2nd click with the reason, `EV:BOOT|RST=POWERON` after a purge at 600 °C -> red banner with "trước khi reset: E02", cooling button, console + session log; boot classification (cold, unplugged thermocouple, first EGT 150 °C, hot POWERON, EGT invalid after running, PANIC); kept state after a reload (2 clicks) and expiry (1 click) |
| s31_busy_hot_engine | fake ECU with the firmware's serial gate (RX_EXEC_RESERVE 1536): boot + `getcfg`, threshold send, SD save, both sliders at the maximum rate -> no BUSY, TX ring < 1000 bytes; a raw burst (`help`, `showcfg`, `help`, `getcfg`, `starter 1100`) -> `ERR:REFUSED|BUSY|getcfg` + `EV:RX_BUSY|DROPPED=2` texts (toast + console), STOP executed while busy, OTA_BUSY text; hot engine without purge after ALL-OFF / "Tắt Bơm" / COOL_TIMEOUT / EGT invalid after running -> persistent warning with the cooling button (nothing sent automatically), header buttons not covered, gone with PURGE=1 or EGT < 80 °C, never for a cold or never-run engine; USB flash / OTA confirm / SD config import need a 2nd click while hot |
| s32_control_paths | link chip / help line / disconnect warning promise "E04" only with fresh PROTO=2 + LINK=ARMED; transient IDLE ignored, lasting IDLE / OFF -> bad chip; LINK=OFF and CONFIG_DATA `LINK_TO=0` (also after "Tải Config SD") -> banner; one PROTO-less frame ignored, PROTO-less >= 3 s -> notice, `hb` never stopped; ALL-OFF, Space at 1.5 s -> alloff, at 2.5 s -> estop + purge; F5 / Alt+Left / Ctrl+R / mouse back while LIVE=1 cancelled without dialog, hb continues, Space still stops, LIVE=0 not cancelled; Space in a read-only field = estop, text fields keep Space; touch tap / 2.5 s hold on E-STOP -> one estop at touch start, ALL-OFF tap -> one alloff, a scroll that starts elsewhere -> no stop (390x844 and 1366x768); silent telemetry banner text + "Ngắt rồi kết nối lại" (2 clicks) + hb continues; dual-sync key: start sequence raises only the starter, success toast only without refusal; ACK during PURGE explained; EV:W07 toast rate + chip; E06 with RNOISE=AMBIG -> noise hint in banner / toast / assistant; NO_ROTATION assistant rule. `S32_ONLY=1,3` runs selected parts |
| s33_ota_wifi_texts | every `EV:OTA_ERR` token explained (NO_MD5, CHANGED, NETWORK, TOO_BIG, NOT_FIRMWARE, FLASH, HTTP_<code>), unknown token shown as "Lỗi OTA: <TOKEN>"; `HTTP OTA: SUCCESS` line (MD5 / image checks only); pending dialog texts for `EV:OTA_NEW_VER` ("KHÁC bản đang chạy", never "mới"), `|UNVERIFIED` (may be OLDER) and PENDING without a seen check; `ota check` / `ota confirm` refused EGT_INVALID -> next click warns, the one after sends `... force`, ENGINE_HOT never `force`, nothing sent on its own; empty OTA URL -> hint box, "Dùng máy chủ này" sends `set ota url <this server>/firmware.bin` only on click; WIFISCAN `%XX` names decoded (PROTO=2) and sent byte-exact by `set wifi`, non-ASCII / `"` names not taken, old firmware raw; SSID / password with double spaces sent unchanged (CRC), password never in the console, non-ASCII refused; Wi-Fi chip CONNECTING / connect timeout / OFF texts |
| s34_lines_export | AI payload from the console lines the firmware prints (format strings read from `ECU_ManualV1.ino`): no SSID / password / OTA URL / host / IP, ERR:/EV: lines kept; texts for `EV:A03|EGT=ERR|EGT=<c>|START=<us>`, `SD=OFF|-`, `-> [BUTTON]`, `-> WARNING: engine may be hot`, `-> [RX DROPPED] <n>`, E03 `FAULT=UNCONFIRMED`, status `rxdrop=`, `RPM_DETAIL shape=PAIR`, RNOISE=AMBIG, help E-STOP table; CSV Events cell (trips first, `TOKEN×n`, refusals last, 64 entries / 512 events, `+N dropped`); partial CONFIG_DATA lines (old firmware's raw Wi-Fi names) never fill the editable fields, a complete line does; a file dropped on the live page does not navigate (file inputs still work); demo `RPM_FILTER=40`, demo E02 = sample over AND 2 of the last 3 |
| s35_adv_cmd | "Lệnh nâng cao" command line: disabled before connecting / stale telemetry / LIVE=1 (focus released, Space stops); Enter sends `set sdlog on`, `sdstatus`, `rpmdetail on` (CRC); `pump`/`valve1`/`valve2`/`ign`/`starter` (except `off`) and `coolstop` not sent; typed `estop` / `alloff` go through the STOP lane; a paste with a line break is one line; non-ASCII / > 120 chars not sent; Enter repeat ignored; Space types a space, Escape leaves the field; `set wifi` masked in the console |
| s36_storage_header | Chromium profile that blocks site data (localStorage throws): page loads, connects, toggles and Space work without errors; header chips never break inside a chip at 1366x768 / 1280x720, demo and connected (`SHOT_DIR=<dir>` saves screenshots) |
