# Independent re-verification: dashboard part 2 (work order web-b)

Verifier: independent (did not write the fixes). Scope: `PROJECT_CURRENT/Tools/index.html` and
`review-handoff/web/harness/**` as changed by cb782d5..8f08115 (= page/harness at the branch tip 0776669, checked with
`diff -r` against an export of 0776669). Firmware facts from the committed a6bb8ea (export: `git archive a6bb8ea`;
the firmware in 0776669 is byte-identical to it). Nothing was written into the repository; no git write command.

Work directory: `fix/review2/work/reverify-web-b/`
- `repo/` = `git archive 0776669` (page + harness + a6bb8ea firmware), the harness runs from there with `ECU_REPO`
- `a6/` = `git archive a6bb8ea`; `simh` = whole-firmware host simulation built from it; `simout/*.txt` = real firmware output
- `probes/p1..p4_*.js` = my own experiments; `mutate.py` + `mutout/` = my own mutation runs (not the engineer's RB set)
- `full-run.txt` / `full-run-load.txt` = my complete harness run with load samples; `NOTES.md` = running notes

## Verdicts per work-order item

| item | verdict | short reason |
|---|---|---|
| W-A1 | FIXED | page sends only `set ota url`, `ota check`, `ota confirm`, `set ota on|off` (DISABLED text kept); no `set ota host` sent anywhere (grep); s28 pins it |
| W-A2 | FIXED | demo `RPM_FILTER=40`; demo E02 = current sample over AND >= 2 of last 3 over, votes counted with fuel off too - identical to `EgtGuard.h` (comment l.29, `votes` l.108) |
| W-A3 | FIXED (nit) | A03 `EGT=ERR`, SD `OFF`/`-`, Wi-Fi time-out texts; nit: the time-out flag is never cleared by `set wifi off` / a reboot (new_defects, low) |
| W-B1 | FIXED | verified = "KHÁC bản đang chạy", unverified = "CÓ THỂ LÀ BẢN CŨ HƠN", unknown-kind dialog; `NO_MD5` text; "Dùng máy chủ này" = `location.origin + '/firmware.bin'` only on click, live-locked, hidden for file:// (server.js serves `/firmware.bin` with `x-MD5`) |
| W-B2 | FIXED | every token of the firmware's set has a text, unknown token verbatim; proved with the REAL `HTTP OTA:` + `EV:OTA_ERR|...` lines from the sim (p2, 15 tokens + both SUCCESS forms) |
| W-B3 | FIXED | real sim WIFISCAN lines (incl. the hostile `%0A...` names) decoded and shown as text, no injected event; old firmware raw; mutation M08 killed by s33 |
| W-B4 | FIXED | `ota check` EGT_INVALID / ENGINE_HOT texts; force only after EGT_INVALID, only while telemetry shows EGT invalid, always 2 clicks; mutations M06 (force for a hot engine) and M07 (one click) killed by s33 |
| web-sec-2 | PARTLY_FIXED | masking works for the firmware's real lines, but a Wi-Fi name containing `|` (now decodable from `%7C` and pickable) leaks the part after the `|` into the AI request (p1, new_defects) |
| web-sec-3 | FIXED | every storage access is in try/catch (grep: lsGet/lsSet, kept state, admin token); s36 uses a real blocked profile |
| web-sec-4 | FIXED | cap 64 / 512, ranking, `TOKEN×n`, `+N dropped`; ev map entries are deleted on ring wrap; mutation M11 killed |
| web-sec-5 / web-control-4 | FIXED | window dragover/drop guard except file inputs; M12 killed (synthetic check; a real CDP drop does not navigate headless Chromium even without the guard - engineer's note confirmed by the test design) |
| G (fw-proto-2) | FIXED (test gap) | code requires all 15 keys AND PROTO>=2; mutation M10 (keys not required, PROTO only) SURVIVED: no test feeds a partial line that carries PROTO=2 |
| contract-9 | FIXED | only the keyword of `set wifi` / `set ota host|url` normalised; firmware `raw.substring(9)` + quote parsing keeps the spaces; M15 killed; no CR/LF can reach the argument (ASCII check in saveWifiConfig, `\S+` URL check, ASCII check in the command line, plus sendCmd's own ASCII check) |
| contract MISSED notes (A03 texts) | FIXED | `EV:A03|EGT=ERR`, `EV:A03|EGT=<c>`, `EV:A03|START=<us>` (both table rows), real sim lines |
| contract-5 (command line) | FIXED (low note) | all binding points met and tested; M04/M05 killed; ADV_BLOCKED covers every energising keyword of the firmware (pump, valve1/2 on, ign on, starter, coolstop; esccal start allowed by lead decision); note: typed `ota confirm` / `loadcfg` skip the page's hot-engine second click (new_defects, low) |
| regression MISSED-2 | FIXED (test weakness) | screenshots OK; but s36's "one line" check counts client rects, which is always 1 for an inline-block, so it only catches the removal of the whole rule |
| regression-6 | RIGHTLY_REJECTED | my complete run on a clean export passed 899/0 in 36 scenarios with the load average rising to 8 on 4 CPUs (other verifiers working); no timing failure, nothing to re-run |
| item 6 (fw changes w/o page counterpart) | FIXED (gaps listed) | [BUTTON], WARNING, [RX DROPPED], E03 UNCONFIRMED, status rxdrop, RPM_DETAIL PAIR, AMBIG title, help E-STOP table verified against a6bb8ea strings and sim output; remaining gaps below |
| fake-ECU fidelity (lead extra) | FIXED (minor gaps) | gate numbers, help size (1146 B / 16 lines, `txRoom(n+16)`), fuel-cut bypass, echo mask, ota check order (LIVE, EGT_INVALID, ENGINE_HOT, NO_URL, NO_WIFI) all match a6bb8ea; minor differences listed below, none makes a scenario pass wrongly |

## Evidence

### Real firmware output fed to the page (lead fact (c))
`simh` built from the a6bb8ea export (`g++ -std=gnu++17 -O1 -w -I shim harness.cpp`, nice 10, 15 s), scenarios
`wifi_scan ota_check_answers ota_update ota_update_unverified ota_refusals tel_wifi_timeout safety_alloff_warning
safety_button tel_help_cfg rpm_rpmdetail ota_url_typo egt_e03_unconfirmed_purge safety_estop_table cmd_refusals
ota_auto_check wifi_connect tel_config_build cmd_wifi_secret ota_pending_window tel_single_write` -> `simout/`.
`probes/p2_real_lines.js` feeds the real lines into the real page: 24 pass / 0 fail:
- `WIFISCAN: HomeNet,-40,SEC|a%0Ab,-50,OPEN|x%7Cy%2Cz,-60,SEC|100%25,-70,SEC|t%09q%7F%C3%A4,-80,SEC` ->
  `["HomeNet","a�b","x|y,z","100%","t�q�ä"]`;
- the sim's hostile list (`%0AEV:BOOT%7CRST=PANIC...`, `%0AERR:E06...`, `%0ACONFIG_DATA%7CMAX_RPM=250000%0A`) -> 4 text
  entries, no toast, no trip banner, `#cfgMaxRpm` unchanged;
- real CONFIG_DATA with `OTA_URL=` accepted, no-URL box + "Dùng máy chủ này" shown;
- 15 `EV:OTA_ERR` tokens after their real `HTTP OTA:` lines -> the right Vietnamese text, never "mã lạ";
- both real SUCCESS lines (`(MD5 fedcba98...)` / `(MD5 none, image checks only)`);
- real status line with `rxdrop=3` -> console note; real `WIFI: connect timeout` -> "KHÔNG KẾT NỐI ĐƯỢC".
Strings checked by reading a6bb8ea: `otaUpdateErrToken()` token set, `otaResult()` one-write pairs, `printStatus()`
(`| BUILD=%s | txmin=%d | rxdrop=%lu`), `printRpmDetail()` (`RPM_DETAIL= ... shape=%s`), `allOffReport()` WARNING line,
`buttonEstop()` `-> [BUTTON]:` line, `emergencyStop()` A03/A04 table, `sendWebConfig()` 15 keys, `HELP_TEXT`.

### My own mutations (`mutate.py`, `mutout/batch1.log`; engineer's RB01-RB28 not repeated)
| mutation | scenario | result |
|---|---|---|
| M06 force offered for ENGINE_HOT (arm on ENGINE_HOT, drop `!tele.egtOk`) | s33 | killed (`["ota check","ota check force"]` with a hot engine) |
| M07 force on the first click | s33 | killed |
| M08 %XX decoded for old firmware | s33 | killed |
| M15 picked SSID trimmed | s33 | killed |
| M16 "Dùng máy chủ này" without liveGuard | s33 | SURVIVED (49/0) - defence in depth only, the button carries `data-live-lock` |
| M10 CONFIG_DATA: PROTO=2 enough, keys not required | s34 | SURVIVED (38/0) - test gap |
| M11 REFUSED ranked first in the CSV cell | s34 | killed (3 checks) |
| M12 drop guard also blocks the file inputs | s34 | killed |
| M13 AI: IPv4 not masked | s34 | killed (`192.168.1.77`) |
| M14 AI: `set wifi` line not masked | s34 | killed (`OwnerHome`) |
| M04 command line enabled while LIVE=1 | s35 | killed (3 checks incl. "Space while live") |
| M05 command line enabled with stale telemetry | s35 | killed |

### Single scenarios on my copy before the full run
s33 49/0, s34 38/0, s35 33/0 (while the web-a verifier's full run was running).

## New defects (details)

1. LOW (web-sec-2 incomplete) - Wi-Fi name with `|` leaks into the AI request. `aiRedact()` masks
   `set wifi <args>` with `[^|]+`, which stops at the first `|`. Since W-B3 decodes `%7C`, a scan name such as
   `Home|Lab Secret` can be picked and sent; the page's TX line (`TX -> set wifi "Home|Lab Secret" ****`) and the
   firmware's echo (`-> [RX OK]: set wifi "Home|Lab Secret" ****`, rxEcho keeps the SSID) become
   `set wifi <ssid> ****|Lab Secret" ****` in the AI payload (`probes/p1_ai_pipe.js`: FAIL, payload excerpt
   `<- -> [RX OK]: set wifi <ssid> ****|Lab Secret\" ****`). The password stays masked. The firmware's `showcfg` /
   CONFIG_DATA replace `|` by `?` (cfgFieldCopy), so only the two `set wifi` lines leak. Fix: mask to the end of the
   line for `set wifi` (`/\b(set\s+wifi)\s+(?!(?:off|disconnect)\b).*/i`) and add a `|` name to s34.
2. LOW - "Lệnh nâng cao" skips the page's hot-engine second click. While the "Máy còn nóng, chưa thổi nguội"
   warning is shown (LIVE=0, PURGE=0, e.g. ALL-OFF at 95 C), the OTA confirm button needs a second click
   (`confirmOtaCmd`, `hotWarnOn && needsSecondClick('otaHot', ...)`) and the "Tải Config SD" button always needs a
   second click (overwrite warning, plus the hot text), but typing `ota confirm`, `ota confirm force` or `loadcfg`
   sends at once (`submitAdvCmd` -> `sendCmd`, no `hotWarnOn` check). `probes/p3_adv_hot.js` (Shift+Space ALL-OFF at
   95 C, warning on, LIVE=0, line enabled): sent `["ota confirm","loadcfg","ota confirm force"]` with no second
   click. The firmware still refuses plain `ota confirm` above 100 C and with EGT invalid; `ota confirm force` skips
   the EGT check entirely (a6bb8ea l.2381), so a typed force with a valid hot EGT starts the download / flash / restart,
   while the buttons offer force only for an invalid EGT. A typed command is deliberate, the help text documents
   `force`, outputs are already off and the restart is a non-POWERON reset (thermal history kept), so this is a
   consistency gap with the lead's "page guards cannot be bypassed" intent, not a fuel/ignition hazard; fix: route
   typed `ota confirm*` / `loadcfg` through the same `hotWarnOn && needsSecondClick(...)` (and the loadcfg overwrite
   confirmation) as the buttons, and add the case to s35.
3. LOW (W-A3) - the Wi-Fi "KHÔNG KẾT NỐI ĐƯỢC" state sticks. `wifiTimedOut` is cleared only by a WIFI value other
   than OFF (l.3455, i.e. by the next connect attempt). After `set wifi off` (firmware: `WIFI: Disconnected &
   saved.`, WIFI=OFF) or an ECU reboot without a configured network the chip still says "KHÔNG KẾT NỐI ĐƯỢC" in red
   with the time-out reason (`probes/p4_wifi_flag.js`: `{"afterTimeout":"KHÔNG KẾT NỐI ĐƯỢC","afterSetWifiOff":"KHÔNG
   KẾT NỐI ĐƯỢC","afterReboot":"KHÔNG KẾT NỐI ĐƯỢC"}`, 1 pass / 2 fail). Display only. Fix: clear the flag on
   `WIFI: Disconnected` and on `EV:BOOT`.
4. LOW (test gaps) - (a) M10 survives: no scenario feeds a partial CONFIG_DATA line that carries `PROTO=2`, so the
   "all keys" half of section G is unpinned; (b) s36 "every header chip on one line" counts `getClientRects()`,
   which is 1 for any inline-block (a chip that wraps inside its box would pass); compare the chip height with one
   line height instead; (c) M16 survives (no direct call of `useThisServerOta()` while live).
5. NIT - "Dùng máy chủ này" offers `http://localhost:<port>/firmware.bin` / `http://127.0.0.1/...` when the page is
   opened from a local server; the ECU cannot reach that host (NETWORK error). Hide the button (or warn) for
   loopback hosts.

## Remaining gaps against A14-A16 (report-only, no dashboard defect introduced by this round)
- `EV:A04` text "Đã dừng — máy nguội, không cần thổi làm mát" (SPEC A7 string) is also shown when the ECU sends A04
  with the EGT invalid and no thermal history (A14 a row 2): the page asserts "cold" while telemetry says EGT invalid.
  The engineer recorded it as open (needs a SPEC decision). The web-a hot-engine warning covers the case where the
  page saw the engine live; suggested text addition when `!tele.egtOk`: "(EGT không hợp lệ - ECU không đo được
  nhiệt độ)".
- A16: a stop-button input that is LOW from power-on is ignored until released - the firmware prints nothing and
  telemetry has no button field, so the page cannot warn that the hardware E-STOP is out of service for that
  session. Needs a firmware line first (firmware owner).
- A16 c/d: a second `-> [BUTTON]` report while the button stays pressed gives the same "vừa được nhấn" toast again;
  acceptable.
- Help line "AMBIG: hai xung không đều mỗi vòng ... ECU vẫn ngắt quá tốc (E06)" - after A17 c (ppr 1: the first pair
  occurrence never feeds E06; short disturbances give one AMBIG row) the wording is a simplification, not wrong for
  the operator.

## Fake-ECU fidelity differences found (none makes a scenario pass wrongly)
- the 30 s confirm window never expires in the fake (`OTA=PENDING_30S` stays; firmware counts down and prints
  `HTTP OTA: 30s Timeout reached!` + `EV:OTA_CANCELED`); the page's cancel path is covered via `ota cancel` / URL change;
- fake CONFIG_DATA: `|` without spaces, `RPM_FILTER=60` (firmware default 40), fixed `WIFI_SSID=bench`;
- fake telemetry `PEGT=ERR` when EGT invalid (firmware `PEGT=-`);
- fake OTA answers omit the readable `HTTP OTA: ...` line that the firmware writes in the same write as the EV line.
The engineer's numbers for the serial gate, help (1146 B, 16 lines, printed only with `n+16+384` free), showcfg,
fuel-cut bypass (`v >= ESC_MIN_US && v <= pumpTargetUs`), echo mask and the `ota check` refusal order match a6bb8ea.

## Lead facts
- (a) part 2: confirmed - my own complete run on a clean export of 0776669 (page + harness = 8f08115, firmware =
  a6bb8ea): `TOTAL: 899 pass, 0 fail in 36 scenarios`, `ALL PASS`, exit 0. Part 1 (765/0 in 32) and the s32 statement
  swap belong to the web-a verification; not repeated here.
- (b) not contradicted: Web Serial `open()` takes no signal options and the OS raises DTR and RTS on open, so a board
  with the usual auto-reset circuit can be reset before any page code runs. The page releases RTS first, then DTR,
  200 ms after open (l.2461-2468), so a later close does not pulse, and handles the resulting `EV:BOOT` (hot-restart
  check on the first telemetry).
- (c) fake-ECU fidelity: see the section above; no scenario of this round passes only because the fake differs.
- (d) confirmed: `ADV_BLOCKED` blocks pump / valve1 / valve2 / ign / starter (anything but exactly `... off`) and
  `coolstop`; `esccal start` is sent; STOP words go to `issueStop` / `stopEmergencyPurge`; M04/M05 killed. Gap: page
  second-click guards for `ota confirm*` / `loadcfg` are not applied to typed commands (new defect 2).

## Suites
All from my own copies, sequentially, never in the repository:
- Dashboard harness, complete: `nice -n -5 node run_all.js` from `repo/review-handoff/web/harness` (ECU_REPO = export
  of 0776669) -> `TOTAL: 899 pass, 0 fail in 36 scenarios`, `ALL PASS`, `EXIT=0` (`full-run.txt`). Load average
  1.4 at the start, up to 8.1 at the end (`full-run-load.txt`); no failure, so no single re-run was needed.
- Host tests from the a6bb8ea export: `nice -n 10 bash tests/host/run.sh` -> `Host tests: 3 suite(s) passed (egt rpm
  sim), 0 failed` (egt PASS; rpm 49/0 + 78/0; sim 118/118), exit 0, 114 s (`host-tests.txt`).
- Firmware, CI toolchain (pinned core, `--fqbn esp32:esp32:esp32 --warnings all`, same as compile-firmware.yml) from
  the a6bb8ea export into `fix/build/rv-webb-default`: exit 0, 0 warnings, 1228547 B (93 %) flash, 57012 B RAM
  (`compile.txt`). `ECU_FW_VERSION "8.0"`; no ESP32Servo include.
- Server checks: `review-handoff/server/check.sh` with `CHECK_REPO` = export of 0776669, `CHECK_WORK` in my work dir,
  localhost only -> `RESULT: 445 passed, 0 failed`, exit 0 (`server-check.txt`). One check ("no tracked path named
  uploads") needs git and printed `fatal: not a git repository` on the export; checked read-only instead with
  `git ls-tree -r --name-only 0776669` / `a6bb8ea`: 0 paths named uploads.
- Probes: p1 FAIL (new defect 1, expected), p2 24/0, p3 1 pass / 1 fail (new defect 2, expected), p4 1 pass / 2 fail
  (new defect 3, expected).
- Repository HEAD moved to 62f131e during the work (documents only): `git diff --stat` shows no change to the page,
  the harness, the firmware or tests/ since the exported commits.
