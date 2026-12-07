# Verification of review round 2 - dimension fw-ota-wifi

Verifier work dir: SCR/fix/review2/work/fw-ota-wifi-verify/
(copy of tests/host/sim with `PROJECT_CURRENT` symlinked to the repo, so the sim runs the committed firmware;
reviewer scenarios `scenarios_review.inc` re-run unchanged, own scenarios in `scenarios_verify.inc`, and a
STREAM-error knob added to the copy of `shim/HTTPUpdate.h`; results in `results.txt`).

Tree state: working tree clean, branch head c293472, ECU_ManualV1.ino md5 01bbbff5 (same file the reviewer read).
ELF: SCR/fix/build/lead_f6/out (sketch copies md5-identical to the repo: ino 01bbbff5, EgtGuard c6ea524f,
RpmV2 ae9f0ff0). No recompilation was needed.
Core sources: SCR/toolchain/arduino-data/packages/esp32/hardware/esp32/3.3.11 (+ tools/esp32-libs/3.3.11/sdkconfig).

## Spot checks of the reviewer's "passed" table

| claim | my check | result |
|---|---|---|
| ArduinoOTA / mDNS compiled out | `xtensa-esp-elf-nm -C` of lead_f6 ELF: 0 `ArduinoOTA`, 0 `mdns` symbols; no WiFiUDP/NetworkUDP; `udp_bind`/`tcp_listen_pcbs` only from lwIP itself (DHCP/DNS); `esp_crt_bundle*` present | confirmed |
| image size | .bin 1,220,144 B; app slot 0x140000 = 1,310,720 B (fw_ota/partitions.csv) -> 90,576 B free. Bench build 1,273,094 B (sketch) -> 37,626 B free, under the CI budget 1,290,000 | confirmed |
| bench variant | fw_ota/build.options.json: `-DECU_ENABLE_ARDUINO_OTA=1 -DECU_OTA_PASSWORD="bench-pass-123"`, compile log "Sketch uses 1273094 bytes"; `#error` (ino:43) and `static_assert(sizeof(ECU_OTA_PASSWORD) > 8)` (ino:1076) present | confirmed |
| TLS timeouts / non-blocking TLS read | ssl_client.cpp:91 socket stays O_NONBLOCK; data_to_read (418-429) returns WANT_READ -> 0; NetworkClientSecure::read returns -1 when nothing available (NetworkClientSecure.cpp:273) | confirmed |
| nothing network-blocking while live | every call site re-read (ino:653-673, 2009-2131, 2413-2452); sim `rv_wifi_late_assoc_live` PASS (no GET, LOOP=1) | confirmed for `engineLive()`; but see missed M1 (hot engine is not "live") |
| stale-RX discard | sim `rv_wifi_late_assoc_stopped` PASS (`-> [RX STALE DROPPED]: starter 1300`), STOP commands exempt (rxDispatch ino:476) | confirmed |
| all OTA/WiFi sim scenarios | 18 ota/wifi/tel/cmd scenarios of my copy: all PASS | confirmed |

## Verdicts

### fw-ota-wifi-1 - CONFIRMED, medium
- Code: default URL ino:890; NVS typo migration ino:705-709 (also applied to `set ota url`, sim `ota_url_typo`);
  classification ino:985-994 (200 without x-MD5 -> `EV:OTA_NEW_VER|UNVERIFIED` + 30 s window); automatic check
  ino:2447-2451. This is exactly SPEC 2.6 ("200 without x-MD5 -> NEW_VER|UNVERIFIED") combined with the SPEC fix of
  the URL typo - the combination is the defect.
- Repo state: `origin/main` = cb77f87 = BASE ("auto: bump version & compile ESP32 firmware.bin"); the committed
  firmware.bin (md5 b905714f, 1,207,952 B) is unchanged on the working branch; `strings` shows "VERSION 8.0", the
  typo URL `.../Adru_ECU/...` and NO `PROTO=2` -> it is the pre-fix build.
- Experiment `vf_default_url_unverified` (PASS = defect reproduced): NVS holds the old typo URL -> boot prints
  `CFG(NVS): otaurl repository name Adru_ECU -> Ardu_ECU`, WiFi connects, a raw-host style answer (200,
  application/octet-stream, Content-Length 1207952, no x-MD5, never 304) -> `EV:OTA_NEW_VER|UNVERIFIED`,
  telemetry `OTA=PENDING_*` (dashboard full-screen modal "CÓ PHIÊN BẢN FIRMWARE MỚI TỪ SERVER!", index.html:792-806,
  2968-2980; only the toast says UNVERIFIED), `ota confirm` -> flashed, no MD5 involved.
- Caveats / mitigation the reviewer did not mention: (1) whether the repository is public cannot be checked offline
  (if private the default URL answers 404 at every boot instead - no downgrade, still noise); (2) after a downgrade the
  dashboard shows the persistent `oldFwBanner` ("ECU đang chạy FIRMWARE CŨ (không có PROTO=2) ... hãy nạp firmware
  mới", index.html:506-508, 1521-1524) 3 s after connect, so the operator is told afterwards. Severity stays medium:
  the prompt is unsolicited, at every boot, worded as "new", and one click removes every protection of this change-set.
  Even after the merge (CI refreshes firmware.bin) the raw host never answers 304/x-MD5, so the prompt stays at every boot.
- Fix guidance: automatic check: a 200 without x-MD5 opens no window and prints a "cannot tell" result (e.g.
  `EV:OTA_ERR|NO_MD5`, needs an OTA_ERR_TEXT entry in the dashboard); only a manual `ota check` may open an
  UNVERIFIED window, and the modal must then say "server cannot tell whether this is newer - it may be OLDER".
  Do not resurrect the dead default: migrate the typo URL to "" (or to the owner's server path) instead of to a working
  raw URL, and skip the automatic check silently when the URL is empty (else an `EV:OTA_ERR|NO_URL` toast at every
  boot). Test: ota_check_answers, ota_url_typo, ota_auto_check updated; no new blocking call.

### fw-ota-wifi-2 - CONFIRMED, low (plus a variant the reviewer missed, see M2)
- No `setMD5sum` anywhere in the firmware (grep); HTTPUpdate takes the MD5 from the confirm-time answer
  (HTTPUpdate.cpp:270-275: `_md5Sum` overrides the header when set).
- Re-ran `rv_ota_toctou`: both sub-cases FAIL as the reviewer reported (different MD5 flashed; unverified file
  flashed after a verified check).
- Fix: keep `char otaPendingMd5[33]` from a verified check and `upd.setMD5sum(otaPendingMd5)` (a different file then
  aborts with UPDATE_ERROR_MD5 before `Update.end()`, running image unchanged); refuse a confirm whose answer has no
  x-MD5 after a verified check; print the flashed MD5; cancel the pending window on EVERY otaUrl change (M2). No new
  hazard (only more refusals); test rv_ota_toctou + vf_loadcfg_url_pending + ota_update.

### fw-ota-wifi-3 - CONFIRMED, low
- Updater.cpp:902-909 `_abort(UPDATE_ERROR_STREAM)` (6); HTTPUpdate.cpp:475-480 copies it; otaUpdateErrToken
  ino:1007-1021 returns "FLASH" for every e >= 0 except 7.
- Experiment `vf_stream_error_token` (shim copy returns error 6): `HTTP OTA: update FAILED (6: Stream Read Timeout)`
  -> `EV:OTA_ERR|FLASH` (dashboard: "lỗi ghi flash khi cập nhật"). The "running firmware unchanged" part is true,
  so only the cause is misleading -> low.
- Fix: 6 -> NETWORK (or a new STREAM token with dashboard text), 4 SPACE -> TOO_BIG, 8 MAGIC_BYTE -> NOT_FIRMWARE,
  12 ABORT -> own token, keep FLASH for 1/2/3/9. No hazard.

### fw-ota-wifi-4 - CONFIRMED, low
- Plain client: NetworkClientRxBuffer::fillBuffer returns 0 without recv() when FIONREAD is 0 (NetworkClient.cpp:76-78),
  read() returns 0 (not -1) unless `_failed` (104-106) - also after a peer FIN (lwIP FIONREAD reports 0, it does not flag
  closure); NetworkClient::readBytes waits the whole Stream time-out (513-539); the Stream time-out is the
  HTTPClient `_tcpTimeout` = HTTPUpdate(5000) (HTTPClient.cpp:1115). Updater 300 x (5 s + 100 ms) = 25.5 min with the
  loop task out of the TWDT (ino:1035) and the idle tasks unwatched (idle_core_mask 0). TLS: bounded at ~30 s.
  Requires an `http://` URL (allowed with a warning) and a dead/closed connection mid-download (a server restart is
  enough, not only a WiFi drop). Outputs were cut by allOff, so no fuel hazard.
- Fix guidance: simplest = refuse `ota confirm` for http:// URLs (check may stay). If http must stay: in
  `upd.onStart()` (called after the headers, HTTPUpdate.cpp:338) set `plain.setTimeout(250)` so one stall costs
  <= 300 x 0.35 s. Do NOT stop the client or call Update.abort() from an esp_timer / other task while the loop task is
  inside lwIP/Updater (cross-task use of NetworkClient/Updater = use-after-free / half-written sector risk).
- Related nit (http only, report only): HTTPUpdate peeks the magic byte 100 ms after the headers
  (HTTPUpdate.cpp:345, 369); NetworkClient::peek is non-blocking (NetworkClient.cpp:140-145), so a body that arrives
  later than that is rejected as NOT_FIRMWARE.

### fw-ota-wifi-5 - CONFIRMED, low (pre-existing)
- sdkconfig:286/3483 ROLLBACK_ENABLE=y; esp32-hal-misc.c:314-329 marks a PENDING_VERIFY image valid before setup();
  ELF: `verifyOta` and `verifyRollbackLater` are the core's WEAK defaults (`W` in nm), no override.
- Fix guidance + hazard of the fix: `verifyRollbackLater(){return true;}` and mark valid EARLY (end of setup + a few
  healthy loop passes, a few seconds) - never defer it to "after a run": any reset before the mark (e.g. a brown-out
  at the first start) silently reverts to the PREVIOUS image, which may be older and lack this change-set's
  protections. Print the rollback at boot (esp_ota_get_last_invalid_partition) so the operator sees BUILD changed.
  Test on the bench: OTA a deliberately panicking image -> reverts; normal OTA -> marked valid within seconds.

### fw-ota-wifi-6 - CONFIRMED, low (pre-existing)
- ino:2420-2429 prints `WiFi.SSID(i)` raw; BASE did the same (base.ino:1949-1965). Dashboard splits on '\n'
  (index.html:2351-2356) and runs checkStopConfirm/sessionEvent/handleEventCode on each line (2391-2402); SSIDs are
  arbitrary 0-32 octets. The list itself is rendered with textContent (no XSS). Scan refused while live; result within
  10 s -> exploitation is contrived; log/AI pollution and a broken list are the realistic effects.
- Fix: sanitise like cfgFieldCopy. Hazard: a sanitised SSID picked from the list no longer equals the real one
  (connection then fails) - percent-encode `%`, `|`, `,`, control bytes and decode in parseWifiScanResult instead.

### fw-ota-wifi-7 - PARTIAL, low
- Mechanism read in STA.cpp:66-86, 139-173: ASSOC_LEAVE never reconnects, a reconnectable reason does
  `disconnect(); connect();` in the arduino_events task. The interleaving (the handler's esp_wifi_connect() running
  after the loop's esp_wifi_disconnect()) is plausible because both block on the WiFi task, but it was not reproduced
  by anyone (host cannot) - so the race itself is unproven, only possible.
- The consequences are confirmed: re-ran `rv_wifi_late_assoc_live` (PASS: no GET, skip line, LOOP=1) and
  `rv_wifi_late_assoc_stopped` (PASS: check runs late, start command dropped as stale).
- What the reviewer missed in the "stopped" branch: "stopped" includes a HOT engine (after `stop`/`off`/`alloff`, or
  after a reset) - see M1; the late block then delays the cooling purge and disables the hardware button.
- Fix: `WiFi.setAutoReconnect(false)` before the time-out disconnect and back to true in connectWifi() (test: AP drop
  + return after a good connection still reconnects; time-out stops retries; `set wifi` after a time-out connects).
  Gate the automatic check as in M1.

## Missed by the reviewer

### M1 (medium) The automatic boot OTA check runs on a hot engine after an abnormal reset and blocks loop(): the cooling purge is delayed by the whole block and the hardware button is dead
- ino:2447-2451 gates the check only by `engineLive()` (ino:243-245 = outputs). After any reset during a run
  (brown-out, panic, TWDT - the cases this change-set defends against) every output is off, so `engineLive()` is false
  while EGT is high. connectWifi() runs at the end of setup (ino:2335-2337), association follows 1-3 s later, i.e. right
  when the dashboard shows the abnormal-reset banner with its "Thổi làm mát" button (index.html:2457-2463, 1668-1673:
  shown when EGT > 100). checkHttpOta blocks the loop: DNS (no own time-out, up to ~7 s per server x 3) + connect 3 s +
  TLS 8 s + read 5 s, typically 1-3 s, worst about 40 s.
- Experiment `vf_hot_reboot_auto_check` (EGT 450 C at boot, WiFi associates 2 s after boot, check modelled as 15 s;
  `coolstop` sent at the start of the block, button pressed for 1 s in the middle):
  - automatic check ran (simHttpGets = 1) although EGT = 450 C;
  - `coolstop` (a STOP command, so not dropped) executed only after the block: purge started 15.0 s after the command;
    EGT also read `EGT=ERR` at that moment (600 ms validity expired during the block -> purge with the 60 s no-EGT limit);
  - the 1 s hardware button press: 0 `-> [BUTTON]` lines - lost completely (updateButton polls the level in loop()).
  - meanwhile the dashboard shows "MẤT KẾT NỐI VỚI ECU ... Kiểm tra cáp USB".
- Same mechanism for the late association of fw-ota-wifi-7 after a `stop` of a hot engine.
- Fix: run the automatic check only when `!engineLive() && egt.ok && egt.c <= 100 C` (the confirm conditions) and,
  preferably, only after a POWERON/SW reset; otherwise print one line "automatic check skipped (engine hot / EGT
  invalid) - send 'ota check' when cold" and mark it done (do NOT defer it: a deferred check would block at an
  arbitrary later moment). Consider the same EGT gate for a manual `ota check`. No safety hazard (it only skips a
  network call). Test: ota_auto_check (cold boot still checks once), new hot/invalid-EGT skip cases.

### M2 (low) `loadcfg` can change the OTA URL while an update is pending; `ota confirm` then flashes from a URL that was never checked
- Only `set ota url|host` cancels the window (ino:2121-2125); loadConfigFromSd sets otaUrl (ino:854) and nothing
  touches otaUpdatePending.
- Experiment `vf_loadcfg_url_pending`: pending from `https://ecu.example/fw/...` (verified MD5), `/ECUCFG.TXT` with
  `otaurl=https://ecu.example/other/firmware.bin`, `loadcfg` -> pending=1, CONFIG_DATA shows the new URL;
  `ota confirm` -> "downloading and flashing https://ecu.example/other/firmware.bin ... SUCCESS" (flashed=1, no MD5).
- Binding the MD5 (fix of finding 2) also stops this when the check was verified, but not after an UNVERIFIED check;
  so also cancel the pending window whenever otaUrl changes by any path (compare before/after in validateConfig or in
  the loadcfg handler). No hazard.

### Notes (no finding)
- The update request (core HTTPUpdate.cpp:198-232) sends the STA/AP/base MAC addresses, chip size, SDK version and
  sketch SHA-256 to whatever host the URL names - with the default URL that is a third party. Privacy only.
- Not verifiable here: TLS handshake stack depth on the 8 kB loop stack, heap during TLS, WiFi TX current vs the
  enabled brown-out detector, real DNS/TLS timings (the M1 block length on a real phone hotspot).
