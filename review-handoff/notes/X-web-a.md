# X-web-a notes (dashboard part 1: connection, stop paths, operator warnings)
Owner files: PROJECT_CURRENT/Tools/index.html, review-handoff/web/harness/**
Start 15:18 UTC; load avg 5.4 (machine loaded by another engineer).

## Status per item
(in progress)

## Plan (order = work order)
1. regression-1 / web-sec-1 / contract-1/2: connectSerial open -> port/writer usable at once (E-STOP not delayed) ->
   200 ms settle -> setSignals({requestToSend:false}) -> setSignals({dataTerminalReady:false}) -> readLoop (hb/getcfg after).
   Kept state (memory + sessionStorage 'ecuLastState', 15 min) from every real WEB_DATA; 2-click on Connect / banner
   reconnect / flasher connect when kept state not "stopped and cold"; abnormal boot rule (kept live/purge/outputs/EGT>100
   or first post-boot valid EGT>100) -> red banner + cool button + "trước khi reset: E0x".
   Harness lib: open() asserts DTR+RTS, setSignals with both keys = split DTR first (all platforms), line log
   window.__lines + reset-state detector; close drops lines; options ecuPersist/openReset.
2. D: hot-engine banner, A01/A02/A05 toasts, ALL-OFF help, OTA_BUSY/BUSY texts, EV:RX_BUSY, fake ECU TX gate scenario.
3. F: web-control-1/-2/-3, MISSED-1/-2/-3.  4. H: contract-3/-6/-8.  5. C: regression-4, regression MISSED-1.

## Done so far (15:35 UTC)
- Item 1 (regression-1/web-sec-1/contract-1/2): DONE. index.html connectSerial (writer usable at once, 200 ms settle,
  RTS then DTR, readLoop after), kept state (KEPT_KEY 'ecuLastState', noteKept/keptValid/keptNotCold/keptText),
  reconnectNeedsConfirm (Connect, banner reconnect, flasher via flashNeedsConfirm), handleBoot -> showAbnormalBoot /
  checkBootFirstTele. Harness lib.js: open asserts DTR+RTS, split DTR-first setSignals, __lines/__resetSeen/__sigTimes/
  __openAt, close drops lines, cfg.openReset / ecuPersist / atomicSignals, no telemetry between ROM boot and EV:BOOT.
  New s30_reconnect_signals.js (32 checks; before-fix run: 3 pass 13 fail + exception, saved notes/web-a-s30-before.txt).
  s02 expectation changed to the two-call order (lead decision).
- Item 2 (section D): hot banner (#hotBanner/#hotText/#hotCoolBtn, updateHotWarning, hotHint in A01/A02/A05), ALL-OFF
  title + help text, REFUSE_TEXT BUSY/OTA_BUSY, EV:RX_BUSY handler; fake ECU cfg.txGate model; s31_busy_hot_engine.js
  (27 checks). contract-3 2-click (flash/erase via flashNeedsConfirm, confirmOtaCmd, loadSdConfig reason) also done here.
- NO_ROTATION text changed (contract-6); s10/s27 expectations updated to the new text.

## Progress 15:35-16:15 UTC (load avg 8-10 the whole time)
- Sections F / H / C items implemented (see final report): link display (autoStopPromised, chip debounce,
  #linkOffBanner, LINK_TO=0 flag, time-based PROTO loss, hb never stopped), ALL-OFF window only on explicit ALL-OFF,
  nav-key guard without dialog, isTextEntry read-only, stop buttons act on pointerdown (pressFired; one stop per press),
  silent-telemetry banner text + "Ngắt rồi kết nối lại", dual-sync starter-only + delayed success toast, ACK purge
  text, W07 rate limit + #sbRpm chip, E06 noise hint, NO_ROTATION assistant rule.
- Extra fix found while testing (s27): a persistent banner covered the header buttons (Demo stop / Connect). Body
  padding now includes the banner stack height (--bstack-h, ResizeObserver). s31 checks the header is not covered.
- adjustDual: no success toast when the page's own valve guard reset the pump slider or the fuel hold dropped it.
- Harness: s10 POWERON case now waits for cold idle telemetry (purge ended) before the boot event (new rule makes a
  POWERON right after a purge abnormal). Fake ECU: linkTo=0 disables the link watchdog (like LINK_TO=0).
- New s32_control_paths.js (73 checks, S32_ONLY part selector). s01 BANNERS + hotBanner.
- Revert checks (scratch copies under fix/web-a-revert, runner revert.py, outputs *.txt): R1..R17 all FAIL as
  expected (signal order, 2-click reconnect, abnormal boot, hot warning, hot flash 2-click, autostop promise,
  linkOff banner, proto lost, E06 hint, RX_BUSY, ALL-OFF window, read-only Space, touch, nav guard, dual sync,
  ACK text, W07 rate, silent reconnect, banner space). Original page: s30 3/16 (+exception), s32 stops at part 1.
- Screenshots 1366x768 + 390x844: SCR/../shots/*.png; stop bar visible, on top and clickable in all 8 states.
- Remaining: full run with load < 2, final report.

## 16:20-16:47 UTC
- connectSerial settle now waits on the worker tick as well (sleepTicked): a hidden tab with 10 s timer clamping
  connected only after 10 s (s06 variant failed). Fixed; s06 35/35.
- s23 (reconnect after LIVE=1 needs 2 clicks) and s28 (OTA confirm while hot needs 2 clicks) updated to the decided
  behaviour, with an added check for the first click.
- Fake ECU: LINK_TO=0 disables the watchdog (was tripping E04 at once).
- Full run 16:32-16:41 (start load 1.50; the harness itself raised it to 3.5-4.9): 764 pass, 1 fail (s19 "telemetry
  restored": the fake now sends EV:BOOT before telemetry like setup()/loop(); the check sampled before the first
  frame). s19 waits up to 1 s for fresh telemetry / for the fake chip's 10 ms boot timer (race seen once at load 3.6).
  s19 alone: 62/62 at load 3.6.

## FINAL full run 16:54:24-17:03:38 UTC (554 s)
- `node run_all.js` (ECU_BOOT_APP0 set): TOTAL: 765 pass, 0 fail in 32 scenarios, ALL PASS.
- Load: 1.50 at start, 0.28-2.05 during (peak 2.05 one sample at 16:58:37 = the harness's own parallel s19 browsers),
  0.86 at the end. Log: notes/web-a-full-run-final.txt, load samples: notes/web-a-full-run-load.txt.
- Revert checks: fix/web-a-revert/*.txt (runner revert.py). Screenshots: SCR/../shots/*.png.
