# Verification of the web-sec review (dashboard security / robustness, lead question c)

Verifier work dir: `SCR/fix/review2/work/web-sec-verify/`
- `harness/`: copy of the reviewer's harness. `lib.js` takes `PW_CHANNEL` to pick a browser channel; `server.js` takes `TOOLS_DIR`. New experiment: `x01b_fixcheck.js`.
- `exp/v05_real_block.js`: storage blocked through a real Chromium content setting.
- `exp/v07_drop.js`: drag-and-drop test.
- `tools_fix/`: patched copy of `Tools/` used to test the lead's signal-order fix.
- `dl/`: Chromium sources, fetched from the public GitHub mirror (no project data sent).
  - `serial_io_handler_win.cc`, sha256 533ab16f...
  - `serial_io_handler_posix.cc`, sha256 ba393821...
  - `device_features.cc`.

Re-run by me:
- x01, x04, x05, x06 (all reproduce).
- s09, s17, s20, s21: 75/75 pass.
- Vendor hashes recomputed from freshly extracted tarballs: identical to the reviewer's.

## Verdicts

| id | verdict | severity | short reason |
|---|---|---|---|
| web-sec-1 | CONFIRMED (and wider than reported) | high | Chromium source confirms that DTR is changed first on Windows. The same split order is now the DEFAULT on Linux/macOS too. This is the same defect as the curated regression-1, which already has a LEAD DECISION. |
| web-sec-2 | CONFIRMED | low | Reproduced: SSID, LAN IP and OTA host/path reach the /api/analyze-logs body. |
| web-sec-3 | CONFIRMED (pre-existing in BASE) | low | Reproduced with a REAL Chromium "block cookies/site data" setting, not only with a stubbed getter. |
| web-sec-4 | PARTIAL | low | The 8-token cap is real. The example sequence cannot come from the real firmware: ESTOP_HOLD means fuel is off, and a trip while latched arrives as TRIP2. Realistic loss is limited to follow-up events. |
| web-sec-5 | PARTIAL | low | There is no drop handler (code). The navigation and dialog were not reproduced, also not by me (headless and new-headless). The file inputs take only `.bin`, which Chrome downloads and does not open. The consequence is fail-safe (E04 stop plus purge). |

### web-sec-1 - CONFIRMED, high (same defect as curated regression-1; scope correction)

**Code (read myself).**
- index.html:2199-2200 does `open()` and then ONE `setSignals({dataTerminalReady:false, requestToSend:false})`.
- It is reached from Connect (2175) and from the link-lost "Kết nối lại" button (2084). There is no confirmation.
- `resetTelemetryState()` (2177-2183, called at 2206) hides the trip banner.
- `ABNORMAL_RESET` (1233) excludes POWERON, so `handleBoot` (2458-2466) shows only the info toast.
- The firmware reports an EN reset as `POWERON` (ECU_ManualV1.ino:1634-1635) and does not purge at boot (2325-2347).

**Chromium source, now verified instead of "from memory".**
- `serial_io_handler_win.cc:244/267`: open() sets `DTR_CONTROL_ENABLE` and `RTS_CONTROL_ENABLE`, so both lines are asserted.
- `SetControlSignals` (396-407) calls `EscapeCommFunction(CLRDTR)` and only then `CLRRTS`.
- From DTR=1/RTS=1 this passes through DTR=0/RTS=1, which pulls EN low and resets the ECU.

**Correction: the reviewer says Linux/macOS are atomic. That is wrong for current Chromium.**
- `serial_io_handler_posix.cc:476-508`: under feature `kSerialSplitDtrAndRts`, DTR and RTS are set with SEPARATE ioctls, DTR first. The code comment says this is "the order defined by the Web Serial spec".
- `device_features.cc:251`: `BASE_FEATURE(kSerialSplitDtrAndRts, base::FEATURE_ENABLED_BY_DEFAULT)` for every non-Windows build.
- So on Linux the open is atomic (the tty layer raises both lines in one driver request). The page's own call then resets the ECU anyway.
- Result: with a current Chrome/Edge, every connect and reconnect from this page resets an auto-reset NodeMCU board on Windows, Linux and macOS.
- The x01 "linux-like" variant (no reset) therefore models an old Chromium. The report's answer to lead question (c) — "On Linux/macOS ... the ECU keeps running its E04 stop + purge" — is wrong for current browsers. The same "on Windows" restriction appears in regression-1.
- I did not determine in which Chrome release the feature first shipped.

**Experiment.** x01 re-run, output identical to the report:
- windows-like and owner-log-like: 1 reset. The ECU ends at `start=1000, purge=0, trip=NONE` with EGT 600.
- Page: no boot banner, no trip banner, chips "ĐẦU RA AN TOÀN", only the blue POWERON toast.
- Because current POSIX Chromium uses the same split order, the "windows-like" variant also describes current Linux/macOS.

**The lead's fix tested (x01b_fixcheck.js, patched copy `tools_fix/`).**
- Patch: `setSignals({requestToSend:false})`, then `setSignals({dataTerminalReady:false})`.
- windows-like / current-POSIX order: 0 resets. The ECU keeps E04 + PURGE=1, and the page shows the TRIP banner and the purge chip.
- owner-log-like (open itself resets): still 1 reset and the info toast only.
- So part (1) of the lead decision removes the reset the page causes on all platforms. Part (2) (abnormal-boot detection from a pre-disconnect snapshot) and the hardware recommendation are still needed for drivers that reset on open().

**Sub-claims.**
- (a) Flasher after a deliberate 2-click disconnect while live: true by code. flashBlockReason (4353-4361) returns '' when `!port`. However, the confirm modal says explicitly (4490) "Trang CHƯA kết nối ECU nên KHÔNG kiểm tra được động cơ đã dừng. Chỉ nạp khi chắc chắn động cơ đã dừng hẳn". This is a minor addition, not a separate defect.
- (b) Harness gap: true. The original lib.js:371-388 has open() without any modem-line effect, and setSignals applies both bits at once.

**Overlap with decisions already made.**
- Lead decisions regression-1 (1)-(4) already cover the fix.
- The fw-boot-safety-2/-3 decision (persistent "Máy còn nóng, chưa thổi nguội" warning when not live and EGT > 80) also covers the "stopped at 600 °C, chips say safe" display after the reboot, once implemented.
- Treat web-sec-1 as the same item as regression-1. Add the POSIX scope correction (MISSED-1).

**Fix guidance and hazards.**
1. Two calls, RTS first then DTR (lead decision 1). Recommended addition: wait about 200 ms after `open()` before the first call.
   - Reason: on a driver that resets the chip during open(), the short DTR=1/RTS=0 state (IO0 low) must not fall inside the strapping-sample window when EN rises. Otherwise the ECU boots into ROM download mode: outputs undriven, no telemetry.
   - Keeping DTR=RTS=1 for 200 ms is harmless (EN high, IO0 high).
   - Bench test on the owner's PC AND on Linux if he uses it: 20 connects / reconnects / disconnects with the real board. Watch the console for `rst:0x1` / `waiting for download`, and for a new ECUxxx.CSV.
2. Abnormal-boot detection (lead decision 2).
   - Take the snapshot BEFORE `resetTelemetryState()` / `disconnectSerial()` / `linkLost()` clear `tele`.
   - Age-limit it (for example 10 min), so that the next cold power-on hours later is not flagged.
   - Re-evaluate the cooling button from FRESH EGT, as updateBootCool already does.
   - A false "abnormal" banner is a nuisance only; it must never send a command.
3. Optional confirmation on reconnect when the last state was live or hot: only a 2nd-click toast, never a modal. It must not delay reconnecting by more than one click.
4. Harness (lead decision 3): record the ORDER of line changes, and model the split order for all platforms (not only "win").

### web-sec-2 - CONFIRMED, low

**Code.** `redact`/`keep` at index.html:3885-3887 handle only `WIFI=<ip>`, `WIFI_SSID=`, `OTA_URL=`, `WIFISCAN` and the page's own `set wifi` / `set ota host|url` lines.

**The firmware prints the same data in other formats** (ECU_ManualV1.ino):
- :658 `WIFI: Connecting to '%s'`
- :938 and :1029 `HTTP OTA: ... <url>`
- :1884 `wifi ssid=%s | ota url=%s`
- :2047 `CONNECTED | IP=`
- :2127 `HTTP OTA: Host URL set to -> <url>`
- :2444 IP

**Passwords do not leak.**
- The firmware masks the password in its echo (rxEcho 433-453).
- `keep()` drops every line that contains `set wifi`.

**Experiment.** x04 re-run: leaked `["MyHomeNet","192.168.1.77","owner-host.example","secret-path"]`.

**Severity.** Privacy only, low.

**Fix.**
- Mask rather than drop, so that no ERR:/EV: line is lost from the payload:
  - URLs: `/https?:\/\/\S+/g -> <url>`
  - IPv4 addresses -> `<ip>`
  - `/WIFI: Connecting to '.*?'/` -> `'<ssid>'`
  - `/wifi ssid=[^|]*/` -> `wifi ssid=<ssid>`
- Extend s23/x04 with the firmware's real lines.
- No hazard for engine control.

### web-sec-3 - CONFIRMED, low (pre-existing; BASE has the same top-level read at line 2402)

**Code.** index.html:3623-3624 read `localStorage` at top level without try/catch.

**Experiment, beyond the reviewer's stub (exp/v05_real_block.js).**
- Full Chromium (`channel:'chromium'`), profile pref `default_content_setting_values.cookies = 2`.
- `localStorage` throws SecurityError.
- Page errors: "SecurityError: Failed to read the 'localStorage' property ..." and "ReferenceError: Cannot access 'autoScrollSerial' before initialization". After that, the rest of the inline script does not exist (`isFlashingInProgess is not defined`).
- With the stub (x05): Connect does nothing, and neither hb nor estop is sent.
- Fail-safe (no control at all), but the operator gets no explanation.

**Fix.** Wrap reads and writes in try/catch with default true.

**Test.** v05 with a real blocked profile, plus Connect and Space -> `estop` sent.

### web-sec-4 - PARTIAL, low

**The mechanism is exactly as stated.**
- index.html:3757 has `if (tok && r.pendingEv.length < 8)`: first-come, no marker.
- x06 reproduces it. The exported cell holds 7 repeated `REFUSED:ESTOP_HOLD` tokens; the reviewer's "×7" is a paraphrase.

**The example sequence is not producible by the firmware.**
- `ESTOP_HOLD` refusals exist only during the 1.5 s after estop/alloff (ECU_ManualV1.ino:203-247, 1510). In that window fuel is off, so no new E06 can trip.
- A trip that arises while another one is latched is reported as `EV:TRIP2`, not as `ERR:E0x` (A11 g).
- Before a trip, fuel-on refusal bursts are unlikely: NO_ROTATION applies only to STARTING the pump or igniter.

**Realistic case.**
- A trip line (ERR:E0x, then EV:A03) comes first and is kept.
- Later EV:TRIP2 / EV:A06 / EV:W0x tokens can be dropped when the operator generates several TRIP_LATCHED refusals within one 500 ms telemetry period (slider drag).
- The TRIP column still holds the latched code, and the console download has every line.

**Fix.** Cap about 64, give ERR:E0x / EV:A0x / EV:TRIP2 / EV:BOOT priority over REFUSED, collapse duplicates as `TOKEN×n`, and append `+N dropped`. This only affects export, with no engine-side hazard.

### web-sec-5 - PARTIAL, low (unreproduced)

**Confirmed.** There is no `dragover`/`drop` listener (grep).

**Not reproduced.** My v07 (CDP `Input.dispatchDragEvent`, with .TXT and .CSV, in both chromium-headless-shell and full Chromium new headless):
- no drop event reached the document;
- no navigation and no dialog;
- largest hb gap 500 ms.

**Plausibility.** Desktop Chrome does open dropped displayable files (txt, image, pdf, html) in the tab, and the beforeunload guard (1594-1596) would then show the native dialog while live. However:
- the only file inputs are `.bin` (623, 893), and Chrome downloads a dropped .bin instead of navigating it;
- flashing is refused while LIVE, so there is little reason to drag files during a run;
- the consequence is the fail-safe E04 stop with purge.

**Fix.** Harmless: `window.addEventListener('dragover', e => e.preventDefault())` and a `drop` handler that calls preventDefault unless `e.target` is one of the two file inputs. Test: dropping onto the inputs must still work.

## MISSED

### MISSED-1 (medium) - answer to lead question (c) and regression-1 are wrong for Linux/macOS: the page resets the ECU on every platform with a current Chromium
- Evidence:
  - `serial_io_handler_posix.cc:476-508` (DTR and RTS in separate ioctls, DTR first, under `kSerialSplitDtrAndRts`);
  - `device_features.cc:251` (ENABLED_BY_DEFAULT for !IS_WIN);
  - Windows `serial_io_handler_win.cc:396-407`.
- The report states: "On Linux/macOS (TIOCMBIC with both bits in one ioctl) the page's call is atomic", "linux-like: 0 resets", and "On Linux/macOS with an atomic open the ECU keeps running its E04 stop + purge and the page shows TRIP E04 correctly". All three are wrong for current Chrome/Edge.
- Consequences:
  - Owner advice of the kind "use a Linux laptop to avoid the reboot" would be wrong.
  - The bench check planned "on the owner's Windows PC" is not sufficient.
  - A harness model limited to "winSignals" misses the POSIX case.
- The lead's fix (RTS first, then DTR, as two calls) works on all platforms (x01b: 0 resets in the split model).
- Fix:
  - word regression-1 as "all platforms";
  - harness: split order as the default model;
  - bench test on every OS the owner uses.

## Coverage of the reviewer's "no defect" claims (spot checks)
- **Sinks.** My grep finds `innerHTML` only at 3075/3086/3088 (static) and 3938 (`renderSimpleMarkdown`, which escapes the 5 characters first, 3965-3981). `sc.src` (2102) is static; `a.href` (3845) is a blob URL. There is no outerHTML / insertAdjacentHTML / document.write / eval / window.open / location assignment. showToast, logFwConsole and the consoles use textContent. s17 18/18. Agreed.
- **CSP / admin token.** s20 22/22 and s21 12/12. apiFetch uses `redirect:'manual'` and never navigates (4078-4097). The token lives only in sessionStorage (4101-4103). The page's 16-character / no-whitespace rule matches server.js:25-28. Agreed.
- **Vendor.**
  - chart.umd.min.js 3f288f4f..., LICENSE.md 41a84aa2...;
  - esptool bundle.js 9a7ba7bc..., LICENSE 1c25f292...;
  - tarballs 24bdaa65... / 0875fc57...
  All identical to vendor/README.md. No http(s) URL is left except the placeholder. Agreed.
- **Flasher.**
  - esptool-js 0.4.3 `writeFlash` throws `MD5 of file does not match data in flash!` when `calculateMD5Hash` is given (lib/esploader.js:1113, 1194-1198). The page passes it (4582) and sets `ok` only after it resolves (4584). The success toast depends on `ok` (4620).
  - flashBlockReason is re-checked before the port is taken (4537).
  - Agreed.
- **Assistant.** runAssistant/decision block: no sendCmd / issueStop / writer use (awk over 3120-3430). Agreed. I did not re-run the replays.
