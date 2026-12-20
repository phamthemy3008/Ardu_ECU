# Review round 2 - dimension fw-ota-wifi (WiFi + OTA)

Reviewer work dir: SCR/fix/review2/work/fw-ota-wifi/
Sources: FW = PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino (md5 01bbbff5e354ce7fd8ae146086e30155),
core = SCR/toolchain/arduino-data/packages/esp32/hardware/esp32/3.3.11 (+ tools/esp32-libs/3.3.11/sdkconfig).

## Planned checks
1. ELF/map of the default build: no ArduinoOTA / ESPmDNS / UDP listener; image size + free space (app slot 0x140000).
2. Bench build (ECU_ENABLE_ARDUINO_OTA=1): compiles with password; #error / static_assert without / with short one.
3. TLS: CA bundle really used (core ssl_client path), no setInsecure anywhere in the repo, hostname check.
4. Time-outs really applied in core 3.3.11 (connect 3 s, TLS 8 s, read 5 s) and the worst-case blocking time of
   `ota check` / `ota confirm` (DNS, Updater stall loop), plain http vs https.
5. Check classification: 304/204, 30x (never followed), text/*, x-MD5 equal/different/invalid/absent, size.
6. Confirm: live / EGT refusals, force, outputs, MD5 enforcement, check-to-confirm consistency (TOCTOU), success /
   failure paths, interrupted update, rollback behaviour (bootloader rollback config vs core initArduino).
7. Nothing network-blocking while engine live: every WiFi/OTA call site in loop()/handleCommand vs engineLive().
8. Task WDT interplay (LoopWdtPause, reconfigure), stale-RX discard after a blocking command.
9. WiFi: persistent(false) effect in core 3.3.11, quoted SSID parsing, password echo masking, connect time-out and
   lead question (f) (late STA_DISCONNECTED / GOT_IP after the time-out; what follows if the engine is live).
10. WiFi scan output (network-derived strings into the protocol stream).
11. Sim: run the OTA/WiFi scenarios of tests/host/sim (default + bench) and add experiment scenarios in a copy.

## Results
(see below, written as the checks ran)

### Checks that PASSED (no finding)
| # | check | evidence |
|---|---|---|
| 1 | ArduinoOTA / mDNS compiled out of the default build | ELF = SCR/fix/build/lead_f6/out (sketch md5s identical to the repo: .ino 01bbbff5, EgtGuard c6ea524f, RpmV2 ae9f0ff0). `nm -C` (work/fw-ota-wifi/nm.txt): 0 ArduinoOTA symbols, 0 mdns symbols, no NetworkUDP/WiFiUDP, no tcp_listen/lwip_listen (udp_new/udp_bind only from lwIP DHCP/DNS). Map: linked libs WiFi, Network, HTTPClient, NetworkClientSecure, HTTPUpdate, Update, FS, SD, Preferences, SPI - no ArduinoOTA/ESPmDNS. |
| 1b | image size | default: "Sketch uses 1219999 bytes", .bin 1,220,144 B -> 90,576 B free of the 1,310,720 B app slot (partitions.csv app0/app1 0x140000, same fqbn as CI). Bench build (SCR/fix/build/fw_ota, compiled 19:03 from the repo after the last .ino edit 18:59): 1,273,094 B -> 37,626 B free. CA bundle `_binary_x509_crt_bundle_start..end` linked (0x3f4184b4..0x3f42922b = 68,983 B). |
| 2 | bench variant password guards | g++ -fsyntax-only on the sim harness copy: no ECU_OTA_PASSWORD -> `#error` (ino:43); "" and "short12" -> static_assert (ino:1076); "12345678" -> OK. Bench sim scenarios ota_arduino_ota / ota_update / ota_block_wdt / tel_wifi_timeout PASS. |
| 3 | TLS verification | repo-wide grep: no setInsecure (only a comment ino:915). otaClient() ino:916-925 -> NetworkClientSecure::setCACertBundle (NetworkClientSecure.cpp:347-357: esp_crt_bundle_set + attach, `_use_ca_bundle=true`) -> start_ssl_client useRootCABundle branch (ssl_client.cpp:218-227) attaches esp_crt_bundle verify (mbedtls client default VERIFY_REQUIRED); hostname set (ssl_client.cpp:309). |
| 4 | time-outs applied (core 3.3.11) | connect: HTTPClient.cpp:1109 `_client->connect(host, port, _connectTimeout)` -> NetworkClientSecure.cpp:129-131 -> ssl_client.cpp:122-140 non-blocking connect + select(3 s). TLS: setHandshakeTimeout(8) = seconds*1000 (NetworkClientSecure.cpp:450-451), loop bounded in ssl_client.cpp:335. Read: HTTPClient.cpp:1115 setTimeout(5000) (Stream::_timeout -> SO_RCVTIMEO / header loop HTTPClient.cpp:1287); HTTPUpdate(5000) -> handleUpdate sets http.setTimeout. DNS has no own time-out (lwIP ~7 s per server, up to 3 servers). Worst case check ~40 s (DNS 21 + 3 + 8 + 3 + 5). |
| 5 | check classification | sim ota_check_answers / ota_https_verified PASS; code ino:965-1004 (304/204, 30x never followed, text/* rejected, x-MD5 strcasecmp, BAD_MD5, NO_SIZE, TOO_BIG). Update path: HTTPUpdate.cpp:198-201 (HTTP/1.0, own time-out, `_followRedirects` = DISABLE), 0xE9 magic peek (TLS peek waits up to the 5 s Stream time-out via timedRead, NetworkClientSecure.cpp:207-213). |
| 6 | live / hot / EGT refusals, force | ino:2064-2084: refuseLive on check and confirm (force never skips it), EGT_INVALID / ENGINE_HOT without force; set ota url/host refused live (ino:2115); auto check only `!engineLive()` (ino:2447-2451). Sim ota_refusals / ota_auto_check PASS. |
| 7 | nothing network-blocking while live | every WiFi/HTTP call site: connectWifi (setup + `set wifi`, refused live), `set wifi off` (refused live), `wifi scan` (refused live, async), check/confirm (refused live / gated), `wifi status` (WiFi.RSSI/localIP non-blocking), updateWifiConnect -> WiFi.disconnect(false,false,0) = esp_wifi_disconnect only (STA.cpp:537-552, timeout 0 = no wait), WiFi.status() reads a cached status. Sim R1 (late association while live): no HTTP request, skip line, WEB_DATA LOOP=1. |
| 8 | task WDT interplay | LoopWdtPause ino:229-233 uses enableLoopWDT/disableLoopWDT = esp_task_wdt_add/delete only (esp32-hal-misc.c:128-145) -> the F1 reconfigure (8 s, idle_core_mask 0, ino:1610-1624) survives every pause. Sim ota_block_wdt / safety_ota_check_wdt PASS. |
| 8b | stale RX after blocking calls | command path: rxLine ino:502 marks bytes buffered during a >300 ms command as stale; auto-check path: poll gap ino:507. Sim R2: `starter 1300` sent during a 15 s automatic check -> `-> [RX STALE DROPPED]`. |
| 9 | credentials | WiFi.persistent(false) before any WiFi init (ino:2305) -> WiFiGeneric.cpp:276/300 nvs_enable=false, WIFI_STORAGE_RAM (old IDF-stored credentials are not even loaded). Quoted SSID parse ino:2021-2036; password masked in echoes (rxEcho ino:433-456, sim cmd_wifi_secret PASS); never in SD rows, showcfg, CONFIG_DATA, SD export. |
| 9b | interrupted update | boot partition switched only in Update.end() -> esp_ota_set_boot_partition (Updater.cpp:735) after the whole image + MD5 (if any) + IDF image verification; power loss mid-download leaves the running image bootable. |

## Findings

### fw-ota-wifi-1 (medium) The OTA check calls any *different or unverifiable* file "NEW firmware"; with the default URL it does so at every boot and right now offers the pre-fix firmware (downgrade path)
- Default URL ino:890 (`raw.githubusercontent.com/<owner>/Ardu_ECU/main/.../firmware.bin`); validateConfig ino:705-709 also
  rewrites the old NVS default `.../Adru_ECU/...` (which answered 404 before this change) to that URL.
- That host sends neither `x-MD5` nor 304 for `x-ESP32-sketch-md5`, so checkHttpOta ino:985-993 always ends in
  `EV:OTA_NEW_VER|UNVERIFIED` + 30 s pending window, also when the file IS the running firmware (F5 O2 names the cause).
  The automatic check runs once per boot after WiFi connects (ino:2447-2451), so the operator gets the dashboard modal
  "🚀 PHÁT HIỆN FIRMWARE MỚI TỪ SERVER! Xác nhận cập nhật..." (index.html:2550-2553) at every boot with WiFi.
- The file at that URL today is the committed `PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin` from BASE (Dec 4,
  1,207,952 B, `strings`: "VERSION 8.0", same version string as the fixed firmware). It is replaced only when the CI job
  on `main` succeeds. Any ECU flashed by USB with the fixed firmware (the normal bench step before a merge) is offered
  the OLD firmware as "new"; one click on "Xác nhận" (or `ota confirm`) flashes it without any MD5 (UNVERIFIED) and
  removes every protection of this change-set (E03..E07, supervisor, link watchdog, A5 interlock...). Same for any server
  whose newest file is older than the running one (server.js serves "the newest of upload and CI" by mtime): the
  firmware compares only "equal / not equal", never "newer".
- Proof: code trace above (default URL, migration, classification) + repo file; sim ota_check_answers sub-case
  "200 without x-MD5" shows NEW_VER|UNVERIFIED for any 200 without the header.
- Fix (bounded): (a) automatic boot check: report a 200 without x-MD5 as `EV:OTA_NO_NEW_VER`-like "cannot tell"
  (new token e.g. `EV:OTA_ERR|NO_MD5`) and open no pending window; only an explicit `ota check` may open a window for an
  unverified file; (b) dashboard text for UNVERIFIED: "Server không cho biết đây có phải bản mới - có thể là bản CŨ";
  (c) default otaUrl empty (NO_URL) or the owner's server path (sends x-MD5/304) - documented by the owner, not hard-coded;
  (d) keep `firmware.bin` on main in step with the source (or delete it from the repo).

### fw-ota-wifi-2 (low) `ota confirm` is not bound to the file the check reported (check-to-confirm TOCTOU)
- performHttpOtaUpdate ino:1025-1047 downloads whatever the server serves at confirm time; HTTPUpdate takes the MD5 from
  that second answer (HTTPUpdate.cpp:270-275). The x-MD5 seen by the check (ino:958, printed to the operator) is not kept.
- Experiment (work/fw-ota-wifi, copy of tests/host/sim + scenarios_review.inc, `./harness rv_ota_toctou`):
  - check -> `EV:OTA_NEW_VER` "MD5 fedcba98..."; server file changes to MD5 00112233... -> `ota confirm` ->
    "SUCCESS - new firmware written and verified" (flashed=1) - FAIL of the expectation "must not flash".
  - check verified (x-MD5 present); confirm answer without x-MD5 -> flashed without MD5 check (flashed=1).
- Consequence: the operator approved file A and gets file B (e.g. CI deploy or a second upload inside the 30 s window),
  possibly unverified; the success line never names the flashed MD5.
- Fix: store the checked MD5 (`char otaPendingMd5[33]`) when NEW_VER is verified and call `upd.setMD5sum(otaPendingMd5)`
  (HTTPUpdate.h:87, overrides the server header -> a different file fails with UPDATE_ERROR_MD5 -> `EV:OTA_ERR|MD5_MISMATCH`);
  print the MD5 actually flashed.

### fw-ota-wifi-3 (low) A download that stalls or loses WiFi is reported as a flash-write error (`EV:OTA_ERR|FLASH`)
- Updater.cpp:902-909: no data for 300 read attempts -> `_abort(UPDATE_ERROR_STREAM)` (= 6, Update.h:24). HTTPUpdate
  runUpdate copies it to `_lastError` (HTTPUpdate.cpp:475-480). otaUpdateErrToken ino:1007-1021 maps every error >= 0
  except 7 to "FLASH" (ino:1020) -> `EV:OTA_ERR|FLASH`, dashboard index.html:2482 "lỗi ghi flash khi cập nhật".
  Same for UPDATE_ERROR_SIZE / ACTIVATE etc. The most common real failure (WiFi drops, server truncates) therefore tells
  the operator the flash is failing. The sim shim cannot produce STREAM errors (HTTPUpdate.h shim has no runUpdate model),
  so ota_update does not cover it.
- Fix: map UPDATE_ERROR_STREAM (6) to "NETWORK" (or "STREAM"), keep FLASH for WRITE/ERASE/READ/ACTIVATE (1,2,3,9).

### fw-ota-wifi-4 (low) With an `http://` OTA URL a dead connection freezes the ECU for up to ~25 min during `ota confirm` (loop WDT paused)
- Plain client: NetworkClient::read returns 0 (not -1) when nothing is buffered and the socket did not fail
  (NetworkClient.cpp:65-90, 104-106; FIONREAD 0 on a silent link), so NetworkClient::readBytes waits the full
  Stream time-out of 5000 ms each call (NetworkClient.cpp:513-539); Updater::writeStream retries 300 times with
  delay(100) (Updater.cpp:902-912) -> 300 x 5.1 s = 25.5 min per stall. TLS client: NetworkClientSecure::read returns -1
  at once when nothing is available (NetworkClientSecure.cpp:273) -> readBytes returns 0 at once -> 300 x 0.1 s = 30 s.
- During the freeze loop() does not run (LoopWdtPause ino:1035 removed the task WDT): no telemetry, no serial command,
  no hardware button. Outputs were set off by allOff("OTA") (ino:1028) and the supervisor has nothing to cut, so this is
  not a fuel hazard; but after `ota confirm force` on a hot engine no cooling purge can be started for that time except by
  power-cycling. `http://` is allowed with a warning (SPEC 2.6).
- Fix: feed a bounded wall-clock deadline: `upd.onProgress()` callback that records progress time + a FreeRTOS one-shot
  timer / esp_timer that `stop()`s the client (or `Update.abort()`) when no progress for 20 s; or refuse `ota confirm` for
  http:// URLs (check may stay).

### fw-ota-wifi-5 (low, pre-existing) Bootloader rollback is configured but never used - a bad OTA image boot-loops until a USB reflash
- sdkconfig of core 3.3.11: CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y / CONFIG_APP_ROLLBACK_ENABLE=y. initArduino
  (esp32-hal-misc.c:314-329) marks a PENDING_VERIFY image valid BEFORE setup() via the weak verifyOta() (returns true,
  :261-264) unless verifyRollbackLater() is overridden. FW defines neither (grep verifyRollbackLater/verifyOta/
  esp_ota_mark: none). An image that passes MD5/IDF verification but panics in setup()/early loop (wrong build options,
  partition/flash config, a bug) therefore boot-loops forever instead of reverting to the previous image.
- Safety: every boot drives the outputs safe first and the panic hook forces pads low, so no energising; recovery needs
  the USB flasher (dashboard esptool or PC). Not a fuel hazard; an availability/brick risk for remote updates.
- Fix: `bool verifyRollbackLater() { return true; }` and `esp_ota_mark_app_valid_cancel_rollback()` once the firmware has
  run ~30 s with the loop beating (or after the first `hb`), only while !engineLive().

### fw-ota-wifi-6 (low, pre-existing) `wifi scan` prints raw, network-controlled SSIDs into the protocol stream
- loop ino:2420-2429 prints `WiFi.SSID(i)` byte-for-byte. An SSID may contain '\n', '|' and ','. A nearby AP named e.g.
  "x\nEV:A04" or "x\nERR:E06|RPM=1|LIMIT=1" (<= 32 bytes) becomes a separate line that the dashboard handles as an ECU
  line: logConsole + checkStopConfirm + sessionEvent + handleEventCode (index.html:2395-2402) - a fake E-stop
  acknowledgement, fake trip or fake `EV:OTA_NEW_VER`, also written into the session log / AI analysis. '|' or ',' in a
  real SSID breaks the WIFISCAN list. CONFIG_DATA already sanitises the SSID (cfgFieldCopy) - the scan output does not.
- Limited: the scan runs only on operator request and is refused live (the 10 s result can still arrive after a start).
- Fix: print each SSID through the same sanitiser (non-printable -> '?', '|' and ',' -> '?').

### fw-ota-wifi-7 (low, confidence low) Lead question (f): late WiFi events after the 20 s connect time-out
- Mechanism (core 3.3.11 STA.cpp:139-173): the time-out's esp_wifi_disconnect() produces STA_DISCONNECTED reason
  ASSOC_LEAVE, which never reconnects (STA.cpp:159). But a DISCONNECTED event of the running attempt with a reconnectable
  reason (e.g. 201 NO_AP_FOUND, in `_is_staReconnectableReason` STA.cpp:66-86, autoReconnect default on) that is still in
  the IDF->arduino_events pipeline when the loop calls esp_wifi_disconnect() is handled afterwards and runs
  `disconnect(); connect();` (STA.cpp:170-173): the retry loop restarts and runs forever while `WIFI=OFF` is shown.
  Window: the event is between the WiFi task / sys_evt (core 0) and the arduino_events task (core 1, prio 19, preempts the
  loop at once) - sub-millisecond, so rare; not reproducible on the host.
- What follows (sim, work/fw-ota-wifi `rv_wifi_late_assoc_live` / `_stopped`, both PASS):
  - engine live at the late association: no HTTP request, one line "HTTP OTA: automatic check skipped (engine live)",
    WEB_DATA `WIFI=192.168.1.77 LOOP=1 LIVE=1`; no "WIFI: Connected!" line (wifiConnecting already false) -> the display
    jumps OFF -> IP silently. No blocking call exists on the live path (table row 7).
  - engine stopped: the once-per-boot automatic check runs at that arbitrary later moment and blocks up to ~40 s
    (DNS without own time-out); a `starter 1300` sent meanwhile is dropped as stale (`-> [RX STALE DROPPED]`), and the
    dashboard shows "MẤT KẾT NỐI VỚI ECU ... Kiểm tra cáp USB" for the duration.
  - A GOT_IP already queued at the time-out can make status() read WL_CONNECTED between the GOT_IP and the ASSOC_LEAVE
    event: the auto check then starts on a link that is being torn down -> `EV:OTA_ERR|NETWORK` right after
    "WIFI: connect timeout" (harmless, confusing).
- No safety consequence found. Fix (cheap): `WiFi.setAutoReconnect(false)` before the time-out disconnect (restore it in
  connectWifi), and print "WIFI: Connected!" whenever the status goes to WL_CONNECTED, not only while wifiConnecting.

## Not checked / limits
- No hardware: TLS handshake stack depth on the 8 kB loop stack (F5 O4; firmware part of the chain measured from the
  ELF: loop 96 + processSerialRx 32 + rxDispatch 80 + handleCommand 176 + checkHttpOta 0x250 = ~1 kB, rest is the core's
  mbedtls path), heap during TLS, real DNS/TLS timings, WiFi TX current vs the now-enabled brown-out detector.
- Bench build race (handle() gated by a flag the loop sets asynchronously): only a fuel CUT can result, bench-only; not
  reported.
