# Independent re-verification: dashboard work order web-a

Verifier for work order web-a (connect / stop paths / operator warnings), round 2.

- Code under test: index.html at the web-a commit d722d6c (diff d231819..d722d6c), and the current tip of the same file.
  The file is identical at 8f08115 (web-b), a6bb8ea and HEAD 62f131e.
- Firmware truth: COMMITTED a6bb8ea, exported with `git archive` into my own work dir. Firmware is identical at HEAD
  (only server.js changed after a6bb8ea).
- Working tree at the time of the check: clean.
- Repository: read-only. No git write commands were used. Every build and experiment is under
  `fix/review2/work/reverify-web-a/` or `fix/build/reverify-web-a/`.

## Verdict summary

| item | verdict | main proof |
|---|---|---|
| regression-1 / web-sec-1 (1, 2) / contract-2: signal order + 200 ms settle | FIXED | s30 A + s02; mutant M1 (one call, no settle) killed (s30 9 F, s02 1 F); grep: only 2 single-member calls + the flasher's deliberate pulse; reviewer x01 (4 OS models) |
| web-sec-1 (3): kept state + 2-click Connect / banner reconnect / flasher connect | FIXED | s30 B/D, s23, s28; mutant M2 killed; reviewer x01: 1st click only warns in all 4 OS models; x01b: 2nd click connects |
| contract-1 / web-sec-1 (4): abnormal-boot rule | FIXED | real-firmware i04 11/0 (POWERON hot reboot -> red banner + cooling button; PANIC unchanged); s30 B/C; mutants M3, M3b killed |
| fw-boot-safety-2 / -3: hot-engine warning | FIXED | real-firmware i_hot 14/0 (ALL-OFF at 480 C, Space at 1.5 s / 2.6 s, Tắt Bơm, cooling button sends exactly one coolstop); s31; mutant M4 killed |
| OTA_BUSY text | FIXED | s31 text check; the firmware uses this reason in 2 places |
| BUSY / EV:RX_BUSY texts + proof that the page's own queue never triggers BUSY | FIXED (one low residue, new defect 1) | real gate i_busy 4/0 (txmin 2056 > 1536, rxdrop 0); s31 negative control; host test ser_dash_seq |
| web-control-1: link promise from LINK= | FIXED | real-firmware i_link 7/0; s32 1/1b; mutant M6 killed |
| web-control-2: converted E-STOP does not extend the ALL-OFF window | FIXED | real firmware (i_hot: alloff at +1.5 s, estop at +2.6 s -> EV:A03\|EGT=480.0, PURGE=1); s32 2; mutant M8 killed |
| web-control-3: navigation guard without a dialog | FIXED | s32 3; mutant M12 killed |
| web-control MISSED-1: read-only field and Space | FIXED | s32 4; mutant M11 killed |
| web-control MISSED-2: touch E-STOP on pointerdown | FIXED | s32 5 (2 viewports); mutant M10 killed |
| web-control MISSED-3: silent-telemetry banner text + "Ngắt rồi kết nối lại" | FIXED (low residue with the real boot time, new defect 2) | s32 6; real-firmware i_bootsilence2 |
| contract-3: 2-click flash / OTA confirm / Tải Config SD while hot | FIXED | s31; mutant M5 killed |
| contract-6: dual-sync starter-only rule, NO_ROTATION text, assistant rule | FIXED (low residue, new defect 1) | s32 7; mutants M13 (rule off) and M14 (refusal check off) killed |
| contract-8: ACK tooltip / toast while PURGE=1 | FIXED | s32 8 |
| regression-4: W07 rate limit + chip | FIXED | s32 9; mutant M15 killed |
| regression MISSED-1: E06 noise hint | FIXED | s32 9; mutant M7 killed |
| banner-stack fix (--bstack-h): banners never cover the header | FIXED | s31 "header buttons not covered"; full-run screenshots scenarios s01 |

No item is NOT_FIXED. No fix introduced a defect that delays or loses a STOP, energises anything without being asked,
or shows a hot or running engine as safe.

## Suites (real results)

- **Dashboard harness, full run.** Ran first, alone, with `nice -n -5 node run_all.js`.
  - Setup: ECU_REPO = my a6bb8ea export; ECU_BOOT_APP0 = boot_app0.bin of core 3.3.11.
  - Time: 20:45:23-20:56:00 UTC (637 s). Load peaked at 4.04.
  - Result: **TOTAL 899 pass, 0 fail in 36 scenarios, ALL PASS**.
  - The web-b verifier's run afterwards (log: reverify-web-b/full-run.txt) gave the same 899/0.
  - Lead fact (a), 899/0 in 36: confirmed.
  - Lead fact (a), 765/0 in 32 at d722d6c: NOT reproduced. A second full run would have overlapped the web-b run.
- **Firmware compile.** CI toolchain (`toolchain/compile.sh`, esp32 core 3.3.11, `--warnings all`) on the a6bb8ea export.
  - Build dir: `fix/build/reverify-web-a`.
  - Exit 0, 0 warnings.
  - Sketch size 1,228,547 B (93 %). This is under the CI budget of 1,290,000 B.
- **Host tests.** `bash tests/host/run.sh` in the a6bb8ea export (nice 15). All 3 suites passed:
  - egt: 30 tests, 0 failed, plus the replay checks (PASS);
  - rpm: 78 PASS, 0 FAIL, 4 INFO;
  - sim: 118/118 scenarios, in both availableForWrite models.
- **Server check.** `review-handoff/server/check.sh` at HEAD 62f131e.
  - Run on an export of HEAD (CHECK_REPO / CHECK_WORK in my work dir), localhost only.
  - npm modules were copied from an existing work dir with an identical package-lock, so no network was used.
  - **445 passed, 0 failed.**
- **Real-firmware integration.** The whole a6bb8ea sketch runs in the host sim and is bridged to the real page.
  - The bridge is copied from contract-verify. It serves the page with the harness server and the served CSP.
  - Results: i04 11/0, i_hot 14/0, i_busy 4/0 (with the SRV_TXMODEL serial gate), i_link 7/0, i_bootsilence 1/0,
    i_bootsilence2 1/0 (measurement).
- **Reviewer experiments, re-run against the current page.**
  - web-sec x01_reconnect_reset: in all 4 OS signal models the first reconnect click only warns. Before the fix, the
    first click connected.
  - x01b (my 2-click variant): the second click connects. In the "open raises RTS before DTR" model the ECU is reset
    by the driver, and the red banner and the cooling button appear.

### Mutation checks

Each mutant changes one line of the fix. Each was run as a single scenario with ECU_REPO pointing at the mutant.
All 15 mutants were killed.

| mutant | change | killed by |
|---|---|---|
| M1 | both members in one setSignals right after open | s30 9 F, s02 1 F |
| M2 | reconnectNeedsConfirm always false | s30 3 F |
| M3 | kept state ignored in handleBoot | s30 2 F |
| M3b | first-EGT check removed | s30 1 F |
| M4 | hot banner never shown | s31 4 F |
| M5 | no 2-click while connected and hot | s31 1 F |
| M6 | autoStopPromised = port && protoV2 | s32 parts 1/1b, 3 F |
| M7 | e06Hint empty | s32 part 9, 2 F |
| M8 | `converted` flag ignored | s32 part 2, 2 F |
| M9 | worker tick waiters removed | s06: connect does not finish under the 10 s timer clamp |
| M10 | touch does not fire on pointerdown | s32 part 5, 2 F |
| M11 | readOnly rule removed | s32 part 4, 1 F |
| M12 | navigation guard off | s32 part 3, 1 F |
| M13 | starter-only rule off | s32 part 7, 2 F |
| M14 | refusal check before the success toast removed | s32 part 7, 1 F |
| M15 | W07 rate limit off | s32 part 9, 2 F |

## Lead decisions checked against the code

- **Signal order.**
  - connectSerial waits `sleepTicked(200)`, re-checks the port, then calls `setSignals({requestToSend:false})` and
    then `setSignals({dataTerminalReady:false})`.
  - From the open state DTR=1/RTS=1, the intermediate state is DTR=1/RTS=0: IO0 is low and EN stays high. The reset
    state DTR=0/RTS=1 never occurs.
  - The writer is created before the wait, so a STOP during the settle time is written at once (s30 checks hb/getcfg
    only after the sequence).
  - Comments and texts say "mọi hệ điều hành" (all platforms).
- **Lead fact (b): "the page cannot stop a driver from pulsing reset on open".** AGREE.
  - Web Serial `open()` has no option for the initial line state, and the OS / driver raises DTR and RTS on open.
  - On Linux the CP210x and CH341 drivers set both lines in one request, so no pulse.
  - A driver that raises RTS before DTR pulses EN. The x01 "owner-log" model shows exactly this. The page's only
    defences are the 2-click warning and the abnormal-boot banner, and both work (x01b).
- **Kept state.** sessionStorage `ecuLastState`, valid 15 min, updated on every real telemetry frame.
  - keptNotCold covers: active, EGT > 100, or EGT invalid after the engine was live in the session.
  - Only Connect, the banner reconnect and the flasher connect use it, with an inline 2-click toast. There is no
    dialog, and E-STOP is untouched.
- **Abnormal boot.**
  - Raised by: ABNORMAL_RESET, OR a kept state that is active or has EGT > 100, OR a first valid EGT > 100 after a
    normal EV:BOOT.
  - EGT invalid alone never raises it, as the decision requires.
  - The lost trip is named ("Chốt lỗi trước khi reset: E0x").
- **Hot warning.** HOT_EGT_C = 80 is the same as the firmware's PURGE_COOL_C = 80.
  - Hidden while LIVE=1 or PURGE=1.
  - The cooling button sends coolstop only on click.
  - Nothing is sent automatically. i_hot showed that only the operator's own commands went out.
- **Lead fact (d): the advanced command line.** ADV_BLOCKED = `/^(pump|valve1|valve2|ign|starter)\b(?! off$)|^coolstop$/`.
  - It is tested on normCmd (whitespace collapsed, lowercased), and only printable ASCII is accepted.
  - The firmware's handleCommand trims and lowercases, and its energising commands are exactly these:
    `pump <us>`, `starter <us>`, `ign on`, `valve1/2 on`, `coolstop` (same as estop), `esccal start`.
  - No bypass found: "PUMP 1200", "pump  1200", "pump 1200#xx", tabs and "ign  on" are all blocked or not accepted
    by the firmware.
  - `esccal start` is allowed, and the firmware refuses it while live.
  - Agree with (d). This area belongs to web-b.
- **A15 / A16 / A17 texts.**
  - `EV:A03|EGT=ERR`: text "EGT không hợp lệ - thổi làm mát để an toàn" is present.
  - `EV:A03|START=` text covers both PURGE outcomes.
  - The fake answers `ota check` with NO_URL before NO_WIFI, the same order as checkHttpOta in the firmware.
  - Each "-> [BUTTON]" line gives one toast. The text "Giữ 3 s = TẮT TOÀN BỘ kể cả đề, KHÔNG thổi làm mát" matches
    the firmware.
  - A button held LOW from power-on: no page impact.
  - shape=PAIR: one console note.
  - "E03 always purges": the firmware decides with thermalHistory(). Because E03 trips only while fuel is on,
    outputsEverOn is set, so it purges in practice. The A04 path after E03 is unreachable in practice.
  - AMBIG text (web-b hunk, nit only): the help line and chip title describe AMBIG only as a lasting double-pulse
    shape with "ECU vẫn ngắt quá tốc E06". Under A15 a / A17 c, a single AMBIG row can come from a short disturbance,
    and at ppr 1 the first occurrence does not feed E06. Not a safety issue: the page shows "---" and never claims a
    valid RPM.

## Fake-ECU fidelity (lead fact c)

No scenario was found that passes only because the fake differs from the firmware. Several fake behaviours differ
from the firmware and leave paths uncovered. I covered most of them with real-firmware runs:

1. **Boot timing** (lib.js 347-348).
   - The fake sends EV:BOOT 300 ms after the chip boots, with no "ECU Manual V1 booted" / "Boot EGT=" lines.
   - The real firmware runs setupDelay(400) + setupDelay(4000) first, so EV:BOOT and the first telemetry come about
     4.4 s after a reset.
   - The host sim's `delay()` advances virtual time, so the sim also boots in about 300 ms of wall time.
   - This silence is untested in the harness. I measured it in i_bootsilence2: see new defect 2.
2. **stopResponse purge threshold.**
   - Fake: EGT > 100. Firmware: > 80, plus the EGT-invalid history and the E03 rule.
   - The 80-100 °C band is not covered by any scenario. By code it is consistent: the page's 80 equals the
     firmware's 80.
3. **Operator E-STOP while the starter runs and the engine is cold.**
   - Fake: PURGE=1. Firmware (A14 a case 3): PURGE=0, and the starter keeps running.
   - No scenario depends on this. The A03|START toast covers both outcomes.
4. **hb with link time-out 0.**
   - The fake arms LINK=ARMED and emits EV:LINK|ARMED even when the link time-out is 0. The firmware reports LINK=OFF
     and never arms.
   - s32 sets fields.LINK='OFF' explicitly, so it is not affected. Real-firmware i_link 7/0 covers the true path.
5. **CONFIG_DATA format.**
   - The fake uses "|" without spaces and RPM_FILTER=60. The firmware uses " | " and 40.
   - The page parser handles both: i_link parsed the real line, including LINK_TO=0.
6. **Version and serial gate.**
   - EV:BOOT VER=8.1 in the fake, "8.0" in the firmware. Harmless.
   - Gate constants match: ring 4096, reserve 1536, ess 384.
   - One ERR:REFUSED|BUSY per episode, and EV:RX_BUSY when room >= 1536, as in the firmware.
   - The fake's 32-byte reply pad was checked against the real gate (i_busy: txmin 2056).
   - All 10 firmware refusal reasons have page texts.
   - OTA ENGINE_HOT uses > 100 in both.

## New defects (none high or medium)

1. **LOW: the dual-sync "Đã TĂNG" toast appears for commands the ECU silently dropped inside an already-open BUSY
   episode.**
   - Code: index.html 3102-3105 (adjustDual timeout, `refusedSince(t0, ['starter','pump'])`) and 2726-2731
     (handleRefused).
   - Proof: `work/reverify-web-a/exp/xb_dual_busy.js`, harness fake with the firmware gate and a slowed drain.
     1. `getcfg` opens the episode (ERR:REFUSED|BUSY|getcfg).
     2. "]" sends `starter 1310` and `pump 1105`. Both are dropped silently (the firmware answers only the first line
        of an episode), and the ECU stays at 1300/1100.
     3. 700 ms later the page shows "⚡🌊 ĐỒNG BỘ: Đã TĂNG Đề (1310µs, +10) & Bơm (1105µs, +5)".
     4. Only later comes "ECU đã bỏ qua 3 lệnh...".
   - This is against the lead decision in section D: "must not show a pending command as done".
   - With the real firmware the window is short (about 100 ms after a large output such as `help` / `status` from
     the advanced line), and the page's own traffic never opens an episode (i_busy).
   - Fix: keep a `busyEpisode` flag, set on ERR:REFUSED|BUSY and cleared on EV:RX_BUSY. Suppress the success toast if
     it was set at any time since t0.
2. **LOW: with the real boot time, every connect that resets the board shows the "silent link" banner and beep.**
   - The banner reads "chưa nhận được telemetry nào sau khi kết nối ... ECU có thể VẪN ĐANG CHẠY" and carries a
     "🔌 Ngắt rồi kết nối lại" button. Clicking it repeats the reset with such a driver.
   - Code: index.html 1580-1590 (safetyTick, TELEMETRY_STALE_MS 2000 at 1269); the MISSED-3 button text; lib.js
     347-348.
   - Proof: real-firmware i_bootsilence2, where the board is silent for its setup time after the connect click:
     - banner from 2337 ms to 4376 ms;
     - first telemetry at 4632 ms.
   - The harness fake (EV:BOOT after 300 ms) and the sim (virtual-time delay) hide this.
   - It is conservative (never shows "safe"), but it is a false alarm on each such connect, and its button invites a
     second reset.
   - Fix: when lines that belong to a boot have arrived since the connect (`rst:0x`, "NVS:", "SD:", "ECU Manual V1
     booted"), show "ECU đang khởi động (~5 s)" instead, and hide the reconnect button for about 6 s. Keep the hb.
     Also add a `bootMs: 4400` option to the fake and one scenario that uses it.
3. **NIT: the hotHint of EV:A01 / A02 says "bấm '🌀 Thổi làm mát' trên cảnh báo" when there is no such warning.**
   - The banner is hidden while LIVE=1, for example when the starter still runs after "Tắt Bơm".
   - Code: index.html 1864-1866, used at 2849-2850.
   - Fix: append that part only when the starter is off and PURGE=0. Otherwise say "máy còn nóng".
4. **NIT: after a deliberate reboot on a hot engine, the abnormal-boot banner names the wrong possible causes.**
   - Deliberate reboots: a USB flash after the hot 2-click, or `ota confirm force`.
   - The banner says "mạch tự reset DTR/RTS khi kết nối lại, nguồn chập chờn, nút reset". The kept state is never
     cleared by the flasher.
   - The outcome is safe: the red banner and the cooling button appear.
   - Code: index.html handleBoot (2742-2762) / showAbnormalBoot (1824-1842).
   - Fix: remember a deliberate reboot (flash / OTA confirm) and name it as the cause. Keep the banner.
5. **NIT, web-b hunk: AMBIG help text and chip title.**
   - Code: index.html 970 and 3356. Details in the "A15 / A16 / A17 texts" section above.

## Files

All paths are under `SCR/fix/review2/work/reverify-web-a/`:
- notes: `NOTES.md`
- logs:
  - harness full run: `full1.txt`;
  - mutants: `mutlogs/`;
  - integration: `integ/*.txt`;
  - suites: `fwcompile.txt`, `hosttests.txt`, `srvcheck.txt`;
  - reviewer experiments: `rev/x01*.txt`.
- experiments:
  - `integ/i_hot.js`, `i_busy.js`, `i_link.js`, `i_bootsilence*.js`;
  - `exp/xb_dual_busy.js`;
  - `rev/websec/x01b_two_clicks.js`;
  - `mut/make_mut*.py`.
