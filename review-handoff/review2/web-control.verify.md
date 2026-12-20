# web-control - independent verification (final round)

Verifier work dir: SCR/fix/review2/work/web-control-verify/
(copy of the reviewer's lib.js/server.js + x*.js; lib.js patched only so that `HEADFUL=1` launches headed Chromium
(run under xvfb-run) and `NEWHEADLESS=1` the full Chromium; own scenarios v01..v04). Real
PROJECT_CURRENT/Tools/index.html (tree == HEAD, `git status` clean), Chromium 158.0.8127.36, Playwright 1.63.

## Verdicts

| id | verdict | severity (reviewer -> verified) | proof |
|---|---|---|---|
| web-control-1 | CONFIRMED | medium -> medium | x04 / x08 re-run: same 3 + 2 FAILs; code read |
| web-control-2 | CONFIRMED | medium -> low | x07 re-run: alloff@4,1518,3022,4526,6032,7537,9041, no estop, PURGE=0 |
| web-control-3 | PARTIAL | low -> low | x01 re-run: evaluate TIMEOUT, hb -102 ms then 5043 ms, fake E04 at 5046 ms; but it is the SPEC-mandated guard and never worse than no guard |
| web-control-4 | PARTIAL | low -> low | no drag/drop handler (grep); navigation NOT reproduced (v02/v02b, headless and headed) |

### web-control-1 - CONFIRMED, medium
Code (index.html): `link.protoV2` is set only in markProtoV2 (1538-1548) and cleared only in connectSerial (2203) and
disconnectSerial (2265). The old-firmware detection runs only while `!link.protoV2` (1521). heartbeat() gates on it
(1498). The chip in updateSafetyBar is class `ok` for any `tele.link` value (1615). The disconnect warning
(2229-2233) picks the "ECU sẽ tự DỪNG KHẨN CẤP (E04)" text from `link.protoV2` alone. The in-page help (951) also says
"Đóng tab, rút USB hay treo trình duyệt đều dẫn tới dừng" without condition.
Firmware: `linkStateName()` = OFF when `linkTimeoutMs == 0` (FW 257); `linktimeout=0` is accepted from ECUCFG.TXT
(FW 848) and from `set linktimeout 0` (FW 1960-1965); BASE firmware (cb77f87) has HTTP OTA, `estop`/`alloff`, no `hb`.
Re-run: x04 -> `{"protoV2":true,"oldFw":false,"banner":false,"hbAfter":10,"unknown":10,"chip":"ĐÃ KẾT NỐI · HB ?"}` and
the toast "ngắt kết nối thì ECU sẽ tự DỪNG KHẨN CẤP (E04)"; x08 -> `{"text":"ĐÃ KẾT NỐI · HB OFF","cls":"sb-chip ok"}`
and the same E04 promise.
Realism: case B (LINK=OFF by `set linktimeout 0` or an ECUCFG.TXT that carries it) is the plausible path; case A needs
an HTTP OTA to an older build during an open session (possible: the server file is whatever the admin uploaded).
LINK=IDLE with LIVE=1 is only transient (re-armed by the next hb within 0.5 s), not a real case.
Severity stays medium: an operator who trusts the page leaves a running engine (fuel + ignition) with no dashboard and
no automatic stop; the green "HB OFF" chip is the only continuous indication that the watchdog is off.
Fix guidance:
- Choose the disconnect text and the chip from the latest FRESH telemetry: promise E04 only if `tele.fresh &&
  tele.proto >= 2 && tele.link === 'ARMED'`; otherwise "ECU sẽ KHÔNG tự dừng khi mất kết nối — hãy DỪNG trước".
  Chip `bad` (or `warn`) when LIVE=1 and LINK != ARMED; persistent banner when CONFIG_DATA says LINK_TO=0.
- Old-firmware notice after an in-session reboot: raise it when telemetry has had no PROTO for >= 3 s (time-based,
  like OLD_FW_DETECT_MS), never on a single frame.
- HAZARD: do NOT stop the heartbeat on this basis. A single WEB_DATA frame that lost its PROTO field (bytes dropped by
  the OS driver / BufferOverrun) would otherwise stop hb on a v2 firmware -> false E04 on a running engine. hb sent to an
  old firmware is harmless ("Unknown command"), so the fix should change only UI state. If hb is ever gated again,
  require a ROM boot banner (`rst:0x`) followed by >= 3 s of PROTO-less telemetry.
- Test: x04 (downgrade), x08 (LINK=OFF), a v2 run with one corrupted WEB_DATA line without PROTO (hb must continue,
  no banner), transient LINK=IDLE after EV:BOOT (no flicker longer than ~1 s).

### web-control-2 - CONFIRMED, severity lowered to low
Code: stopEmergencyPurge 1449-1456 converts E-STOP into `issueStop('alloff')` when `now - txq.allOffAt < 2000`;
issueStop 1388 sets `txq.allOffAt = now` for every ALLOFF_LIKE command, including the converted one, so the window
slides. Re-run x07: 7 x alloff (4 ... 9041 ms), no estop, final PURGE=0, START=1000. Two presses are enough to show
the difference: ALL-OFF at 0 s, E-STOP at 1.5 s (converted, as designed), E-STOP at 3.0 s -> converted again although
it is 3 s after the operator's ALL-OFF (a fixed window would send estop).
Why low, not medium: fuel and ignition are off in every path; what is lost is the cooling purge, and only while the
presses keep coming less than 2 s apart (any pause >= 2 s gives estop); the toast says "gửi lại TẮT TOÀN BỘ (không
bật lại đề)". "Hot engine left without purge after ALL-OFF" is already an owner/lead item (curated-final-web D,
fw-boot-safety-2/-3: persistent hot-engine warning + cooling button), which also covers the end state of this case.
The 2 s conversion itself is a deliberate W1 design (notes/W1.md DEVIATION 3: an E-STOP right after ALL-OFF must not
restart the starter against the operator's ALL-OFF).
Fix guidance: set `txq.allOffAt` only for an explicit ALL-OFF (button, Shift+Space, typed alias), not for the converted
E-STOP (e.g. pass a flag to issueStop). Do not remove the conversion without the owner decision (question g).
Test: s04 "Space < 2 s after ALL-OFF re-sends alloff" must still pass; new case ALL-OFF, Space at 1.5 s (alloff),
Space at 2.5 s (estop, purge starts on a hot engine).

### web-control-3 - PARTIAL, low
Reproduced (x01): with the native "Leave site?" dialog open 5 s the page main thread is blocked (page.evaluate
TIMEOUT), hb at -1102/-602/-102 ms then 5043 ms (dismissal); the in-page fake ECU tripped E04 at 5046 ms (it runs on
the same blocked thread, a real ECU trips ~3 s after the last hb). This is correct as a description.
But the framing as a defect is only partly right: the guard is REQUIRED by SPEC W1 ("beforeunload guard while connected
and live"), and it is never worse than no guard - every outcome (Stay after > ~2.5 s, Leave, a reflex Space/Enter on
the dialog's default button) ends in the ECU's own E04 = estop WITH purge within linkTimeout of the last hb, exactly
what an unguarded unload does; "Stay" within ~2.5 s avoids an unwanted stop. The residual risk is the window of up to
linkTimeout (3 s default, 10 s max) in which the page has no E-stop, and the combination with web-control-1 (LINK not
armed -> no E04 at all, engine keeps running after "Leave").
Fix guidance (hardening): while LIVE=1 intercept the common accidental navigations without a dialog: keydown
preventDefault for F5, Ctrl/Cmd+R, Ctrl+Shift+R, Alt+Left/Right, BrowserBack/Forward keys, and mouseup/auxclick
preventDefault for mouse buttons 3/4, plus a toast; keep the native guard as last resort (tab close cannot be
intercepted). Hazards to test: the interception must never run before / block the Space E-stop handler, must be
inactive when LIVE=0 (normal reload), and must not swallow Ctrl+R typed in a text field more than necessary.

### web-control-4 - PARTIAL, low
Confirmed: no dragover/drop listener anywhere in index.html (grep `drag|drop` -> none), no <form>; vendor/ has no
alert/confirm/prompt/navigation either.
Not reproduced: v02 / v02b drive a real browser-level drag with CDP `Input.dispatchDragEvent` (files=[log.txt/log.csv],
masks 1/7/0xFFFF, and a text/uri-list item) in headless Chromium 158 and in headed Chromium under Xvfb: the page
receives dragenter/dragover (types=Files, defaultPrevented=false), no 'drop' event and NO navigation in any case.
So the claim rests on known desktop-Chrome behaviour only; it also applies only to file types Chrome renders (txt,
images, pdf, html) - a dropped .bin/.ino is downloaded, not opened - and while the engine may be live the beforeunload
guard intercepts the navigation (web-control-3). Low hardening item.
Fix guidance: as proposed (window 'dragover' and 'drop' preventDefault unless the target is an <input type=file>).
Hazard/test: dropping a .bin onto #fwFileInput / #binFileInput must still select the file; check on real Chrome.

## Missed by the reviewer (own experiments)

MW-1 (low) - a focused READONLY text field swallows the Space E-stop.
isTextEntry (2768-2774) returns true for any <input type=text> incl. readonly; the only readonly field is
#fwOffsetInput (644) in the firmware modal, which can be opened while LIVE=1 (openFirmwareModal 4071 has no live
guard; only the flash buttons are locked). v01: click on the field, Space -> no estop (`{"act":"fwOffsetInput","s":[]}`).
Positive control in the same run: after the admin-token modal closes with Escape/Enter the focus falls back to BODY
(Chromium focus fix-up) and Space sends estop at 2-3 ms.
Fix: `if (el.readOnly || el.disabled) return false;` in isTextEntry. Test: Space on #fwOffsetInput -> estop; Space in
a normal text field still types.

MW-2 (low) - on a touch screen the sticky E-STOP fires on finger LIFT, not on touch-down.
bindStopButton (2166-2172) ignores `pointerdown` for pointerType 'touch' and relies on 'click'. v03 (CDP touch,
1366x768 and 390x844): hold 100/600/1200/2500 ms -> estop written 2-5 ms after the release (e.g. "estop@2548",
release at 2543), i.e. the stop is delayed by the whole hold time. Unverified but likely on real Chrome (Windows touch
laptops, Android): a press held past the long-press threshold turns into a context-menu gesture and suppresses the
click, so NO estop is sent at all (CDP touch in headless and headed Chromium did not reproduce the long-press).
Keyboard Space and mouse/pen are immediate.
Fix: also act on `pointerdown` for touch on the two stop buttons (they are not inside a scroll area; the bar is fixed)
or at least on `contextmenu`/`pointercancel` of the stop buttons; add `touch-action: none` and
`-webkit-touch-callout:none; user-select:none` to them. Hazard: a scroll gesture that starts on the bar would stop the
engine; the bar is position:fixed so that is unlikely, but test on a phone-size viewport that scrolling the page from
elsewhere never triggers it, and keep the 1 s de-dup so pointerdown + click send one stop.

MW-3 (low) - silent telemetry: the link-lost banner's "Kết nối lại" button does nothing, while hb keeps the ECU
watchdog fed.
v04: port open, ECU stops sending telemetry -> banner "MẤT KẾT NỐI VỚI ECU — không nhận được telemetry trong 2.6 s ...
🔌 Kết nối lại"; click -> requestPort not called, toast "Đang kết nối ECU rồi." (connectSerial 2193 returns because
`port && !link.fatal`); 4 hb in the next 2 s. The operator is told the connection is lost and offered a reconnect that
is refused; meanwhile the page keeps arming the link watchdog, so a dashboard that cannot see EGT/RPM never causes E04
(the ECU's own E02/E03/E06/E07 still run, so this is not an unprotected state).
Fix: when the banner is shown for silence with the port still open, make the button do disconnectSerial(true) +
connectSerial() (or label it "Ngắt rồi kết nối lại"), and say in the banner that heartbeat is still being sent.
Whether hb should stop after N s of silence while the last fresh LIVE was 1 is an owner decision; HAZARD: it turns a
display problem into an engine stop, so N must exceed every legitimate telemetry gap of the firmware (blocking
operations are refused while live, but measure) - never below ~5 s.

## Lead questions in this dimension
(b) Re-checked: the only page path that sends a starter command and a fuel command in the same tick is adjustDual
(2705-2726, keys `[` `]` and the dual buttons) = contract-6; the assistant never sends commands (only sendCmd callers
after 2830 are WiFi/OTA/config). The NO_ROTATION text (2424) says "đề chưa chạy ... Chạy đề trước", which contradicts
the slider in the ramp race; a second press works. Agree with the reviewer: nothing new beyond contract-6.
(c) Re-checked: connectSerial 2198-2200 calls a single `setSignals({dataTerminalReady:false, requestToSend:false})`
after every open (connect button, banner reconnect 2084, flasher reconnect) = regression-1 (curated). The reviewer's
note that connectSerial -> resetTelemetryState (2206) wipes the snapshot before the post-reset EV:BOOT is correct; the
lead decision for regression-1 (2) already requires a snapshot "taken BEFORE the disconnect/reset cleared it".

## Spot-checks that held (no finding)
- Every firmware refusal reason (8: DISABLED, EGT_INVALID, ENGINE_HOT, ENGINE_LIVE, ESTOP_HOLD, NO_ROTATION, RANGE,
  TRIP_LATCHED; grep `refuse("` in the firmware) has a text in REFUSE_TEXT.
- Stop confirmation formats match the firmware: `-> [RX OK]: estop` (crcOk, text before '#') / `-> [RX Received]:`
  (FW 477-478); BASE firmware prints the same echo and EV:A03/A04/A05, so old-firmware E-stops are confirmed.
- All serial writes go through rawWrite (only callers 1316/1361/1384/1413); programmatic slider/checkbox updates from
  telemetry do not fire input/change, so the page never sends a command on its own.
- Vendored chart.js / esptool-js contain no alert/confirm/prompt/navigation.
- Admin-token modal closed by keyboard: focus returns to BODY, Space E-stops (v01 positive control).
