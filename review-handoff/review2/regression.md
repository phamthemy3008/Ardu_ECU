# Review round 2 - dimension: regression (old cb77f87 vs working tree)

Work dir: SCR/fix/review2/work/regression/

## Plan (checks to run)
1. Firmware command inventory old vs new (help text + parser), reply texts that the old dashboard/owner relied on.
2. Telemetry keys old vs new (WEB_DATA, CONFIG_DATA), SD CSV format old vs new; dashboard import + server analysis of
   old and new files (incl. the "all 1000 slots used" append case, lead question h).
3. Config persistence: boot of the new firmware on an ECU with OLD NVS content and an old /ECUCFG.TXT (sim).
4. Boot timing: when ESC pulses appear, when commands are accepted, default values.
5. Replay of the owner's real SD sessions (LogFileFromSD/*.CSV) through the new firmware in the host sim: EVENT commands
   at logged times, EGT from the log, a shaft model from rRpm/starter; list refusals/warnings/trips.
6. Dashboard: old DOM ids/handlers vs new page, keyboard shortcuts, modals, exports, demo mode, screenshots.
7. DTR/RTS auto-reset on connect / reconnect (lead question c).
8. Flaky (wall-clock / load-dependent) checks in tests/host/**, dashboard harness, server check (lead question d).
9. CI/deploy: what the owner must configure now (ADMIN_TOKEN, secrets, lock file) and what breaks without it.
10. Size/performance: image size, loop period, telemetry rate.

## Progress log
(all experiments under SCR/fix/review2/work/regression/; W = that dir,
S = W/sim/tests/host/sim; harness build: cd $S && g++ -std=gnu++17 -O2 -w -I shim -o $W/harness harness.cpp)

- [done] 1 command inventory, 2 telemetry/SD format, 3 config persistence, 4 boot timing (sc_boottiming),
  5 replay of 17 fuel sessions (sc_replay, replay/prep.py), 6 dashboard screenshots/demo (web/shots.js, web/oldshot.js),
  7 DTR/RTS trace, 8 flaky checks (flaky/: C01 x 960 runs), 9 CI/deploy, 10 size.

## Replay of the owner's SD sessions (lead question 5)

Command: `REPLAY=$W/replay/ECUnnn.rep [NOSIG=1] QUIET=1 $W/harness replay` (17 sessions with fuel: ECU214 216 218 220
222 226 228 232 246 247 250 252 257 259 261 266 271). EVENT rows -> commands at logged times, DATA rows -> EGT,
shaft RPM = median-of-5 of the logged `rpm` column (the logged rRpm column is noise, 160k-220k at starter speed).
Heartbeat every 500 ms while the session runs.

| session | refusals / trips | W07 (rpm model / no sensor) | W08 | classification |
|---|---|---|---|---|
| ECU216 | ERR:REFUSED|NO_ROTATION|pump @270.6 s | 62 / 78 | 73 | obstruction caused by regression-3 (estop @130.8 s with starter 1260 us, EGT 56 C -> purge armed -> COOL_DONE stops starter @135.8 s; owner's valve1/valve2/ign/pump retry at 261-270 s refused) |
| ECU246 | ERR:REFUSED|NO_ROTATION|pump @704.2 s | 4 / 107 | 9 | same pattern: estop @683.6 s START=1300, EGT 39 C, COOL_DONE @688.6 s, retry refused |
| ECU250 | ERR:REFUSED|ESTOP_HOLD|ign on @362.5 s (1.44 s after estop) | 0 / 317 | 3 | intended (1.5 s hold) |
| ECU250, ECU259 | ERR:E04 at the end | - | - | replay artefact (hb stops after the last logged event while the starter still runs) |
| all others | none | 0..268 / 13..483 | 0..24 | - |

No E02/E03/E06/E07 in any session (max EGT with fuel on 567 C). The firmware's protections did not block any normal
step except the two NO_ROTATION refusals above (which correctly block fuel into a stopped engine, but the engine was
stopped by the firmware itself, against the code comment / spec -> regression-3).

## (c) DTR/RTS -> see regression-1
## (d) timing-dependent checks -> regression-2 (CI, reproduced) and regression-6 (scratchpad harnesses)
## (h) SD
- Card inserted after booting without a card: `set sdlog on` starts the logger when the engine is not live
  (sc_sdlate: file /ECU000.CSV with header, first row "BOOT SD_LOG_READY", no EV:BOOT row); while live
  ERR:REFUSED|ENGINE_LIVE. The old firmware needed a reboot. Improvement.
- All 1000 names used: same as old (append to /ECU999.CSV without a new header, warning on serial). With an
  old-format ECU999 the file mixes 13- and 15-column rows (regression-5).
- Card swapped while running: rows go into an existing same-named file on the new card (regression-5).

## Findings

### regression-1 (high severity, medium confidence) Connecting / reconnecting on Windows resets the ECU; the reset is reported as a normal boot
- index.html:2199-2200: after `p.open()` the page calls `p.setSignals({dataTerminalReady:false, requestToSend:false})`.
  The old page (cb77f87) never called setSignals.
- After open both lines are asserted (Chromium opens with DTR_CONTROL_ENABLE/RTS_CONTROL_ENABLE on Windows, the tty
  layer raises DTR/RTS on POSIX). Chromium's Windows SetControlSignals applies the dict as two EscapeCommFunction calls,
  DTR first, then RTS -> the line state passes through DTR=0 / RTS=1 for at least one USB request (~1 ms).
- That state is exactly the page's own "reset into firmware" pulse: index.html:4407-4411
  `setSignals({dataTerminalReady:false, requestToSend:true})` = EN low with IO0 high (standard ESP32 auto-reset
  circuit). ESP32 needs EN low >= 50 us.
- Consequences (traced): every connect and every "Reconnect" (linkLostReconnectBtn, index.html:2084) reboots the ECU.
  a) USB glitch during a run -> E04 after 3 s -> cooling purge running -> operator presses Reconnect -> ECU reboots,
     purge ends, starter off, hot engine without cooling.
  b) Short glitch, operator reconnects inside the 3 s link timeout -> instead of continuing, the engine is shut down
     abruptly (fuel/ign/starter off, no purge, trip latch lost).
  c) EN reset reports RST=POWERON (resetReasonName ECU_ManualV1.ino:1633); handleBoot (index.html:2448-2467) treats
     POWERON as normal: info toast only, no red banner, no "cool" button (updateBootCool only after ABNORMAL_RESET,
     index.html:1233, 1668-1673).
- Linux: single TIOCMSET, CP210x/CH340 drivers send both lines in one request -> no reset expected. macOS unknown.
- Not bench-verified (no hardware here); confidence medium.
- Fix: clear RTS first, then DTR: `setSignals({requestToSend:false})` then `setSignals({dataTerminalReady:false})`
  (intermediate state DTR=1/RTS=0 holds IO0 low only, EN stays high), or do not touch the lines. Additionally treat
  any EV:BOOT that arrives while the last telemetry showed fuel/starter on or EGT > 100 C as abnormal (banner + cool
  button). Bench test: connect/reconnect 20 times on Windows with the ECU running, look for EV:BOOT.

### regression-2 (medium severity, high confidence) RPM concurrency test C01 fails about 2 % of runs; CI now blocks compile and deploy on it
- tests/host/rpm/concurrency_test.cpp:20-73: free-running producer thread advances simulated time
  (`g_simUs`) and yields every 16 edges; consumer calls update() only when it gets the CPU. If the consumer is
  descheduled while the producer advances > LOSS_MS (1.5 s simulated = 3000 edges), RpmV2 goes LOST; pass criteria
  require validAfter >= 99 % and state VALID at the end.
- Experiment (W/flaky): built exactly as rpm/run.sh (-O2 -pthread); 300 runs unloaded: 7 FAIL; 300 runs with 2 busy
  loops: 3 FAIL; 300 runs with 6 busy loops on 4 cores: 7 FAIL. Failures: "VALID 65/68 samples", "end 0 RPM LOST".
  TSAN build: 0/60.
- compile-firmware.yml runs `bash tests/host/run.sh` before compiling; deploy.yml runs only on a successful compile
  workflow -> ~1 in 45 pushes gets a red build, no version bump and no dashboard/server deploy.
- Fix: make the test deterministic: producer waits until the consumer has seen the previous time step
  (e.g. `while (g_seenUs.load() + 2000 < t) yield;`), or evaluate in lock-step on one thread with a second thread only
  for the TSAN race check; keep the race coverage under TSAN.

### regression-3 (low severity, high confidence) E-stop on a cold engine with the starter running stops the starter 5 s later
- ECU_ManualV1.ino:1399-1414: comment "A running starter is left as it is", but when startTargetUs > 1000 the code
  sets purgeActive regardless of EGT; updatePurge (1466-1497) then ends it with EV:A06|COOL_DONE after 5 s with
  EGT < 80 C and sets the starter to 1000.
- SPEC 2.2: purge only when `!egt.ok || egt.c > 80`; A1: EV:A03|START when a purge runs "(or the starter is kept
  running)". Dashboard (index.html A03 toast) says "giu mo-to de dang chay ... de thoi lam mat". Old firmware kept
  the starter running.
- Replay: ECU216 (estop @130.8 s, EGT 56 C) and ECU246 (@683.6 s, EGT 39 C): starter stopped 5 s later; the owner's
  retry (valve1, valve2, ign, pump without a new starter command) is refused with ERR:REFUSED|NO_ROTATION|pump.
- Fix: arm purgeActive only when the purge condition holds (`!egt.ok || isnan || > 80`); otherwise keep the starter
  as it is with EV:A03|START and no auto-stop. Or, if the auto-stop is wanted, tell the owner and fix comment/toast.

### regression-4 (low severity, high confidence) W07 toast + beep every 5 s for the whole fueled phase
- RpmV2.h:729-731: W07 every W07_GAP_MS = 5000 ms while fuel on > 3 s and RPM not trusted VALID/qualified;
  ECU_ManualV1.ino:582 prints each. index.html:2535 + 2564-2566: every EV:W07 -> 6 s warning toast + beep. W08 is
  limited to one toast per 30 s (2537-2545), W07 not. Old firmware/page had no W07.
- Replay counts per session: up to 268 (logged-rpm model, ECU247) and 13..483 without an RPM signal. On the owner's
  hardware (noisy RPM input) this is a permanent toast and a beep every 5 s; the likely reaction is switching audio
  alerts off, which also silences the danger beeps.
- Fix: toast + beep on the first W07 of a fuel phase and then at most once per 30-60 s (log the rest), like W08;
  show a persistent "RPM unverified" badge instead.

### regression-5 (low severity, high confidence) SD: rows appended to an unrelated file after a card swap or with all slots used
- sdRemount (ECU_ManualV1.ino:1178-1188) writes a header only if sdLogPath does not exist; if a swapped-in card already
  has a file with that name (e.g. /ECU000.CSV from the old firmware, 13 columns), 15-column rows are appended to it
  without a header (sim scenario sc_sdswap). Same with all 1000 slots used (initSdLogging 1326-1332: append to
  /ECU999.CSV, no header). A mid-session start via `set sdlog on` (sc_sdlate) has no EV:BOOT row.
- Fix: on re-mount, if the file exists and is not the file this boot created (check size / first line), pick a new
  slot; with all slots used write a separator + header row before appending.

### regression-6 (low severity, medium confidence) Wall-clock checks in the dashboard harness and the server check (scratchpad, not in CI)
- web/harness/s03_estop_latency.js:66-79 (<= 5 ms write call, <= WRITE_DELAY+12 / 2*WRITE_DELAY+15 ms),
  s04_estop_retry_alarm.js:20 (retry gaps 250..450 ms), s06_heartbeat.js:27-28 (median 400..600, max < 800 ms),
  s09 (telemetry age < 300 ms, banner after 2 s), s05 1.5 s hold window, s19 ~50 s waits.
- server/check.sh:321-334 (`^401 (0|1)\.` time_total < 2 s), 339-341 (RSS growth after `sleep 0.5`), 344-345 and 241
  (exact 120/10 x 200 then 429: breaks if the window rolls over during the loop), 532 (`^200 4[5-9]\.`), 42/87
  (10 s start wait, `sleep 0.3` for the mock).
- Not reproduced failing here; they depend on host load. Replacements: inject a fake clock into the page
  (`page.clock.install()` in Playwright) and assert on order/counts of frames, not ms; for hb assert on the timer
  arguments; server: assert 401 arrives before the body is complete (bytes sent < size) instead of time, measure RSS
  with an explicit GC or check that the server never buffers (Content-Length refusal), make the rate-limit window
  injectable (env) and check "N then 429" with the window frozen, wait for the mock's "listening" line.

## Not findings (checked)
- A02 (rpm_tests.cpp:270-288) uses CLOCK_THREAD_CPUTIME_ID; measured max update() 33.5 us vs limit 2 ms -> robust.
- Sim scenarios and egt tests use simulated time only.
- OTA URL typo repair is case-sensitive (ECU_ManualV1.ino:706) - only an owner-typed URL could be lowercased, and that
  URL was already broken in the old firmware -> pre-existing, not a regression.
- Image 1,220,144 B (old 1,207,952 B), 90,576 B free in the 1,310,720 B slot; telemetry still 2 Hz.
- Layout: no horizontal overflow at 1366x768, 1920x1080, 1280x720, 390x844; no console errors; demo works.

## Owner must be told (intended changes)
- E-stop with the starter running now ends automatically (COOL_DONE / COOL_TIMEOUT); latch needs `ack`; 1.5 s
  ESTOP_HOLD; NO_ROTATION interlock (pump/ign need a running starter or trusted RPM > 1000);
  EGT_INVALID refuses valve and pump tests without a thermocouple.
- Boot reads NVS only; /ECUCFG.TXT is no longer read (`pump=`/`start=` ignored); settings are not pushed from the
  browser on connect; out-of-range setters refused (RANGE) instead of clamped; rpmfilter 450 -> 250.
- rpmlearn removed, `set rpmcal` no-op, ArduinoOTA compiled out (`set ota on` -> DISABLED).
- Lines sent during the 4.4 s boot are dropped (except STOP commands).
- Dashboard: erase-all flash option removed, `[`/`]` do not auto-repeat, Space = estop even in number fields, loadcfg
  needs a second click, no SD-CSV import; AI analysis and firmware upload need the admin token.
- CI/deploy: set secret ADMIN_TOKEN (>= 16 chars) else upload/AI answer 503; deploy runs only after a successful
  compile (not on push) and needs package-lock.json in sync (npm ci, no fallback); the repository-name guard skips
  deploy after a rename or fork; Node 22; core pinned 3.3.11.
