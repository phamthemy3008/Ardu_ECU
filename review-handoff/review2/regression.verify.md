# Verification of review2/regression.md (dimension: regression)

Work dir: SCR/fix/review2/work/regression.verify/ (V below)
- V/sim: copy of tests/host/sim plus the reviewer's replay.inc, extended with an interference model (TONE=1 / GLITCH=<us>,
  NMIN). The firmware copy is byte-identical to the repository (checked with cmp). Build:
  `cd V/sim/tests/host/sim && g++ -std=gnu++17 -O2 -w -I shim -o V/harness2 harness.cpp`
- V/replay/prep.py: the reviewer's prep.py plus an `N <ms> <rRpm>` series (the raw edge rate the old firmware logged).
  V/replay/F*.rep are the same files with `set rpmfilter 250` sent first. That is the value the owner's NVS 450 migrates
  to; the effective filter is 97 us at 160k / ppr 1.
- V/flaky/ct: tests/host/rpm/concurrency_test.cpp built as rpm/run.sh builds it.

## Verdicts

| id | verdict | severity | proof |
|---|---|---|---|
| regression-1 | CONFIRMED (code + driver trace, not bench-tested) | high | see below |
| regression-2 | CONFIRMED | medium | 13 of 1000 runs FAIL (V/flaky) |
| regression-3 | CONFIRMED | low | code 1399-1414 / 1466-1497; replay ECU216 reproduced |
| regression-4 | CONFIRMED | low | code; replay ECU247: 268 x W07 |
| regression-5 | CONFIRMED | low | code 1178-1188 / 1326-1332; sdswap reproduced |
| regression-6 | CONFIRMED (some checks already compensate) | low | harness/check.sh read |

### regression-1: Windows connect/reconnect resets the ECU
- New in index.html:2200: `p.setSignals({dataTerminalReady:false, requestToSend:false})` right after open. The old page
  never called setSignals. SPEC (line 254) asks for this call.
- Chromium's Windows serial handler applies the dictionary as separate EscapeCommFunction calls, DTR first, then RTS.
  POSIX uses one TIOCMBIC. This is from my knowledge of the Chromium source; the source host could not be fetched from
  this sandbox.
- Starting from the asserted state after open (DTR=1, RTS=1), the first call gives DTR=0/RTS=1. That is exactly the
  page's own reset pulse (fwPulseReset, 4407-4411, comment "EN thấp ... IO0 cao"), i.e. EN low.
- ESP32 EN reset -> esp_reset_reason() = ESP_RST_POWERON -> "POWERON" (ECU_ManualV1.ino:1633).
  ABNORMAL_RESET (index.html:1233) excludes POWERON. handleBoot (2448-2467) then gives an info toast only, and
  updateBootCool (1668) runs only when bootInfo is set.
- Worse variant, not in the report: with a CDC-ACM bridge on Windows' usbser.sys, an RTS-only change is not sent until
  DTR changes (esptool's reset code carries exactly this work-around). Chromium's order would then send DTR=0/RTS=1 and
  never send the RTS clear, so the ECU could stay HELD IN RESET while the port is open. The owner's NodeMCU-32S normally
  has a CH340 with the WCH driver, so this is a lower-probability path, but it belongs in the bench test.
- Field evidence about the OLD page (LogFileFromSD) is inconclusive. In 26 of the 28 files with a CONFIG_LOADED row,
  the old page's connect-time `loadcfg` was processed 91-114 ms after setup ended. That fits either a reset on open or
  the owner connecting right after powering up. ECU271 (45.4 s) and ECU228 (952.8 s) show a mid-session `loadcfg`
  without any reset. So the open itself may or may not reset; only the bench can tell.
- Fix guidance:
  - Do one of:
    - clear RTS first (`setSignals({requestToSend:false})`, then `setSignals({dataTerminalReady:false})`). The
      intermediate state DTR=1/RTS=0 only pulls IO0 low. GPIO0 is unused by the firmware, so this is harmless unless a
      reset coincides, which would boot into download mode with outputs off. With usbser.sys the RTS change is deferred
      and the DTR call sends 0/0 at once, which is also fine.
    - or drop the call (the old behaviour).
  - Keep a snapshot of the last telemetry from BEFORE disconnect, because resetTelemetryState() clears `tele` on
    connect. Treat an EV:BOOT after a session where fuel/starter was on or EGT > 100 C as abnormal: banner plus cooling
    button.
  - Bench test on the owner's Windows PC with the real board, 20 times each:
    - connect while idle;
    - reconnect during a run (simulated with starter only);
    - disconnect.
    Check for EV:BOOT / "rst:0x1" in the console, for both the open and the setSignals step.

### regression-2: C01 flaky
- Reproduced: 1000 runs of the plain -O2 -pthread build give 13 FAIL. Examples: "VALID 58/60", "end 0 RPM LOST" (twice).
- The failure is a test artefact: the consumer thread is descheduled while the producer advances simulated time by more
  than LOSS_MS. On the target, update() runs every loop pass.
- CI: compile-firmware.yml:51-52 runs tests/host/run.sh before compiling; deploy.yml:18/46-50 needs a successful
  compile workflow_run.
- Fix guidance:
  - Bound the producer's lead (consumer publishes the last simulated time it processed; producer waits while
    `t > seen + 2000 us`). The wait must also exit on g_done or if the consumer has stopped, or it deadlocks.
  - Keep the free-running variant under TSAN as the race check.
  - Test: 2000 runs, 0 FAIL, both unloaded and under `stress`.

### regression-3: estop on a cold engine with the starter running auto-stops the starter
- Code: `purge = true` whenever startTargetUs > 1000, regardless of EGT. purgeActive is then armed and updatePurge
  ends it with COOL_DONE after 5 s below 80 C, setting the starter to 1000.
- SPEC 2.2 puts "if the starter is already running leave its setting ... purgeActive = true" inside the purge
  condition `!egt.ok || egt.c > 80`. F1.md lists the current behaviour as deliberate, but it does not match that text
  or the code comment "A running starter is left as it is".
- Replay reproduced (V/ECU216.out):
  - EV:A03|START=1260 at 130.761 s, COOL_DONE at 135.761 s;
  - `pump 1045` at 270.632 s -> ERR:REFUSED|NO_ROTATION|pump.
  The operator does get the A06 toast "Thổi làm mát xong — đề đã tắt" and the NO_ROTATION text is clear
  (index.html:2424), so the result is an obstruction, not a hidden hazard.
- Fix guidance and its hazard:
  - Do NOT simply drop the purge in the cold case for every cause. If the link is lost (E04) or the operator estops
    and then the link drops, nobody stops a starter the operator left running. Without the purge's auto-stop, the
    starter would then run until the battery is flat.
  - Restrict "leave the starter, no auto-stop" to operator-initiated estop (cause CMD/BUTTON). Keep a bounded
    auto-stop for trips, at least E04.
  - Tests:
    - cold + starter + `estop` -> starter unchanged after 30 s;
    - same + link loss -> E04 -> starter stops within the purge limit;
    - hot + starter -> COOL_DONE as now;
    - button press -> same as estop.

### regression-4: W07 toast + beep every 5 s
- Code: RpmV2.h:729 (W07_GAP_MS 5000), ECU_ManualV1.ino:582. The page (index.html ~2535) toasts every W07 for 6 s with
  a beep, while W08 has a 30 s page-side limit.
- My replay of ECU247 gives 268 W07, the same as the reviewer's count.
- Toast container cap is 6 (showToast 2655). W07 alone keeps about 2 toasts on screen, so trip toasts are not evicted.
  The trip banner is persistent anyway.
- Fix guidance:
  - Page-side rate limit like W08: first W07 per fuel phase, then at most one per 30-60 s; log the rest.
  - Show a persistent "RPM chưa xác minh" chip while the condition lasts (RNOISE / SIG already in telemetry).
  - Do not change the firmware rate (SD log and contract depend on it).

### regression-5: SD append into a foreign file
- Code confirmed:
  - sdRemount writes a header only when the file is absent;
  - initSdLogging with no free slot appends to /ECU999.CSV without a header.
- sdswap reproduced: an old 13-column /ECU000.CSV gets new 15-column rows (including the held row 7923) appended.
- Neither the old nor the new dashboard imports SD CSV files. The server's /api/analyze-logs takes the page's in-memory
  session log. So only external CSV tools are affected.
- The reviewer's "owner must be told: no SD-CSV import" is wrong as a regression item: the old page (cb77f87) has no
  SD-CSV import either.
- Fix guidance:
  - At first open, record the file size and a session token (e.g. the BOOT row with the build id and boot counter).
    On re-mount, if the file is absent, or its size is smaller than what this boot wrote, or the token is missing, pick
    a new slot.
  - With every slot used, write a separator row plus header before appending.
  - Do this in the SD task, not loop() (no blocking SD scan in loop).

### regression-6: wall-clock checks in scratchpad harnesses
- All cited checks exist (s03:60-80, s04:20, s06:27-28; check.sh:241-242, 321-341, 345, 532).
- s03 already subtracts the fake port's timer lateness and has a separate generous raw ceiling, so it is partly robust.
- These files are verification tooling only, not in the repository or CI. Low.
- Repository-side clock use: rpm_tests.cpp:687 and policy_tests.cpp:804 use steady_clock only for the printed
  "Test CPU time". A02 uses CLOCK_THREAD_CPUTIME_ID (sim.h:106-111). The sim uses simulated time only. C01 is the only
  load-dependent repository check found.

## Missed by the reviewer

### M1 (medium): the replay ignored the interference the owner's logs record
- The reviewer drove the shaft from the logged `rpm` column, which the old firmware filtered (450 us). The lead pointed
  at the raw `rRpm` column.
- That column shows a stable interference rate of 150-200k RPM-equivalent in 6 of 17 fuel sessions, often with
  everything off (ECU259: median 160,197 with starter/pump off). In ECU247 it is present in 1858 of 3053 fully fueled
  rows.
- The old firmware could not see it: its 450 us minimum interval caps the rate at 133k.
- The new firmware's effective filter is 97 us at 160k / ppr 1 (migrated config) or 40 us (default).
- Experiment (V/replay, interference while rRpm > max(3 x shaft, 100k), step-wise from the log):

| model | ECU232 | ECU247 | ECU250 | ECU259 |
|---|---|---|---|---|
| square tone at the raw rate (TONE=1), default and migrated filter | E06 @732.7 s | E06 @62.9 s | E06 @40.7 s | E06 @410.0 s |
| 120 us glitches, migrated filter 250 -> 97 us | E06 | E06 | E06 | E06 |
| 60 us glitches, migrated filter | - | - | - | - |
| 60 us glitches, default 40 us filter | E06 | E06 | E06 | E06 |
| 3 us glitches | - | - | - | - |

  Other noisy sessions (ECU228/252/257, TONE=1): no trip.
- After each E06 the owner's unchanged command sequence produced 116-535 ERR:REFUSED|TRIP_LATCHED (no ack in the
  replay).
- Example, ECU250 at 40.555 s: one 500 ms log window with rRpm 181,807 while the shaft ran about 4,800 RPM on the
  starter with fuel on. The new firmware trips E06 at 40.653 s; the old one ran on.
- ECU247 @62.853: ERR:E06|RPM=190476 while the telemetry frame showed RPM=0 SIG=LOST RNOISE=AMBIG. The dashboard banner
  then reads "QUÁ TỐC ĐỘ: RPM vượt giới hạn" (index.html:1650) next to an RPM display of 0. The operator is told
  "over-speed" when the engine was at starter speed.
- Classification:
  - This is the designed fail-safe (sc_rpm_tone_e06), not a firmware defect.
  - But it is the largest operator surprise for the owner's current hardware, and it is not in the regression report
    or its "owner must be told" list.
  - Whether it happens depends on the unmeasured width of the interference pulses.
- Guidance:
  - Tell the owner.
  - Before the first fueled run, scope the GPIO33 signal with everything off and with the starter running, or read
    `rpmdetail`.
  - Make the E06 banner show the RNOISE/SIG state at trip time ("tín hiệu RPM không đáng tin — có thể do nhiễu") when
    RNOISE != CLEAN.
  - Do NOT relax E06 or filter harder to hide this: that would mask a real over-speed (known item 3).

### M2 (low, cosmetic): header chip wraps and clips in demo mode at 1366x768
- In the reviewer's own screenshot (work/regression/web/demo_1366x768.png, crop V/demo_hdr.png) the "📡 Serial Rx" chip
  breaks across two lines: the icon is at the end of line 1 and the text with a clipped left border on line 2.
- This is not a horizontal overflow, so the reviewer's check missed it.
- Fix: `white-space:nowrap; display:inline-flex` on the header chips.

### Notes (not findings)
- Old NVS -> new firmware: validateConfig uses the same ranges as the old setters (pegt/egt 300..1200, maxrpm
  5000..250000), so no old NVS value changes silently.
- The old page pushed localStorage limits via the setters (which saved to NVS) on every connect, so NVS already holds
  the operator's limits. Not reading /ECUCFG.TXT at boot therefore loses nothing safety-relevant. The old file's
  `pump=`/`start=` lines are ignored by the new loadcfg.
- Old vs new `stop/off/shutdown` -> alloff aliasing is unchanged (old.ino:1824). Shift+Space = alloff is unchanged.
- Hardware button semantics are unchanged: short = estop, 3 s = alloff. Press now acts on press, not on release.
