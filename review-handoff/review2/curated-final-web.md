# Final review - curated findings for the DASHBOARD owner group (lead decisions are binding)

Scope: `PROJECT_CURRENT/Tools/index.html` (+ `vendor/`), dashboard harness `fix/web/harness/`.
Source reports: `fix/review2/<dimension>.md` / `.verify.md`. Counterpart changes in the firmware are listed in
`fix/notes/X-fw.md` (behaviour_changes of the firmware fix-up) - implement the dashboard side of each.

## A. Carried over from the firmware stages (not from a review report)
- W-A1 `Remote HTTP OTA` toggle sends `set ota host` + `set ota on`; the default firmware build answers
  `ERR:REFUSED|DISABLED|set ota`. Remove/replace the toggle by the real flow (`set ota url`, `ota check`, `ota confirm`)
  and give DISABLED a Vietnamese text.
- W-A2 Demo/simulator: `RPM_FILTER=60` in the fake CONFIG_DATA -> 40 (firmware default); built-in simulator E02 rule
  "2 consecutive samples" -> "2 of the last 3" (display only).
- W-A3 `EV:A03|EGT=ERR` is rendered as "EGT ERR °C"; `SD=OFF` / `SD=-` and `WIFI=OFF` after the connect time-out are shown
  verbatim - give all four an operator text.

## B. From the WiFi/OTA review (firmware side decided in curated-final-fw.md section A)
- W-B1 (fw-ota-wifi-1) Modal/text for `EV:OTA_NEW_VER|UNVERIFIED`: say that the server did not send a checksum, the ECU
  cannot tell whether the file differs from / is newer than the running build and that it MAY BE AN OLDER BUILD; the
  verified case must say "different from the running build" (the ECU cannot know "newer"). New line `EV:OTA_ERR|NO_MD5`
  (automatic check, no window) needs a text. Empty OTA URL: offer an action "use this server" that sends
  `set ota url <location.origin>/<firmware path the server serves with x-MD5>` (never hard-code a host name).
- W-B2 (fw-ota-wifi-3) texts for the OTA error tokens. Token set fixed by the lead (after `EV:OTA_ERR|`): `NO_WIFI`,
  `NO_URL`, `BAD_URL`, `HTTP_<code>`, `REDIRECT`, `NOT_FIRMWARE`, `NO_SIZE`, `TOO_BIG`, `NETWORK`, `BAD_MD5`, `FLASH`,
  NEW `NO_MD5` ("server không gửi mã kiểm tra - không thể xác minh file") and `CHANGED` ("file trên server đã đổi so
  với lúc kiểm tra - bấm kiểm tra lại"). Every token gets a Vietnamese text; an UNKNOWN token is shown verbatim with
  a generic text ("Lỗi OTA: <token>") - never dropped silently.
- W-B3 (fw-ota-wifi-6) `wifi scan` results: SSIDs arrive percent-encoded (`%XX` for `%`, `|`, `,`, bytes < 0x20 or
  > 0x7e): decode in `parseWifiScanResult` for display and for the `set wifi` command; an old firmware sends raw names
  (decode only valid `%XX` sequences when PROTO >= 2 ... decide and test both).
- W-B4 (MISSED-1) `ota check` can now be refused hot / EGT invalid with the same reasons as `ota confirm`: texts.

## C. Regression review  (reports: regression.md, regression.verify.md)

### regression-1 (HIGH, CONFIRMED by code and driver trace, not bench-tested) - connect/reconnect can reset the ECU on Windows
`connectSerial` calls `setSignals({dataTerminalReady:false, requestToSend:false})` after open. On Windows the two lines
are changed one after the other (DTR first), so the lines pass through DTR=0/RTS=1 = the auto-reset state of the
NodeMCU board: the ECU reboots on connect/reconnect (engine shut down without purge, trip latch lost) and the page
shows it as a normal power-on.
LEAD DECISION: (1) keep the intention (both lines released while connected, so that CLOSING the port can never pulse
the reset) but release them in the safe order with TWO calls: first `setSignals({requestToSend:false})`, then
`setSignals({dataTerminalReady:false})`; never both in one call anywhere outside the flasher's deliberate reset pulse
(grep every setSignals). (2) An `EV:BOOT` that arrives while the page had a telemetry snapshot (taken BEFORE the
disconnect/reset cleared it) showing fuel, igniter or starter on, or EGT > 100 C, is ABNORMAL whatever its RST= says:
red banner + the cooling-purge button, logged in the session log. (3) Harness scenario: fake port records the order
of signal changes (assert the reset state DTR=0/RTS=1 never occurs on connect, reconnect, disconnect); scenario for
the abnormal-boot banner with RST=POWERON. (4) Bench check for the owner goes into the checklist (docs owner).

### regression-4 (low, CONFIRMED) - EV:W07 toasts and beeps every 5 s for the whole fuelled phase
LEAD DECISION: accept the verifier's guidance (page-side limit like W08: first W07 of a fuel phase, then at most once
per 30-60 s; every line still goes to the console/session log; a persistent "RPM chưa xác minh" chip while the
condition lasts). Firmware rate unchanged.

### regression MISSED-1 (medium) - E06 caused by RPM interference is shown as a plain over-speed
LEAD DECISION: when `ERR:E06` arrives while the last telemetry frame had `RNOISE` other than CLEAN or `SIG` other than
OK, the trip banner adds "tín hiệu RPM không đáng tin - có thể do nhiễu, kiểm tra mạch RPM" and shows the trip RPM next
to the RNOISE value; the assistant text for E06 mentions the same check. No command is sent, nothing is relaxed.

### regression MISSED-2 (low) - header "Serial Rx" chip wraps and is clipped at 1366x768 in demo mode
LEAD DECISION: accept (chips never break inside; the row wraps as whole chips); screenshots at 1366x768 and 1280x720,
demo and connected.

### regression-6 (low, CONFIRMED) - harness scenarios depend on wall-clock time
LEAD DECISION: only where it is cheap: scenarios that failed for you under load get count/order based assertions or
Playwright's fake clock; do not rewrite the harness.

## D. Boot / hard safety review  (reports: fw-boot-safety.md, fw-boot-safety.verify.md) - dashboard side

### fw-boot-safety-2 / -3 (medium, CONFIRMED) - a hot engine can be left without purge and the page says nothing
Paths: ALL-OFF button, Shift+Space, typed `stop` / `off` / `shutdown`, "Tắt Bơm" (`pump off`), E-STOP within 2 s
after ALL-OFF (the page sends `alloff`), the 3 s hold of the hardware button (EV:A05).
LEAD DECISION (firmware unchanged): whenever telemetry shows the engine NOT live, PURGE=0 and (EGT > 80 C or EGT
invalid after the engine was live in this session) the page shows a persistent hot-engine warning
("Máy còn nóng, chưa thổi nguội") with the existing cooling button (reuse the abnormal-boot cool button logic); it
disappears when a purge runs or EGT is valid and below 80 C. The toasts for EV:A05 / EV:A01 / EV:A02 mention it when
hot. The ALL-OFF help text says it does not purge. No command is sent automatically.
- New refusal reason from the firmware (bench build only): `OTA_BUSY` -> text.
- New firmware behaviour (fw-boot-safety-1 / fw-proto-1): while its serial output is busy the ECU does not execute
  non-STOP lines. The first such line is answered `ERR:REFUSED|BUSY|<cmd>`, and when the output has room again ONE line
  `EV:RX_BUSY|DROPPED=<n>` follows (exact strings: X-fw.md). Page side: text for the refusal reason BUSY ("ECU đang bận
  gửi dữ liệu - lệnh CHƯA được thực hiện, gửi lại"), a warning toast + console/session-log entry for EV:RX_BUSY ("ECU
  đã bỏ qua n lệnh do cổng serial bận - kiểm tra lại trạng thái rồi gửi lại"), and proof that the page's own command
  queue never triggers it (harness scenario with the fake ECU applying the firmware gate: boot + getcfg + help, the
  threshold send, savecfg, slider moves at the maximum rate -> no BUSY). STOP lines are never dropped by the ECU.
  A dropped line can be a fuel-REDUCING command or `ack`: after EV:RX_BUSY the page re-reads the state (it already
  gets telemetry) and must not show a pending command as done.

## E. Dashboard security / robustness review  (reports: web-sec.md, web-sec.verify.md)  - 5 findings, 1 missed

### web-sec-1 (HIGH, CONFIRMED) + web-sec MISSED (medium) - same defect as regression-1; additions to that decision
1. NOT Windows-only: current Chromium changes DTR and RTS one after the other (DTR first) on Linux and macOS as well.
   Word every text / comment / test as "all platforms"; the harness fake port models the split DTR-first order by
   default (not only for a 'win' profile).
2. After `port.open()` wait about 200 ms before the first `setSignals` call (a driver that resets the board during
   open must have finished its boot-mode sampling before the page pulls IO0 low for a moment through DTR=1/RTS=0),
   then `setSignals({requestToSend:false})`, then `setSignals({dataTerminalReady:false})`. The heartbeat / getcfg
   start after that sequence exactly as today (check the link watchdog margin: nothing is armed before the first hb).
3. The last telemetry state (LIVE, PURGE, EGT + validity, TRIP, fuel / igniter / starter) is KEPT across link loss and
   disconnect (in memory; also in sessionStorage with a time stamp, inside try/catch, valid 15 min, so that a reload
   does not lose it). When that state is not "stopped and cold" (live, or purge running, or EGT > 100 C, or EGT
   invalid after the engine was live), the Connect button, the banner's reconnect button and the flasher's connect
   need a SECOND click within 5 s (same inline 2-click pattern as the disconnect warning, never a blocking dialog)
   with the text "Kết nối lại có thể KHỞI ĐỘNG LẠI ECU (mạch tự reset DTR/RTS của board): máy đang chạy sẽ tắt đột
   ngột / đang thổi nguội sẽ dừng. Lần cuối: <trạng thái>. Bấm lần nữa để kết nối." E-STOP stays one click / one key.
4. Abnormal-boot rule of regression-1 (2) uses this kept state. Scenario: purge running at 600 C -> link lost ->
   reconnect -> EV:BOOT|RST=POWERON -> red banner + cooling button + the lost TRIP shown as "trước khi reset: E0x".

### web-sec-2 (low, CONFIRMED) - the AI analysis payload contains the WiFi name, LAN address and OTA URL
LEAD DECISION: the verifier's variant (MASK, never drop a line, so that ERR:/EV: lines are never lost): URLs ->
`<url>`, IPv4 addresses -> `<ip>`, `WIFI: Connecting to '...'` -> `<ssid>`, `wifi ssid=...` -> `wifi ssid=<ssid>`,
percent-encoded scan lists stay dropped as today. Extend the harness scenario with the firmware's REAL lines (take
them from the firmware source / sim output, not from the fake ECU's own texts).

### web-sec-3 (low, CONFIRMED, pre-existing) - blocked site storage kills the whole page
LEAD DECISION: accept (every localStorage read / write in try/catch with the default value; grep for any other
unguarded storage access). Test with a real blocked profile as the verifier did: page loads, Connect works, Space
sends estop.

### web-sec-4 (low, PARTIAL) - CSV "Events" column keeps only the first 8 tokens per telemetry row
LEAD DECISION: accept the verifier's guidance: cap 64, ERR:E0x / EV:A0x / EV:TRIP2 / EV:BOOT / EV:RX_BUSY before
REFUSED tokens, identical tokens collapsed as `TOKEN×n`, `+N dropped` when the cap is hit. Export only.

### web-sec-5 (low, PARTIAL) = web-control-4 - a file dropped beside a file input makes the browser open it
LEAD DECISION: accept: window `dragover` and `drop` listeners that call preventDefault unless the target is one of
the file inputs. Check that choosing / dropping a file on the two inputs still works.

## F. Dashboard control-path review  (reports: web-control.md, web-control.verify.md)  - 4 findings, 3 missed

### web-control-1 (medium, CONFIRMED) - the page promises "ECU stops by itself on link loss" without looking at LINK=
LEAD DECISION: the verifier's guidance completely:
- the disconnect warning, the in-page help line and the chip colour come from the latest FRESH telemetry: promise the
  automatic stop (E04) only when `fresh && PROTO >= 2 && LINK === 'ARMED'`; otherwise "ECU sẽ KHÔNG tự dừng khi mất
  kết nối - hãy DỪNG trước khi ngắt";
- chip warn/bad when LIVE=1 and LINK is not ARMED (about 1 s debounce for the transient IDLE after boot / E04);
- persistent banner when CONFIG_DATA reports the link time-out as 0 (protection switched off), also right after
  "Tải Config SD" when the imported file switched it off;
- the old-firmware notice also when PROTO-less telemetry lasts >= 3 s in a session that had seen PROTO=2 (time based,
  never on one frame);
- HAZARD (binding): NEVER stop the heartbeat on this basis (one damaged frame would cause a false E04 on a running
  engine; hb sent to an old firmware is harmless).
Tests: the reviewers' x04 and x08, a v2 run with one PROTO-less damaged frame (hb continues, no banner), EV:BOOT
with the transient IDLE (no lasting warning).

### web-control-2 (low after verification, CONFIRMED) - E-STOP after ALL-OFF is converted to alloff and the window slides
LEAD DECISION: the verifier's variant: the 2 s window starts only at an EXPLICIT ALL-OFF (button, Shift+Space, typed
alias) - a converted E-STOP does not extend it. The conversion itself stays (an E-STOP reflex right after ALL-OFF
must not restart the starter). Tests: existing s04 case still passes; ALL-OFF, Space at 1.5 s -> alloff, Space at
2.5 s -> estop and the purge starts on a hot engine. The hot-engine warning of section D covers the rest.

### web-control-3 (low, PARTIAL) - the leave-page guard is a blocking dialog (heartbeat stops while it is open)
LEAD DECISION: accept the hardening: while LIVE=1 the usual accidental navigations are caught WITHOUT a dialog
(keydown preventDefault for F5, Ctrl/Cmd+R, Ctrl+Shift+R, Alt+Left / Alt+Right, BrowserBack / BrowserForward; mouse
buttons 3 / 4) with a toast "Máy đang chạy - không tải lại trang"; the native guard stays as the last resort (closing
the tab cannot be intercepted). The UI text about reload / close says "ECU tự dừng (E04)" only under the
web-control-1 condition. Tests: the Space E-stop handler still runs first; with LIVE=0 reload works normally; no
dialog and no hb gap for F5 / Alt+Left while live.

### web-control-4 -> web-sec-5 (drop handler).

### web-control MISSED-1 (low) - a focused read-only text field swallows the Space E-STOP
LEAD DECISION: accept (`isTextEntry` is false for readOnly / disabled elements). Test: Space with the firmware offset
field focused sends estop; Space in the WiFi name / admin token fields still types a space.

### web-control MISSED-2 (low) - on a touch screen the E-STOP fires on finger lift (a long hold delays or cancels it)
LEAD DECISION: accept for the two sticky stop buttons: act on `pointerdown` for touch as well (keep the 1 s de-dup so
pointerdown + click sends one stop), `touch-action:none`, `-webkit-touch-callout:none`, `user-select:none` on them,
and act on `contextmenu` / `pointercancel` of these buttons too. A stop started by a touch that began ON the button
is acceptable even when the finger then moves (fail-safe). Tests: tap -> exactly one estop at touch start; hold
2.5 s -> estop at touch start; a scroll that starts elsewhere never triggers a stop (phone-size viewport).

### web-control MISSED-3 (low) - telemetry silent with the port still open: "Kết nối lại" is refused, hb continues
LEAD DECISION: the heartbeat is NOT stopped on silence (owner decision would be needed; it turns a display problem
into an engine stop). Page side: when the banner is shown for silence while the port is open, its text says "Không
nhận được dữ liệu từ ECU - ECU có thể VẪN ĐANG CHẠY; nút DỪNG vẫn gửi lệnh; nếu không chắc hãy bấm nút dừng cứng" and
the button becomes "Ngắt rồi kết nối lại" (disconnect, then connect; the 2-click rule of web-sec-1 item 3 applies).

## G. Serial-protocol review, dashboard side  (fw-proto.verify.md, item fw-proto-2)
- CONFIG_DATA defence in depth: values are taken into the EDITABLE threshold fields (and the "ECU đã xác nhận" text)
  only from a CONFIG_DATA line that carries all mandatory keys incl. PROTO (a partial line is shown in the console
  only). The verifier's scenario (work/fw-proto-verify/web/v_ssid_inject.js) becomes a harness scenario and must
  fail to change `#cfgMaxRpm`. (The firmware no longer prints raw SSIDs - curated-final-fw.md section A.)


## H. Contract review, dashboard side  (reports: contract.md, contract.verify.md)

### contract-1 (medium, CONFIRMED) - a mid-run reset that reports RST=POWERON is shown as a normal boot
Same decision as regression-1 (2) / web-sec-1 item 4, with the verifier's precise rule: after `EV:BOOT` (whatever
RST= says) show the red banner and the cooling button when (a) the kept state from before the boot had LIVE=1 or
PURGE=1 (or fuel / igniter / starter on), OR (b) the first telemetry after the boot shows a VALID EGT above 100 C.
"EGT invalid" alone never raises it (a bench power-on with the thermocouple unplugged must stay quiet); invalid
counts only together with (a). Tests: cold boot, unplugged-thermocouple boot, hot POWERON reboot (the reviewers'
integration case i04: real firmware in the sim + the real page), PANIC reboot unchanged.

### contract-2 -> regression-1 / web-sec-1 (signal order). The verifier confirmed GPIO0 is not used by the firmware.

### contract-3 (medium, CONFIRMED) - after the 3 s button hold / ALL-OFF the page unlocks config and flashing on a hot engine
LEAD DECISION (firmware behaviour unchanged): (1) the hot-engine warning of section D appears on `EV:A05` as well
(it is telemetry driven) and its text names the cooling button; (2) while that warning is active, starting a USB
flash, an OTA confirm or "Tải Config SD" needs a second click with the reason ("Máy còn nóng - nạp firmware sẽ
khởi động lại ECU và không thể thổi nguội trong lúc nạp"). Never a hard lock (recovery flashing must stay possible).

### contract-5 (low, PARTIAL) - commands the firmware / assistant / documentation tell the operator to send have no path
`set sdlog on|off`, `sdstatus`, `esccal start`, `set ppr|rpmfilter|rpmedge|linktimeout`, `rpmdetail on|off`,
`ota confirm force`, `showcfg`, `status`: the page holds the serial port exclusively and has no command line.
LEAD DECISION: add ONE small "Lệnh nâng cao" command line in the configuration area (LOW priority - after every
safety item; if it cannot be finished and tested, leave it out completely and say so):
 - enabled only while the engine is NOT live (telemetry fresh and LIVE=0); disabled with a reason otherwise;
 - single line, ASCII only, at most 120 characters, sent through `sendCmd` (CRC, queue, echo) on Enter; no history
   replay, no multi-line paste (newlines are removed), key repeat ignored;
 - a STOP word typed there is routed to `issueStop`; energising commands (`pump`, `valve1`, `valve2`, `ign`,
   `starter`, `coolstop`) are NOT sent from there ("dùng các nút điều khiển") so that the page's own guards cannot be
   bypassed; `set wifi` stays masked in the console / session log / AI payload;
 - the firmware's refusals remain the authority (shown with the existing texts);
 - Space inside this field types a space (it is a text entry) - the sticky E-STOP button and Shift+Space / Escape
   behaviour must be stated next to the field; Escape leaves the field.
Tests: `set sdlog on`, `sdstatus`, `rpmdetail on`, a typed `estop`, a typed `pump 1200` (not sent), LIVE=1
(disabled), a paste with newlines.

### contract-6 (low, CONFIRMED) - dual-sync key: refused first press after an optimistic toast
LEAD DECISION: in `adjustDual`, direction + only: when the pump is still at 1000, the igniter is on and telemetry
START is at or below 1000, raise ONLY the starter and say why ("Bơm chưa tăng: đề chưa chạy - bấm lần nữa khi đề đã
quay"); the success toast is shown only after the sends were accepted (no refusal within the confirmation time).
Lowering (`[`) is never blocked and a pump that is already running is never blocked. NOT adopted: blocking on
"RPM not valid / trusted" (it would block the owner's start procedure while the RPM pickup is unreliable).
New text for NO_ROTATION: "chưa có bằng chứng trục quay (đề ≤ 1000 µs và RPM chưa hợp lệ / chưa đáng tin)". The
assistant gets a rule for NO_ROTATION. Tests: both keys at rest, during the start sequence and while running.

### contract-8 (low, PARTIAL) - ACK is locked during the purge without saying why
LEAD DECISION: keep the rule (no ACK while LIVE=1 - a hot engine must not be re-energised early); the disabled
button's tooltip and the `sendAck` toast say "đợi thổi làm mát xong (PURGE=1) rồi mới xác nhận lỗi" when PURGE=1.

### contract-9 (low, PARTIAL) - whitespace inside the WiFi password is collapsed before sending
LEAD DECISION: accept: only the keyword part of `set wifi` and `set ota host|url` is normalised; the arguments go out
unchanged (still ASCII-checked; CRC over the text actually sent). Test: password and quoted SSID with a double space.

### contract MISSED-1 -> web-sec-2 (AI payload masking). MISSED-4 -> W-A3 (`EV:A03|EGT=ERR` text: "EGT không hợp lệ -
thổi làm mát để an toàn"). MISSED-3: the firmware now raises a slow starter to the purge speed (X-fw.md) - the A03
toast shows the value from the line. MISSED-2: no page change (SD state texts are W-A3).

(End of the dashboard list.)
