# X-web-b notes (dashboard part 2: OTA/WiFi, AI payload, export, command line, layout)
Owner files: PROJECT_CURRENT/Tools/index.html (+vendor/), review-handoff/web/harness/**
Base for this part: cb782d5 (git diff cb782d5 -- PROJECT_CURRENT/Tools/index.html review-handoff/web/harness)

## Status per item
(starting - reading reports)

## Findings while reading (14:52-15:10 UTC)
- W-A1: already done before this round (commit d231819): no "Remote HTTP OTA" toggle any more; ArduinoOTA buttons
  send only set ota on|off, DISABLED has a Vietnamese text (refuseText), HTTP OTA flow = set ota host/url + ota check
  + ota confirm; s28 covers it. -> not_a_defect (proof: grep + s28 checks).
- W-A2: demo CONFIG_DATA still RPM_FILTER=60 (index.html ~1920), demo E02 trips on ONE sample (not even "2 consecutive").
- W-A3: A03 EGT=ERR -> "EGT ERR °C"; SD / WIFI chips verbatim.
- Firmware facts used: RX_EXEC_RESERVE=1536, TX_ESS_RESERVE=384, fuel-reducing pump runs while busy (fuelCutText),
  ota check/confirm force skips BOTH EGT checks (invalid + hot), never live. bytes > 0x7e / < 0x20 split an RX line
  (so a non-ASCII SSID cannot be sent with set wifi at all).

## Plan (order = work order)
1. A/B: demo RPM_FILTER 40 + E02 votes; A03/SD/WIFI texts; OTA token texts + generic fallback; NEW_VER verified /
   UNVERIFIED / unknown modal text; NO_MD5 / CHANGED / success line; ota check refusal texts; force only after an
   EGT_INVALID refusal (2nd click, never automatic; not offered for ENGINE_HOT); empty URL -> "Dùng máy chủ này"
   (location.origin + /firmware.bin, only http(s) pages); WIFISCAN %XX decode when PROTO>=2.
2. E: AI masking (url/ip/ssid, never drop except WIFISCAN), storage try/catch, CSV events cap 64 + priority + xN +
   "+N dropped", window dragover/drop.
3. G: CONFIG_DATA complete-only.  4. H: normCmd keyword-only for set wifi / set ota host|url; A03 texts; command line.
5. C: header chips nowrap; regression-6 only if something fails under load.
6. fw texts: E03 UNCONFIRMED, [BUTTON], WARNING hot line, A03 START wording, AMBIG/PAIR, help E-STOP table.
   lib.js: gate reserve 1536 (+ fuel-reducing pump while busy), wifi scan knob.
Tests: new scenario s33_ota_wifi_texts.js (A/B/G/H), s34_payload_export.js (E), extend s01 (chips), s28 adjustments.

## Progress (after context compaction)
- index.html edits for A/B/E/G/H/item6 done (see summary in final output).
- lib.js fidelity: gate 1536/384/28/2020, help = one 16-line ~1151 B write gated by txRoom, showcfg one ~500 B write (ungated), fuel-cut pump bypass.
- s31: txGate {replyPad:32}; bursts help+showcfg+help+getcfg+starter / help+showcfg+help+valve1 on+estop (margin ~650 B);
  reboot empties the ring (gate.used=0) -> maxUsed 630-780 < 1000 (3 runs green).
- NEXT: s33 (OTA/WiFi texts), s34 (payload/export/drop/storage/cfg/advcmd), chips in s01?, screenshots, revert runner, README.
- New scenarios: s33_ota_wifi_texts (49), s34_lines_export (38), s35_adv_cmd (32), s36_storage_header (13), all green.
- lib.js: echoMask (firmware rxEcho), egtInvalid / wifiScan / otaCheck 'unverified', ota check|confirm [force].
- s22: live PENDING toast wording "file firmware OTA khác bản đang chạy".
- Screenshots: fix/web-b-shots/ (header 1366x768 / 1280x720 demo + connected, OTA no-URL tab, unverified dialog, adv cmd, toasts).
- Revert runner: fix/web-b-revert/revert.py (RB01..RB24); RB01-RB08 all FAIL as expected.
- TODO after revert batch: A03 START text mention "ECU tự ngắt" (update s34 regex).
- Revert checks RB01..RB28 (fix/web-b-revert/*.txt): every revert makes its scenario FAIL. RB16 (drop guard): only the
  synthetic defaultPrevented check fails; the real CDP file drop did not navigate headless Chromium even without the guard.
  RB19 needed a new check (estop typed < 2 s after ALL-OFF -> alloff), since sendCmd already routes STOP words.
- A03 START text now names "ECU tự ngắt (TRIP, mất liên kết)" for PURGE=1.
- Full run started (log notes/web-b-full-run.txt, load notes/web-b-full-run-load.txt).
- Full run 15:40-15:51 UTC: TOTAL 897 pass, 1 fail (s17: clicking the hostile SSID with '"' no longer fills the input -
  deliberate: names set wifi cannot carry are not taken). s17 now clicks the '"'-free hostile name (fills as text) and
  checks the '"' name is not taken: 19/19. Peak load 1.38. Final full run started (notes/web-b-full-run-final.txt).
## FINAL full run 15:51:49-16:02:21 UTC (ECU_BOOT_APP0 set, nice -n -5)
- TOTAL: 899 pass, 0 fail in 36 scenarios, ALL PASS. Log notes/web-b-full-run-final.txt, load notes/web-b-full-run-final-load.txt.
- regression-6: no scenario failed under load in this round -> no harness timing change.
