# Independent re-verification - fw-main-b (ECU_ManualV1.ino part 2: OTA / WiFi, SD logging, remaining items)

Verifier: independent; I did not write the fixes. The repository was read-only. No git write commands were used.
Tree verified: d2b0ab8 (identical to the working tree for every firmware file and tests/host/**). This round = 0e6d234..d2b0ab8.
Work dir: SCR/fix/review2/work/reverify-fw-main-b/ (tip/ = d2b0ab8 copy, rv/ = tip + my scenarios_rv.inc, mut/ = mutants,
notes.md = running notes).

## Suites (run by me)
- CI toolchain compile (compile.sh, core 3.3.11, --warnings all) of the d2b0ab8 copy:
  default build rc=0, 1,227,235 B; bench build (-DECU_ENABLE_ARDUINO_OTA=1, password) rc=0, 1,280,482 B (budget
  1,290,000 -> 9,518 B left; SPEC 2.6 20 kB rule: 30,238 B free in the slot). 0 warnings in both logs.
- tests/host/run.sh on the copy (LogFileFromSD and PROJECT_CURRENT/Docs linked in): egt PASS, rpm PASS (49 PASS / 66 PASS,
  0 FAIL), sim 109/109 default + 109/109 bench, "3 suite(s) passed", rc=0, 58 s.
  (First run without the log data: egt_tests crashed with SIGSEGV - see new defect 4; pre-existing.)
- STOP floods reproduced exactly (lead fact b): off x3000 write 1.75 ms / pass 1.81 ms; estop x1500 2.01 / 2.44 ms;
  alloff x1500 2.01 / 2.07 ms; RPM gap <= 2.44 ms; no E05 / E04 / RX loss.
- Server: review-handoff/server/check.sh (localhost, own work dir): 374 passed, 0 failed.
- Dashboard harness: NOT run (lead's binding note: a dashboard engineer is editing index.html and the harness).
- Own scenarios (rv/): ports of the reviewers' original proofs + new probes, default and bench build: all behave as below.
- Mutation check: 27 targeted mutants of this round's code against the repository scenarios: 24 killed, 2 equivalent,
  1 survivor (test gap, new defect 2). Details below.

## Core library facts checked in the 3.3.11 sources (the fixes rely on them)
- NetworkClient has no setTimeout override: Stream::setTimeout(ms) is what plain.setTimeout(250) sets; NetworkClient::readBytes
  waits getTimeout() per gap (timer restarts on every byte). Update::writeStream retries readBytes 300 x with delay(100)
  -> plain http dead connection 300 x ~0.35 s = ~105 s. TLS socket is O_NONBLOCK (ssl_client.cpp:91) and
  NetworkClientSecure::read returns -1 at once without data -> 300 x 0.1 s = ~30 s. The engineer's numbers are right.
- HTTPUpdate::handleUpdate: _md5Sum (setMD5sum) wins over the header; x-MD5 is in the collected headers; _cbStart runs
  after the headers and before peek(); runUpdate calls Update.begin (no erase), then _cbProgress(0,size), then setMD5,
  then writeStream, which returns 0 when the Updater has an error (abort) -> nothing is written before the abort.
  HTTPClient::connect sets _client->setTimeout(_tcpTimeout) before onStart, nothing resets it afterwards.

## Items

| id | verdict | proof |
|---|---|---|
| fw-ota-wifi-1 | FIX_INTRODUCED_DEFECT (finding itself fixed; low regression = lead fact d) | rv_v1_default_url: NVS typo default -> otaUrl "" + one CFG notice, no GET at WiFi connect, no window, confirm -> EV:OTA_ERR\|NO_URL, nothing flashed; operator URL without x-MD5: automatic -> EV:OTA_ERR\|NO_MD5 no window, manual -> NEW_VER\|UNVERIFIED + window. Mutants M1/M2 killed by ota_url_typo / ota_auto_check. Regression: rv_d_url_after_reboot (new defect 1). |
| fw-ota-wifi-2 + MISSED-2 | FIXED | rv_r3_toctou (reviewer's R3): changed x-MD5 / no x-MD5 at confirm -> not flashed, simUpdateBytesWritten 0; upper/lower case of the same MD5 still flashes; rv_v3_loadcfg_pending (verifier's V3): loadcfg URL change cancels at once, confirm flashes nothing. M4 killed; M4b (no setMD5sum) and M17 (no cancel in set ota url) are equivalent mutants; M5 survives the repo suite (new defect 2). |
| fw-ota-wifi-3 | FIXED | rv_v4_stream_token (verifier's V4): Updater error 6 -> EV:OTA_ERR\|NETWORK. Token map read against Update.h codes; M6 killed. All tokens produced: NO_WIFI NO_URL BAD_URL HTTP_<code> HTTP_404 HTTP_403 HTTP_CODE REDIRECT NOT_FIRMWARE NO_SIZE TOO_BIG NETWORK BAD_MD5 MD5_MISMATCH FLASH NO_MD5 CHANGED; dashboard has texts for BAD_MD5 (invalid header) and MD5_MISMATCH (data) that match the firmware meaning. |
| fw-ota-wifi-4 | FIXED | ota_stall 105.0 s (http) / 30.0 s (https), NETWORK, no TWDT; derivation confirmed in the core sources above; M7 killed. Residual (accepted by the lead): a server trickling a byte every < 250 ms is not bounded. |
| fw-ota-wifi-5 | RIGHTLY_REJECTED | Lead decision: not implemented, documented limitation; no code change made (verifyRollbackLater absent). |
| fw-ota-wifi-6 (+ fw-proto-2, contract-7) | FIXED | wifi_scan + rv_scan_worst: 40 x 32-byte non-ASCII SSIDs + 40 x '\n' -> one write, 545 B <= 640, only printable bytes; injection SSIDs stay inside the line. M8 (no encoding) and M18 (no cap) killed. |
| fw-ota-wifi-7 | FIXED | rv_r1_late_assoc_live (reviewer's R1): after the time-out autoReconnect is false; a late association while live prints "WIFI: Connected! Local IP: 192.168.1.77" and makes no request. M9 / M9b killed. |
| fw-ota-wifi-MISSED-1 | FIXED | rv_v2_hot_reboot (verifier's V2 + variants): POWERON + EGT 450 -> skipped "EGT > 100 C"; POWERON + EGT invalid -> "EGT invalid"; PANIC + 95 C -> "abnormal reset"; SW + 450 -> "EGT > 100 C"; 0 GETs, coolstop purge within 1 ms. Manual check refused EGT_INVALID / ENGINE_HOT, force works. M3/M3b/M3c/M3d killed. |
| fw-boot-safety-MISSED-4 | FIXED | rv_m4_ota_busy (bench): pump, valve1 on, valve2 on, ign on, esccal start, starter 1400 during an upload -> 6 x ERR:REFUSED\|OTA_BUSY\|<kw>, nothing energised; starter 1000 / starter off / coolstop accepted. M10 / M10b killed. |
| lead-4a | FIXED | cmd_rx_rescue new cases + rv_rx_pre_stop: estop<ctl>pump 1500 -> estop; off<ctl> -> alloff; pump off<ctl>1500 -> RANGE refusal then pump off; estop<ctl>x<ctl>status -> estop; never more fuel in any case. M11 killed. (Middle segment ignored by design: pump 1500<ctl>estop<ctl> runs nothing.) |
| lead-4b | FIXED | ser_burst floods pass with the lead's numbers reproduced exactly (see Suites); pinning test by design. |
| regression-5 | FIXED | tel_sd_swap 3 decision cases pass; M12 / M12b / M13 killed. rv_sd_swap_probes: own file truncated -> new file with header. Residual of the lead's size rule: another card whose same-named file is LONGER than this boot's bytes is appended to (908 B appended in the probe) - inherent in the chosen rule, not a deviation. |
| regression-MISSED-1 | FIXED | rpm_tone_recorded uses rows that are really in LogFileFromSD/ECU259.CSV and ECU247.CSV (e.g. 62606 152403, 62730 190777); at rest never trusted, W08, NO_ROTATION; on fuel E06 at 62756 ms; ERR line format unchanged; SD row "...\|LIMIT=160000\|RNOISE=UNTRUSTED". noiseName() gives UNTRUSTED before WARN/CLEAN for a VALID untrusted value, AMBIG for the candidate path, so the row carries the trust state. M16 killed. |
| fw-proto-MISSED-1 | FIXED | tel_refuse_flood + rv_refuse_flood_paced (every refusal executed, n = 10 / 40 / 200 alternating pump / valve1): first rows + REPEAT counts == refusals printed, estop row on the card, 0 dropped. tel_sd_priority: last 4 slots only for prio rows. M14 / M14b / M15 / M15b killed. |
| fw-proto-4 | RIGHTLY_REJECTED | Nothing to change per lead; boot line, SD=OK/OFF/-, sdstatus hint present (lines 1480-1481, 1543, 1567). |
| known-handled | RIGHTLY_REJECTED | run.sh unchanged; items assigned elsewhere. |

## Lead fact (d) - OTA URL migration
Agree with the lead: it must be one-time. Proof (rv_d_url_after_reboot): `set ota url https://raw.githubusercontent.com/someone/Ardu_ECU/main/x/firmware.bin`
is saved to NVS; at the next boot otaUrl = '' and NVS = '' with "CFG(NVS): otaurl old repository default -> empty (set ota url <your server>)".
The match (ECU_ManualV1.ino 812-815) is broader than "the two old defaults": any raw.githubusercontent.com URL whose path
contains /Adru_ECU/ or /Ardu_ECU/ (any account, branch, file), and it runs on every NVS load and every loadcfg. The
behaviour_changes entry "'set ota url' keeps what was typed" holds only until the next reboot.
What depends on it: sim ota_url_typo (NVS URLs with account "someone") and tel_cfg_repair (NVS ".../Adru_ECU/main/f.bin",
expects "" and one write-back) encode the broad match; cfgRepaired -> NVS write-back at every such boot; savecfg/loadcfg
round trip (an exported raw URL is cleared again on import); dashboard (empty OTA_URL prompt) and docs (say that a
repository raw URL is not kept / gives NO_MD5). Safety impact: none (an empty URL only disables OTA).
Suggested fix: migrate only the exact historic default path (raw.githubusercontent.com/<any>/{Adru,Ardu}_ECU/main/
PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin) and only from NVS / an imported file, and record a one-shot NVS key
(e.g. "otamig"=1) after the first migration so a URL the operator sets later is kept; add a sim case "set raw URL,
reboot keeps it".

## Mutation details (mut/res_a.txt, mut/res_b.txt)
Killed (24): M1 migrate, M2 auto NO_MD5, M3 / M3b / M3c auto gate (EGT > 100, reset, EGT invalid), M3d manual gate,
M4 abort, M6 tokens, M7 stall, M8 scan encoding, M9 autoReconnect off, M9b connected-line transition, M10 / M10b OTA_BUSY,
M11 4a pre-STOP, M12 / M12b SD own-file rule, M13 separator, M14 / M14b refusal rate limit + flush, M15 prio slots,
M15b E-STOP row prio, M16 RNOISE in the SD row, M18 scan cap.
Equivalent (2): M4b (no setMD5sum: onStart already requires header == checked MD5 and the library then uses the
header), M17 (no cancel in 'set ota url': the loop cancels in the same pass).
Survivor (1): M5 (no otaCancelOnUrlChange() in updateOtaNotice) - all repository scenarios pass; only my rv_v3 (checks
the window right after loadcfg) fails. -> new defect 2.

## New defects
1. LOW (introduced by the fw-ota-wifi-1 fix) - operator-set repository URL erased at every boot / loadcfg.
   ECU_ManualV1.ino 812-815 (validateConfig). Proof above (rv_d_url_after_reboot). Fix: one-time / exact-default migration.
2. LOW (test gap) - the loop-side cancel of a pending window on a URL change (updateOtaNotice() -> otaCancelOnUrlChange(),
   the only path for loadcfg / config repair) is not pinned: mutant M5 passes the whole sim. Without it, loadcfg that
   changes the URL leaves OTA=PENDING_* (dashboard modal) until confirm or the 30 s time-out (nothing is flashed - confirm
   also cancels). Fix: in ota_pending_window "loadcfg that changes the URL", run loadcfg alone first and check
   !otaUpdatePending + one EV:OTA_CANCELED + telemetry OTA=OFF before sending ota confirm.
3. NIT - empty URL with WiFi off: 'ota check' answers EV:OTA_ERR|NO_WIFI, 'ota confirm' EV:OTA_ERR|NO_URL (rv_nourl_nowifi;
   otaPrecheck checks WiFi first, lines 1035-1036). Lead text says both answer NO_URL for an empty URL. Fix: test otaUrl[0]
   before WiFi in otaPrecheck (or in the ota check handler).
4. LOW (pre-existing, EGT group, tests only) - tests/host/egt/egt_tests crashes with SIGSEGV (exit 139, no message) when
   LogFileFromSD is absent (e.g. a partial checkout); same at c293472. Fix: return a FAIL with the missing path before
   using the replay data.
5. NIT - sdPickLogSlot() uses the global sdLogPath as its probe buffer (sdLogUsed -> sdLogName). It now runs inside the SD
   task during a re-mount (sdRemount line 1371) while loop() may print sdLogPath (sdstatus line 1564, initSdLogging):
   a status line can show a probe name during the search (data race on the char array, cosmetic only; the final name
   is set by sdStartFile before any row is written). Fix: probe with a local buffer.

## Regression hunt - checked, no defect
- No new path energises fuel / ignition or delays a STOP: OTA_BUSY / ota check gates only refuse; 4a dispatches stopOnly
  (rxDispatch returns true only for a STOP), after-last segment keeps priority, pre[] copied before dispatch, merged text
  of a STOP prefix never forms an energising command (probes above); the auto check is skipped on a hot / invalid /
  abnormal-reset boot; the SD task changes no output and never prints; loop-side sdMutex users (savecfg / loadcfg) are
  refused while live, so the longer re-mount search cannot stall a running engine's loop.
- One write per line kept for the new output (otaResult, otaSay, WIFISCAN, connected line, success line); EV lines are
  never gated by TX room; readable lines only with room.
- Counterpart strings: dashboard parses "^HTTP OTA: SUCCESS" (prefix, MD5 extracted), WIFISCAN with %XX decoding, texts
  for NO_MD5 / CHANGED / OTA_BUSY / MD5_MISMATCH / BAD_MD5 / ENGINE_HOT on ota check; nothing parses the changed
  WiFi / skip lines.
- Tests of this round did not weaken existing checks (diffs read: only otaUrl set where the empty default needs it,
  sdtest counts adapted to the 4 reserved slots, ser_burst limits per variant).
