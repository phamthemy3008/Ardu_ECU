# X-fw-main-b - main sketch part 2 (OTA / WiFi, SD logging, remaining items)
Owner files: PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino, tests/host/sim/**, tests/host/run.sh.
Work dir: SCR/fix/work-main-b/ (dev tree dev/tree = copy of sketch dir + tests/host; base/ino_0e6d234.ino).
Start state: repo = 0e6d234 for my files (no diff).

## Status log
- 15:45 UTC started; read order, curated-final-fw (A, C reg-5/M1, D M4, F proto-4/M1), A14, X-fw-main-a, reports.

## Plan / order
1. A: ota-wifi-1 (empty default URL + migration, NO_URL, NO_MD5 auto), M1 (auto-check gate + manual check gate),
   -2 (MD5 binding, CHANGED, URL change cancels), -3 (error tokens + shim stream error), -4 (http stall bound),
   -6 (percent-encoded one-write scan line), -7 (autoReconnect), -5 not fixed (doc).
2. D MISSED-4 OTA_BUSY (bench build).
3. Lead additions 4a (STOP rescue before first control byte), 4b (STOP floods pinned in ser_burst).
4. C reg-5 (SD re-mount / all names taken), reg MISSED-1 (interference scenario).
5. F MISSED-1 (refusal row rate limit, 4 reserved slots), proto-4 confirm.

## Progress
- ~16:00 Section A + D-M4 done in dev tree; sim default 106/106, bench 106/106. New scenarios: ota_update_unverified,
  ota_stall, wifi_connect, wifi_scan; extended ota_update, ota_auto_check, ota_refusals, ota_pending_window,
  ota_url_typo, ota_https_verified, ota_arduino_ota (bench), cmd_refusals, cmd_stale_rx, tel_cfg_repair, tel_help_cfg.
  All new/extended OTA/WiFi scenarios FAIL on 0e6d234 sketch (vbase/), e.g. stall: base 1530 s + FLASH token,
  fixed 105 s (http) / 30 s (https) + NETWORK.
  Worst case stall (fw-ota-wifi-4): plain http, server silent after headers: Updater retries 300x (readBytes waits
  OTA_STALL_MS=250 ms + delay 100 ms) = ~105 s; TLS ~30 s (read returns at once, 300 x 100 ms). Before: 300 x 5.1 s = 25.5 min.
  Shim: HTTPUpdate.h models setMD5sum/onStart/onProgress, Update.abort(), stream stall (plain uses the client's
  Stream timeout), forced Updater errors; WiFi.h scan list, setAutoReconnect; WiFiClient::setTimeout.
  Part-1 code paths touched: none of rxLine/STOP/E-STOP; refuseEnergise() got the OTA_BUSY check (bench build only).
- ~16:12 4a done: rxLine() runs a STOP before the FIRST control byte when the whole line and the text after the last
  control byte are no STOP (rxFirstLen recorded at the first control byte, copied to pre[24] before the whole-line
  dispatch). Part-1 code path touched: rxLine()/processSerialRx()/rxResetLine() (only these lines). cmd_rx_rescue +5
  cases: estop<01>status, pump off<01>garbage, estop #a1<01>x#b2 FAIL on 0e6d234; estop<01>alloff and
  estop<01>pump 1500<02>alloff are guards (pass on both, as required).
- ~16:13 4b: ser_burst + off x3000 / estop x1500 / alloff x1500 with write <= 3 ms, pass <= 5 ms; measured exactly the
  lead numbers (1.75/1.81, 2.01/2.44, 2.01/2.07 ms; RPM gap <= 2.44 ms). STOP path unchanged. Pinning test (passes
  on 0e6d234 too, by design).
- ~16:15 C reg-5: sdStartFile(slot) (separator + header when every name is used), sdBootBytes (bytes this boot wrote),
  sdRemount(): file exists and size >= sdBootBytes -> continue, else sdPickLogSlot(sdSlot) + header (inside the SD
  task, no NVS write there). tel_sd_swap (new) + tel_logidx "every slot used" changed; fail on 0e6d234.
  Shim SD.h: File::size().
- ~16:16 C reg-M1: rpm_tone_recorded replays ECU259 (rest) + ECU247 (fuel) raw-rate rows as a tone. Pinned: never
  trusted at rest, W08, NO_ROTATION refusal, E06 at log time 62756 ms (tone 190777 from 62730), ERR:E06 line format
  unchanged (RPM=190476|LIMIT=160000). The SD row did NOT carry the trust state -> E06 SD row only gets
  "|RNOISE=<name>" (tripEngine sdMore parameter); console line unchanged.
- ~16:18 F M1: sdLogRefusal() (4-entry table, first row per reason+keyword per second, "REPEAT=<n>" row flushed by
  updateSdTelemetry or by the next row of the key); sdLogPrio() for trip ERR/TRIP2, emergencyStop, allOff, ACK, EV:BOOT,
  BOOT SD_LOG_READY; other EVENT rows need > 4 free slots. tel_refuse_flood (n=10/40/80) + tel_sd_priority changed;
  both fail on 0e6d234. Note: with the part-1 RX gate only 6 of the paste's refusals execute now (rest BUSY), so the
  estop row is no longer lost even on 0e6d234 in this paste; the reserved slots are proven by tel_sd_priority.
  Part-1 helper refuse(): only its SD row path changed (sdLogRefusal).
- fw-proto-4: nothing changed; boot line "SD LOG: card not available. ECU continues without SD logging.", SD=OK/OFF/-,
  sdstatus hint "Logger not running: insert a card, then send 'set sdlog on' (engine stopped)." all present.
- Sim: default 109/109, bench 109/109.
- ~16:25 CI-toolchain compile (core 3.3.11, --warnings all, no warnings from the sketch):
  default 1,227,235 B (start 1,223,707: +3,528), bench (ArduinoOTA) 1,280,482 B (start 1,276,918: +3,564;
  budget 1,290,000 -> 9,518 B left). One -Wformat-truncation warning in the first build fixed (refusal key 64 B).
  Arduino prototype generator: a free function taking SdRefuseRow& broke the build -> member function flush().
- ~16:27 copied into the repo: ECU_ManualV1.ino, tests/host/sim/{README.md, harness.cpp, scenarios_cmd/ota/rpm/safety/
  serial/telemetry.inc, shim/HTTPClient.h, HTTPUpdate.h, SD.h, WiFi.h}. run.sh not changed. Full tests/host/run.sh started.

## Open issues (for other owners)
- Docs (SPEC A14 k): add the rule "else a STOP before the FIRST control byte runs (after-last wins, one STOP per line)".
- Docs: rollback not implemented (fw-ota-wifi-5): a bootable but broken image stays; recovery = USB flash.
- Dashboard: decode %XX in WIFISCAN SSIDs; EV:OTA_ERR|NO_MD5 / |CHANGED texts; 'ota check' may now be refused
  ENGINE_HOT / EGT_INVALID (offer 'ota check force'); "HTTP OTA: no OTA URL set" -> prompt for a URL.
- Log readers: /ECU999.CSV may contain '# ----' separator lines followed by a repeated header; E06 SD event text
  ends with |RNOISE=<name>; REFUSED ... REPEAT=<n> rows.
- 4b idea (not implemented): see final report.
- ~16:30 tests/host/run.sh on the repo working tree: egt PASS, rpm PASS, sim PASS (109/109 default, 109/109 bench),
  "Host tests: 3 suite(s) passed", rc=0, 83 s. DONE - status done; final report via StructuredOutput.
