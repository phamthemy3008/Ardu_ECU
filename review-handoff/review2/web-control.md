# web-control review (final round) - dashboard control path (SPEC 3 W1 + A1/A4/A7/A10)

Work dir: SCR/fix/review2/work/web-control/ (copy of fix/web/harness + own scenarios x*.js)

## Planned checks
1. Code read of the control block of PROJECT_CURRENT/Tools/index.html (write path, issueStop/retry/confirm, Space/keys,
   ticker/heartbeat, connect/disconnect/linkLost/readLoop, handleLine/handleBoot/handleRefused/parseEcuStatus, live lock,
   beforeunload, safety bar) against SPEC W1 + A1/A4/A7/A10.
2. Own harness scenarios (copies of lib.js/server.js, real index.html):
   x01 beforeunload guard: does the guard's native dialog stop the heartbeat (main thread) -> E04 on a running engine?
   x02 E-stop latency under RX load: 20k-line console + ECU output at the 115200-baud line rate + slider burst,
       CPU throttled 4x/6x; keydown -> writer.write(estop) and -> confirmation processed.
   x03 stalled writer (sink never resolves) and single write failure: E-stop alarm timing, heartbeat, E04, what the
       operator sees, reconnect possible?
   x04 ECU reboot mid-session (EV:BOOT while a stop is pending / while LIVE=1), old firmware after a reboot.
   x05 Space/Shift+Space/auto-repeat on every focus target incl. select, file input, summary, link, disabled button,
       modal open, link-lost banner; Shift held from typing.
   x06 E-stop click on the sticky bar at small phone / landscape viewports.
   x07 state from telemetry: TRIP banner when telemetry goes stale, LINK chip states, SIG never plain 0.
3. grep: blocking dialogs, navigation, setSignals.
4. Lead questions in this dimension: (b) NO_ROTATION handling in the page; (c) setSignals on connect/reconnect.

Not repeated (already established in contract.md this round): contract-1 (POWERON reboot shown as normal boot),
contract-2 (setSignals order on Windows), contract-3 (button hold = alloff), contract-6 (dual-sync NO_ROTATION),
contract-8 (ACK disabled while purge keeps LIVE=1).

## Results
(filled below as the checks run)

### Experiments (all in work/web-control/, run with `node <file>`; lib.js = harness copy + e.timeStamp in __keys/__pointers + `ecu.stallWrites`)
| file | result | what it shows |
|---|---|---|
| x01_beforeunload.js | 2 pass / 2 FAIL | guard dialog shown while LIVE=1; page.evaluate during the dialog TIMEOUT (main thread blocked); hb times (ms rel. to dialog) -1123,-638,-139, then 5036 (= dismissal at 5 s); fake ECU tripped E04 as soon as it could run -> web-control-3 |
| x02_estop_rxload.js | PASS | 20k-line console + 200 lines/s (115200-baud ceiling) + slider burst, CPU x4: input-event timestamp -> writer.write(estop) 1.1..36.4 ms; CPU x6: 6.6..42.6 ms; all confirmed. Long tasks 50..110 ms (one 600 ms = the 20k fill itself). No finding. |
| x03_stalled_writer.js | 2 pass / 1 FAIL (display only) | sink never resolves: alarm after 2.0 s, hb starved -> ECU E04 at 2.76 s; safety bar keeps "ĐÃ KẾT NỐI · HB ARMED"; alarm text says "đã gửi estop 6 lần ... ECU không trả lời" although nothing left the PC (cosmetic; the alarm's instruction - hardware button - is right). Not reported as a finding. |
| x04_downgrade.js | 2 pass / 3 FAIL | v2 session, ECU reboots into old firmware (no PROTO): 10 hb + 10 "Unknown command" in 5 s, no old-FW banner, disconnect warning promises E04 -> web-control-1 |
| x05_space_targets.js | PASS | Space on <select> (firmware modal open), <summary>, OTA-pending modal button: exactly one estop, details not toggled, no file chooser |
| x06_viewports.js | PASS | E-STOP / ALL-OFF in view and hit-testable at 320x568, 360x640, 640x360, 1024x600 with all 5 banners + firmware modal + 10 toasts |
| x07_alloff_window.js | 0 pass / 2 FAIL | EGT 520 C, Shift+Space then 6 x Space 1.5 s apart -> alloff@5,1515,3019,4524,6027,7532,9038 ms, no estop, PURGE=0 -> web-control-2 |
| x08_link_off.js | 0 pass / 2 FAIL | LINK=OFF + LIVE=1: chip "ĐÃ KẾT NỐI · HB OFF" class ok (green); disconnect warning promises E04 -> web-control-1 |

grep (index.html): no alert/confirm/prompt/print/showModalDialog/location.* /window.open; the only blocking dialog is the
beforeunload guard (1594). No <form>; no dragover/drop handler (web-control-4).

## Findings

web-control-1 (medium, high confidence) - "Link protection active" is derived from "PROTO=2 was seen once in this
  session", never from the telemetry; the operator is told the ECU will stop itself when it will not.
  Code: markProtoV2 (1538-1548) only ever sets link.protoV2; it is cleared only by connect/disconnect (2203, 2265);
  the old-firmware detection runs only while !link.protoV2 (1521); heartbeat() gates on link.protoV2 (1498); the
  safety-bar chip is class 'ok' for every LINK value (1615); the 2-click disconnect warning (2229-2233) picks
  "ECU sẽ tự DỪNG KHẨN CẤP (E04)" from link.protoV2 alone.
  (a) In-session reboot into a pre-PROTO firmware (HTTP OTA keeps the USB port open across the reboot; an OTA to an
  older build is possible - curated W-B1 "MAY BE AN OLDER BUILD"): x04 -> 10 hb and 10 "Unknown command" replies in
  5 s, no old-firmware banner, chip "ĐÃ KẾT NỐI · HB ?", disconnect warning "ngắt kết nối thì ECU sẽ tự DỪNG KHẨN
  CẤP (E04)" while the old firmware has no link watchdog.
  (b) v2 firmware with linktimeout 0 (LINK=OFF; reachable from the page itself: "Tải Config SD" -> loadcfg imports
  `linktimeout=0` from ECUCFG.TXT, FW 848) or LINK=IDLE while LIVE=1: x08 -> green "HB OFF" chip and the same E04
  promise. An operator who believes the disconnect warning leaves a running engine without dashboard and without an
  automatic stop.
  Fix: in parseEcuStatus, a WEB_DATA frame without PROTO (or a ROM boot line `rst:0x..`) clears link.protoV2 and
  restarts the old-FW detection; colour the chip bad/warn when LIVE=1 and LINK != ARMED; choose the disconnect text
  from tele.link === 'ARMED' (else "ECU sẽ KHÔNG tự dừng").

web-control-2 (medium, high confidence) - After ALL-OFF, E-STOP is converted to alloff for 2 s, and every converted
  press re-arms the window, so repeated E-STOP presses never start the cooling purge of a hot engine.
  Code: stopEmergencyPurge 1449-1456 (`if (now - txq.allOffAt < 2000) issueStop('alloff')`), issueStop 1388
  (`if (ALLOFF_LIKE.has(cmd)) txq.allOffAt = now` - also for the converted re-send). x07: EGT 520 C, starter/pump/IGN
  on, Shift+Space (ALL-OFF, e.g. by accident with Shift held) then Space every 1.5 s: 7 x alloff over 9 s, no estop,
  final PURGE=0 START=1000. Fuel and ignition are off in both paths; the consequence is a hot engine left without the
  fail-closed purge although the operator pressed E-STOP six times (only the toast "(không bật lại đề)" hints at it).
  Fix: set allOffAt only for an explicit ALL-OFF (not for the converted E-STOP), or drop the conversion and always send
  estop (firmware purges fail-closed); on EV:A05 with EGT > 80/invalid show a danger banner with the cooling button.

web-control-3 (low, high confidence) - The beforeunload guard (1594-1596, SPEC W1) is a blocking native dialog: it
  freezes the main thread, so the heartbeat stops and the page's E-stop is dead while it is open. x01: dialog kept
  open 5 s -> page.evaluate timed out, last hb 139 ms before the dialog, next hb at 5036 ms (= dismissal); on real
  hardware the ECU trips E04 ~3 s after the last hb. An accidental F5 / Ctrl+R / Alt+Left / tab close during a run
  therefore ends in E04 unless "Stay" is clicked within ~2.5 s, and a reflex Space press lands on the dialog's focused
  button (not verifiable headless). Not worse than no guard (unload -> E04 too), but it contradicts "no blocking
  dialogs" and gives a false sense of protection; with linktimeout up to 10 s the page has no E-stop for that long.
  Fix: keep the native prompt only as last resort and intercept the common accidental keys non-blockingly while
  LIVE=1 (keydown preventDefault for F5, Ctrl/Cmd+R, Alt+Left/Right, BrowserBack) with a toast; say in the UI that a
  reload/close during a run stops the engine (E04).

web-control-4 (low, medium confidence - Chrome default behaviour, not reproducible with synthetic events) - No
  window-level dragover/drop handler: a file (CSV log, .txt, .ino, image) dropped anywhere except on a file input makes
  Chrome open it in this tab, i.e. navigate away from the dashboard (A10: the page must never navigate): with the engine
  live this raises the blocking guard dialog (web-control-3), otherwise the serial session is silently lost.
  Fix: `window.addEventListener('dragover'|'drop', e => { if (!(e.target instanceof HTMLInputElement && e.target.type === 'file')) e.preventDefault(); })`.

## Answers to the lead questions in this dimension
(b) NO_ROTATION after a ramped starter (accepted item 9). Computed from the firmware ramp formula (FW 306-314, 350-357, k=1.2,
    1.0 s): after `starter 1200` startUs passes 1000 after ~1.5 ms; after `starter 1010` (one dual-sync step) only after
    ~30 ms. The only dashboard path that sends starter and a fuel command inside that window is the dual-sync key
    ']' / adjustDual (2705-2726: starter then pump in the same tick) = contract-6 (refusal + success toast). Toggles,
    sliders and custom buttons are human-paced (>> 30 ms apart); the assistant only reads telemetry (START= is the
    ramped output, the same value the interlock reads) and never sends commands (s24), so its advice cannot hit the race.
    The text (REFUSE_TEXT.NO_ROTATION 2424) says "đề chưa chạy ... Chạy đề trước"; in the race case the starter was just
    accepted, so the text contradicts the slider, but a second press works. No retry logic in the page. Nothing new beyond contract-6.
(c) setSignals: connectSerial (2199-2200) calls `setSignals({dataTerminalReady:false, requestToSend:false})` once after
    every open (connect button, link-lost "Kết nối lại" 2084, flasher reconnect 4612); the link-lost button always goes
    through requestPort (chooser) - no getPorts() reuse. The flasher path deliberately pulses RTS (4408-4412) after the
    reconnect (only when not live). Running engine on reconnect: if the open/setSignals sequence resets the ECU
    (contract-2) the outputs drop with no purge and EV:BOOT RST=POWERON is shown as a normal boot (contract-1); if not,
    an armed link watchdog has already tripped E04 (with purge) when the reconnect took > linkTimeout, and the new
    session shows TRIP=E04 and sends only getcfg + hb. Note for the contract-1 fix: connectSerial ->
    resetTelemetryState (2206, 2177-2183) wipes tele.live/egt BEFORE the post-reset EV:BOOT arrives, so the proposed
    rule "last telemetry before the boot had LIVE=1" cannot catch exactly this reconnect case - keep the previous
    session's last LIVE/EGT/time across the reconnect, or decide on the first post-boot EGT.

## Coverage
Checked: write path (rawWrite/enqueue/drain/coalescing/generation), issueStop/retry/alarm/confirm parsing (echo,
EV:A03/A04/A05), fuel hold incl. throttled sliders and coalesced queue items, Space/Shift+Space/repeat on all focus
targets (s13 + x05), sticky bar at 6 viewports (s01 + x06), Worker ticker + fallback, heartbeat gating, connect /
disconnect / linkLost / write error / read-loop classification (code vs Chromium error names), EV:BOOT, ERR:REFUSED
texts vs every firmware refusal reason (all 8 covered), TRIP/LINK/PURGE/LIVE/SIG rendering, live lock list vs SPEC
ENGINE_LIVE list, beforeunload, grep for dialogs/navigation/forms/drop. Own scenarios x01-x08.
Not checked: real Chromium/Windows behaviour (DTR order, file drop, native dialog focus, close() with a stalled
write), the flasher internals (W2/web-sec), Smart-Assistant rules (W3), CSV/AI paths beyond their effect on the
main thread (W2/W3 measurements reused).
