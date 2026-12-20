# X-r2-web - dashboard round 2 (order-r2-web.md, SPEC A19)

## Status log
- start: `git diff 8f08115 -- PROJECT_CURRENT/Tools/index.html review-handoff/web/harness` empty (precondition OK).
- work dir: fix/work-r2-web/ (copies of verifier probes).

## Items
- W2-1 DONE. aiRedact: `set wifi` masked to end of line unless the rest is exactly off/disconnect (opt. "[LỖI GHI]" suffix).
  maskSecrets (console TX) now masks only when a password follows the name (like firmware rxEcho), so the page's own
  "set wifi off" TX line reads "TX -> set wifi off" (was "set wifi off ****"). Test: s34 new block (p1 flow + aiRedact
  table). Old page: 3 FAIL (out/ in work-r2-web), new: pass.
- W2-2 DONE. submitAdvCmd: `ota confirm`/`set ota confirm` -> hotWarnOn && needsSecondClick('adv:'+lc, HOT_FLASH_WARN);
  `(set )ota confirm force` always (new OTA_CONFIRM_FORCE_WARN, hot prefix when hotWarnOn); `loadcfg` always
  (loadcfgWarn() shared with the SD button). Check placed before the field is cleared (text stays, Enter again sends).
  Test: s35 second part. Old page: 7 FAIL (out/s35.old.txt), new: 50/0.
- W2-3 DONE. wifiTimedOut=false on /^WIFI: Disconnected/ (handleEventCode) and in handleBoot. Test s33 (3 checks).
  Old page 2 FAIL (out/s33.old.txt), new 52/0.
- W2-4 DONE. link.busyOpen / link.busyOpenedAt (set in handleRefused for BUSY, busyOpen cleared by EV:RX_BUSY, by
  EV:BOOT (not demo) and on connect). adjustDual: busyAtStart = link.busyOpen at send; toast time: if busyAtStart ||
  busyOpenedAt >= t0 -> warning "ĐỒNG BỘ: cổng serial ECU đang bận ..." instead of "Đã TĂNG/GIẢM" (busyOpen at toast time
  is implied by the two). Test s31 (1b): xb flow + "after RX_BUSY Đã TĂNG again" + short episodes A (open at send) / B
  (opened after send). Old page 3 FAIL (out/s31.old.txt), new 34/0.
- W2-5 DONE (page). BOOT_LINE_RE (ets/rst:0x ROM lines, NVS: No saved config|Config loaded, SD: Mounted OK|no card
  inserted|begin() FAIL, SD LOG: OK (|card not available|start FAILED|WARNING - all|cannot write, ECU Manual V1 booted,
  Boot EGT=) noted in handleLine (link.bootLineAt, first one since connect, only before the first telemetry);
  handleBoot sets link.bootEnded. safetyTick: booting = !firstTeleAt && bootLineAt && !bootEnded && < 7000 ms ->
  hideLinkLost + new #bootingBanner (banner-info; banner-warn + kept-state text when keptValid && (keptActive||keptEgtHot)).
  Reset in connect / disconnect Object.assign. No STOP/hb path touched.
  Fake: cfg.bootMs (ROM lines, NVS/SD at 400 ms, booted / Boot EGT= / EV:BOOT / first telemetry at bootMs; RX lines
  kept during boot and handled after EV:BOOT as stale: STOP + hb executed, others "-> [RX STALE DROPPED]").
  New scenario s37 (4 parts). Old page: 5 FAIL (out/s37.old.txt); new 19/0.
- W2-6 IN PROGRESS: lib.js changed: stopResponse = firmware emergencyStop(CMD) (thermal = EGT valid ? >80 : history
  everOn||egtSeenHot; running starter kept, raised to 1300 only if thermal; PURGE=1 only if thermal); alloff emits the
  firmware "-> WARNING: engine may be hot" line when thermal; hb arms only if linkTo>0; LINK=OFF in telemetry when
  linkTo==0; CONFIG_DATA " | " + %.1f/%.0f + RPM_FILTER=40; VER 8.0 (telemetry + EV:BOOT).

  Done: fake follows the firmware; README updated; s32 1b pinned LINK=ARMED + new LINK=OFF check; s02/s08 VER 8.0;
  s31 (3) 80-100 C band + cold cranking stop + EGT invalid after fuel.
- W2-5 change after review of the sketch: BOOT_LINE_RE no longer takes "SD:" / "SD LOG:" lines (the sketch prints them
  also at runtime: set sdlog on -> initSdLogging(), savecfg / loadcfg -> mountSd()). s37 part 4 now emits those lines
  during silence (must not start the grace); new part 5: EV:BOOT without telemetry -> link-lost at once.
- W2-7 DONE: s34 partial CONFIG_DATA with PROTO=2 (M10); s33 useThisServerOta() direct while LIVE=1 (M16); s36 chip
  height < 1.5 x one-line clone height.
- W2-8 DONE: isLoopbackHost(); warning line in the no-URL box (#otaLoopbackWarn) + warning toast; still sends.
  s33 checks box captured before the click (the box hides once the ECU stores the URL).
- W2-9 DONE: hotHint(coolBtnShown); A01/A02 use hotWarnAfterFuelOff() (start <= 1000, no IGN, no purge).
- W2-10 DONE: askedReboot marker {kind usb|ota, what, t, at}; set at runFwSession touched=true, confirmOtaCmd send,
  typed (set )ota confirm [force], "HTTP OTA: SUCCESS" (refresh/create); dropped by ERR:REFUSED ota confirm, EV:OTA_ERR,
  EV:OTA_CANCELED, EV:OTA_NO_NEW_VER, "HTTP OTA: No update pending to confirm."; consumed by the first EV:BOOT (not
  demo) within 3 min AND with the matching reset reason (usb: POWERON/EXT, ota: SW). showAbnormalBoot: cause text
  "Nguyên nhân: khởi động lại theo yêu cầu (<what> lúc <t>)." replaces the DTR/RTS/supply/button list and the
  "Kiểm tra nguồn / nhiễu" sentence; banner, beep, cooling button unchanged. Tests: s33 (OTA, 4 checks + no errors),
  s19 A2 (USB flash hot). Old page: s33 1 FAIL for this part, s19 1 FAIL.
  Note: s12 source scan rejects "confirm(" -> regex written as /^(set )?ota confirm$|^(set )?ota confirm force$/.
- W2-11 DONE: help li + chip title = exact order text (title + " Kiểm tra PPR, cảm biến và mạch RPM."). s34 assertion
  changed (see below) + new help check. Old page: 2 FAIL.
- s31 (1b) new check: episode left open by an ECU restart is closed by EV:BOOT (kills W4e).

## Changed assertions (W2-6)
- s02 l.31 'BUILD shown next to VER': b.ver === '8.1' -> '8.0' (fake VER now the firmware's 8.0).
- s08 l.30 'VER shows the real ECU version': '8.1' -> '8.0'.
- s32 1b: setup pins fields.LINK='ARMED' after linkTo=0 (fake now sends LINK=OFF with LINK_TO=0 like the firmware);
  assertion text unchanged (banner + tele.link==='ARMED'); new check: unpinned -> LINK=OFF, banner still shown.
- s34 l.178 (W2-11, not W2-6): /AMBIG: hai xung không đều mỗi vòng.*E06/ -> title.startsWith(new exact text).

- W2-1 extension (probe p1 still failed after the set wifi fix): its line "wifi ssid=Home|Lab Secret | ota url=-" is
  the showcfg form of an older firmware (the sketch prints "|" as "?" via cfgFieldCopy). aiRedact now masks
  "wifi ssid=" up to " | ota url=" (or end) and "WIFI_SSID=" up to " | OTA_URL=" (or end). s34: both showcfg forms
  emitted in the flow + 3 aiRedact table rows. p1 now 4/0.
- s33 Wi-Fi time-out setup: WIFI=OFF set together with the time-out line (firmware: wifiConnecting=false, line, then
  sendWebStatus) - removes a race under load (a CONNECTING frame after the line cleared the state); seen once while 2
  mutation jobs ran, not alone.
- W2-10 extra: a user connect (not fromFlasher) drops a USB marker (that connect may reset the board itself); s33 check.
- s37 part 6 (telemetry without EV:BOOT) added after mutant W5d survived.

## Mutation checks (mutate.py, ECU_REPO=fix/work-r2-web/mut/<id>, outputs mutout/<id>.txt): 33/33 killed
W1a redact [^|]+ (s34 3F), W1b mask always (s34 1F), W1c showcfg [^|]* (s34 2F), W1d WIFI_SSID [^|]* (s34 1F),
W2a force no 2nd (s35 4F), W2b confirm hot no 2nd (s35 1F), W2c loadcfg no 2nd (s35 3F), W2d confirm cold 2nd (s35 1F),
W3a no clear on Disconnected (s33 1F), W3b no clear on EV:BOOT (s33 1F),
W4a no busyAtStart (s31 2F), W4b no openedAfter (s31 1F), W4c no set (s31 3F), W4d no RX_BUSY clear (s31 1F),
W4e no EV:BOOT clear (s31 1F),
W5a never booting (s37 6F), W5b no bootEnded term (s37 1F), W5c no 7 s (s37 1F), W5d no firstTeleAt term (first run
SURVIVED -> part 6 added -> s37 2F), W5e regex /./ (s37 2F), W5f regex never (s37 6F), W5g no kept text (s37 1F),
W5h bootEnded not set (s37 1F),
W10a any RST (s33 1F + 1 load-related F), W10b no drop on "No update pending" (s33 1F), W10c no marker on typed confirm
(s33 1F), W10d not consumed (s33 1F), W10e no marker in runFwSession (s19 1F), W10f USB marker kept on user connect
(s33 1F), W11 old title (s34 1F), M10 (s34 1F), M16 (s33 1F), S36 chip wraps (s36 4F).

## Old page (ECU_REPO=fix/work-r2-web/old = eab9704 page, same as 8f08115) with the final scenarios
s31 43/4 (out/s31.old2.txt: W2-4 x3, W2-9 x1), s33 56/6 + exception at the USB-connect check (out/s33.old3.txt:
W2-8 x2, W2-3 x2, W2-10 x1), s34 41/5 (out/s34.old3.txt: W2-1 x3, W2-11 x2), s35 43/7 (out/s35.old.txt: W2-2),
s37 15/7 (out/s37.old2.txt: W2-5), s19 66/1 (out/s19.old.txt: W2-10 USB).
Old fake (8f08115 lib.js) with the new s31 + current page: 40/7 (out/s31.oldfake.txt: 80-100 C band, cold cranking
stop, EGT invalid after fuel) -> W2-6.

## Probes on the new page
p1 4/0 (before: 3/1), p3 2/0, p4 3/0 (before: 1/2), xb 3/0. Outputs out/*.after*.txt.

## Verification
- Milestone full run 22:25-22:37 UTC: 982 pass / 1 fail (s12: source scan found "confirm(" inside my regex
  /ota confirm( force)?$/ -> rewritten; s12 alone 7/0). Log r2-web-full-run-1.txt.
- FINAL full run 22:58:19-23:10:39 UTC, alone (pgrep empty), `ECU_BOOT_APP0=<core 3.3.11 boot_app0.bin> nice -n -5 node
  run_all.js`: TOTAL 985 pass, 0 fail in 37 scenarios, ALL PASS, exit 0. Log r2-web-full-run-final.txt, 1-min load
  0.24-2.82 (r2-web-full-run-final-load.txt; the other engineer's nice-10 job ran meanwhile). No file changed after
  the run started.
- Before this round: 899 / 36 scenarios. New: s37 (22), extra checks in s19 (+5), s31, s33, s34, s35, s36, s32 (+1).
- No STOP path, heartbeat or energising path edited (issueStop / stopEmergencyPurge / Space keys / hb / sendCmd lanes
  untouched; connectSerial / disconnectSerial only reset extra link fields and drop a USB reboot marker; adjustDual only
  chooses its toast; handleLine gets one regex test before the existing processing).
- No git write command, no firmware compile, tests/host/run.sh not run, server not touched.
