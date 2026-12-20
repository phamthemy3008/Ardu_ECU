# ECU_ManualV1 whole-firmware host simulation

Runs the real firmware `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino` (with `RpmV2.h` and `EgtGuard.h`) on
the PC against simulated time, sensors, serial link, SD card, NVS, WiFi and HTTP. `harness.cpp` `#include`s the
firmware by a relative path, so the tests always run the code in this checkout. Nothing is written into the repository.

## Run

    tests/host/sim/run.sh                  # build (temp dir) + every scenario, default and ArduinoOTA bench build
    tests/host/sim/run.sh tel_sd_remount   # one scenario, verbose (every serial line except WEB_DATA, every CHECK)
    tests/host/run.sh                      # every host suite (rpm, egt, sim)

`run.sh` builds two binaries: the default build and the bench build with `-DECU_ENABLE_ARDUINO_OTA=1
-DECU_OTA_PASSWORD="bench-pass-123"` (only `ota_arduino_ota` / `ota_no_arduino_ota` differ). It prints one PASS/FAIL
line per scenario and exits non-zero if any scenario fails (about 40 s in total). Manual use:

    g++ -std=gnu++17 -O1 -w -I tests/host/sim/shim -o /tmp/harness tests/host/sim/harness.cpp
    /tmp/harness                # all scenarios          /tmp/harness list        # names + one-line description
    /tmp/harness <scenario>     # one, verbose (QUIET=1: only failures)
    /tmp/harness exp <name>     # diagnostic experiment, prints traces, no verdict (sizes | unplug | crank | asym)

`-w`: the firmware and the Arduino shims are compiled as one host translation unit; the firmware's own warnings are
checked by the ESP32 build (`arduino-cli compile --warnings all`).

## Files

| file | content |
|---|---|
| `harness.cpp` | shim globals, engine/RPM pin model, UART timing model, SD writer task runner, helpers, scenario table, runner |
| `max31855_model.inc` | pin-level MAX31855 driven by the firmware's own bit-bang (protocol violations counted) |
| `scenarios_safety.inc` | boot order, hooks, task WDT, supervisor, trips, latch/ack, estop hold, purge, button, one EV line per estop |
| `scenarios_telemetry.inc` | WEB_DATA / status / CONFIG_DATA grammar and single writes, BUILD, SD logging, WiFi time-out, help/showcfg |
| `scenarios_cmd.inc` | serial framing (CRC, STOP commands), RX limits, link watchdog, refusals, NVS/SD config, WiFi secret, esccal |
| `scenarios_ota.inc` | HTTPS OTA check / confirm against a scripted server (`https://ecu.example` only), ArduinoOTA build switch |
| `scenarios_egt.inc` | EGT frames, faults, glitches, E02 / E03, refusals, purge with EGT invalid, noise |
| `scenarios_rpm.inc` | RPM measurement, E06 / E07 / W07 / W08, noise, storms, start interlock, UART cadence |
| `scenarios_serial.inc` | serial back-pressure: pasted bursts, deadlines during a burst, dashboard sequences, STOP-line order, button in the supervisor tick |
| `scenarios_button.inc` | E-stop button: presses with loop gaps and stalls (fixed cases and a 3000-case random sweep against a reference model), one report per press, 3 s hold, two-core orders, interference trains, accepted residual |
| `scenarios_estop.inc` | E-STOP decision table, purge-speed raise, link loss while latched, alloff warning |
| `experiments.inc` | diagnostics without verdict |
| `shim/` | Arduino / ESP-IDF / FreeRTOS / SD / NVS / WiFi / HTTP stand-ins (below) |

Every scenario runs in its own `fork()`ed process, so all firmware globals start fresh. `subCase()` forks again for
independent sub-cases; `rebootKeep()` (telemetry) runs a "boot" in a child and copies NVS and the SD card contents back,
so a following boot sees them (reboot persistence). After every scenario the runner also checks the MAX31855 protocol
(0 violations, pins idle), the RPM spinlock use (0 violations) and that the RPM interrupt was attached once (CHANGE,
GPIO33).

No scenario names a firmware version: every printed `VER=` field has to equal the version the sketch defines
(`ECU_FW_VERSION`; `FW_VER` / `FW_VER_RE` in `harness.cpp`), and a `static_assert` keeps its form `X.Y`. The suite
therefore passes unchanged after the version bump of the CI.

## What is simulated

- Time: 32-bit `micros()`/`millis()` that wrap like the target. `runMs()` calls `loop()` every 250 us of simulated time;
  `stallMs()` advances time without `loop()` (a stalled loop task). esp_timer callbacks (supervisor) fire at their
  period, also during stalls; a callback that calls `delayMicroseconds()` (the supervisor's spread button reads)
  advances time itself, and other timers (for example `btnPulses()`, microsecond button-input edges) fire in between.
  Scenario hooks: `simPinReadHook` (an input level as a function of time, read by every `digitalRead()`),
  `simPinWriteHook` (after every GPIO write), `simPwmWriteHook` (before and after every LEDC duty write),
  `simSerAvailHook` (at the start of every `Serial.available()` call, e.g. before `processSerialRx()` reads a command
  line) and `simTimerNow` (the timer whose callback is running) - used to run one loop pass in the middle of a
  supervisor tick, or a supervisor tick in the middle of a loop pass (the two cores in a chosen order). Every scenario
  and every sub-case runs in its own forked process, so a hook set in one never reaches another.
  Task WDT: the subscribed loop task not fed for the configured time -> simulated panic (panic hook called).
- Outputs: pad model per pin (GPIO or LEDC route, LEDC duty kept across `ledcAttach` like core 3.x), register writes
  (`W1TC/W1TS`, brown-out register), ordered event log for "what happened first in setup()" checks.
- RPM sensor (GPIO33): shaft pulses (true RPM function, ppr, duty, pulse loss, custom pulse shapes) XOR asynchronous
  noise; the firmware's real CHANGE ISR runs 2 us after a pin change (one pending status like the hardware, 3 us
  service time stretching the loop pass); `gpio_intr_disable/enable` modelled.
- EGT: MAX31855 at pin level (`max31855_model.inc`): conversions, 100 ms conversion time, fault bits, exact words.
- Serial: RX byte queue; TX collected into lines; every write call can be recorded (`simTxChunkLog`) to prove that a
  line is one write. Optional UART timing model (`simTxUsPerByte` > 0, `SIM_UART_ALL=1` switches it on for every
  scenario): the TX ring of core 3.3.11 / IDF 5.5 (no-split ring buffer of the configured size): every write call
  queues a 12 B event item plus data items of at most (size/2 - 8) B, each with an 8 B header, padded to 4 B, an item
  that does not fit at the end of the ring wraps to its start; an item is freed when its last byte has moved into the
  128 B FIFO; bytes leave at the baud rate. A write that does not fit blocks the loop (`simTxMaxBlockUs` = longest
  wait). `availableForWrite()` follows the driver formula on the real ring positions (empty ring: size - 28; else each
  contiguous free chunk (chunk - 8) & ~3, at most 2040, summed, minus 20; <= 0: free FIFO bytes); `SIM_UART_CAP=1`
  caps it at 2020 whenever the ring is not empty (worst case).
- SD card: in-memory files; mount model like core 3.3.11 (`begin()` is a no-op while a mount is registered, `end()`
  releases it); card pulled (`sdCardPresent = false`) or refusing writes (`simSdWriteFail`); `exists()/begin()/end()`
  counted. The SD writer task (Core 0 on the target) runs between loop passes through the firmware's own
  `sdTaskStep()`, honouring the sleep time it returns; `simSdTaskOff` starves it (queue fills). Any serial print from
  inside the task is counted (`simSdTaskPrints`, must stay 0).
- FreeRTOS: bounded queue with item copies (`sdQueueLines` records every accepted row), mutex always granted, task
  creation recorded.
- NVS: map of raw bytes per key (scenarios plant NaN, out-of-range values, old URLs; `nvsWrites` counted).
- WiFi: never associates unless a scenario sets `WiFi.st = WL_CONNECTED`; `localIP()` 192.168.1.77 while connected;
  begin/mode/scan/persistent/disconnect calls and arguments recorded.
- HTTP(S): scripted answers per GET (status, headers, size, first byte, MD5 check), TLS client settings, redirect mode,
  HTTPUpdate model of core 3.3.11; `ESP.getSketchMD5()` = `0123456789abcdef...` (BUILD `01234567`), calls counted
  together with whether every output was safe at that moment.
- `String`: every construction counted (`simStringCtors`) to prove periodic paths allocate none.

## Requirement coverage (fixed-firmware behaviour)

| requirement | scenarios |
|---|---|
| outputs safe first at boot, hooks, task WDT on the loop task only, supervisor | `safety_boot_safe_first`, `safety_boot_report`, `safety_hooks`, `safety_twdt_panic`, `safety_supervisor_*` |
| one EV line per E-stop; SD row with cause and outputs before the cut (A1) | `safety_estop_single_ev`, `tel_estop_rows`, `safety_button` |
| WEB_DATA / CONFIG_DATA / status one write each, strict grammar; WIFI=CONNECTING ends after 20 s (A2) | `tel_single_write`, `tel_config_build`, `cmd_getcfg_boot`, `tel_wifi_timeout`, `tel_tail` |
| SD: EVENT priority, drop counter, re-mount every 10 s, truthful `SD=`; log index in NVS (A3) | `tel_sd_priority`, `tel_sd_remount`, `tel_logidx`, `tel_event_rows` |
| BUILD id in EV:BOOT / CONFIG_DATA / status / showcfg, MD5 read once with outputs safe (A4) | `tel_config_build`, `safety_boot_report` |
| start interlock: no fuel + ignition into a stationary engine (A5, A11c) | `rpm_a5`, `rpm_tone_rest`, `rpm_reboot_at_speed` |
| task WDT idle mask 0 (A6) | `safety_boot_report`, `safety_twdt_panic`, `ota_block_wdt` |
| OTA never follows redirects; REDIRECT / NOT_FIRMWARE errors (A9) | `ota_check_answers`, `ota_update`, `ota_https_verified` |
| RPM: AMBIG / UNTRUSTED, W08 rate limits, E06 on every VALID value and on AMBIG candidates, E07 qualification and fast rule, W07 not suppressed, SD rpm columns, effective RPM_FILTER, EV:TRIP2, storm guard (A11 a..h) | `rpm_asym_ppr2`, `rpm_tone_rest`, `rpm_tone_e06`, `rpm_reboot_at_speed`, `rpm_e06_*`, `rpm_unplugged`, `rpm_duty10`, `rpm_never_qualified`, `rpm_telemetry_truth`, `rpm_rpmfilter_clamp`, `rpm_trip2`, `rpm_storm` |
| esccal: E03 / E06 / E07 / W07 / W08 treat fuel as off, E02 stays active (A12) | `rpm_esccal`, `egt_e03`, `cmd_esccal` |
| EGT: E03 on a flapping sensor, E02 2-of-3, `egt.ok` age 600 ms, PEGT = EGT without gradient, report shows the trip sample (A13) | `egt_e03`, `egt_e02_alternating`, `egt_e02_ramp`, `egt_frames`, `egt_boot`, `egt_glitch` |
| E-STOP table: thermal reason -> purge (running starter below 1300 us raised), cold / never energised -> EV:A04, operator keeps a running starter, automatic cause bounds it; link loss while latched arms the purge timer; alloff warning (A14 a, e) | `safety_estop_table`, `safety_estop_raise`, `safety_trip2_e04_purge`, `safety_alloff_warning`, `safety_purge`, `safety_purge_cancel`, `egt_estop_purge` |
| serial output never blocks loop(): non-STOP lines refused BUSY without room, STOP lines always run outputs first, one write per reply, quiet stale/noise drops, dashboard sequences never refused (A14 b) | `ser_burst`, `ser_deadlines`, `ser_dash_seq`, `ser_stop_lines`, `rpm_cadence`, `tel_help_cfg` |
| button sampled in the supervisor tick whatever loop() does: two consecutive LOW samples cut fuel/igniter, a sample is 4 reads at 0 / 60 / 99 / 177 us (all LOW), a press is never later than the supervisor alone; one E-STOP report per physical press (also when the next loop pass comes late, or when the cut switched off a command handled in the pass in which the debounce accepts the press), the 3 s hold of a press the supervisor reported timed from its cut, a new press after a release (seen by loop() or a supervisor sample) is a new report; no phantom 3 s hold; the supervisor's cut (button or loop stall) and the loop's output writes in every order: the cut outputs end off (A14 c) | `safety_button_supervisor`, `safety_button_interference`, `button_press_gaps`, `button_press_sweep`, `button_hold`, `button_race`, `button_interference`, `button_residual` |
| E03 without a confirmed sample `FAULT=UNCONFIRMED` (A14 d), purge decided as EGT invalid; STOP after the last control byte, else before the first one (A14 k) | `egt_e03_unconfirmed`, `egt_e03_unconfirmed_purge`, `cmd_rx_rescue`, `cmd_rx_limits` |
| STOP floods (`off` x3000, `estop` / `alloff` x1500 on fuel): longest write <= 3 ms, loop pass <= 5 ms, RPM service gap <= 10 ms; floods of different STOP lines: outputs off after the first line, loop pass <= 60 ms | `ser_burst`, `ser_stop_mixed` |
| HTTP OTA: no default URL (the earlier repository default file cleared once per device and when an imported file sets it, a URL set by the operator kept), automatic check only cold + stopped after a power-on / software reset, no x-MD5 -> `NO_MD5` on the automatic check, the checked MD5 bound to the confirm (`CHANGED`, `NO_MD5`), URL change cancels the window, truthful error tokens, a silent download ends in bounded time (A14 f) | `ota_url_typo`, `ota_auto_check`, `ota_refusals`, `ota_update`, `ota_update_unverified`, `ota_pending_window`, `ota_stall` |
| WiFi: `%XX` SSID encoding in one WIFISCAN write, connected line on every association, driver retries off after the connect time-out; bench build: energising commands refused `OTA_BUSY` during an upload (A14 g, j) | `wifi_scan`, `wifi_connect`, `ota_arduino_ota` |
| SD: re-mount continues only in this boot's file, another card -> new file + header, every name used -> separator + header; refusal rows rate-limited with a `REPEAT=` row; the last 4 queue slots for trip / E-STOP / ACK / BOOT rows (A14 i) | `tel_sd_swap`, `tel_logidx`, `tel_refuse_flood`, `tel_sd_priority` |
| recorded bench interference: never a trusted value at rest, W08, E06 with fuel above the limit, E06 SD row carries `RNOISE=` | `rpm_tone_recorded` |

The module test suites `tests/host/rpm` and `tests/host/egt` test `RpmV2.h` and `EgtGuard.h` alone in more depth.

## Adding a scenario

1. Write `static void sc_<topic>_<name>()` in the matching `scenarios_<topic>.inc`: `boot()`, drive inputs (`cmd()`,
   `sendRaw()`, `simEgtC`, `engStart()`/`engTo()`, `sdCardPresent`, `WiFi.st`, `answer()` ...), advance time with
   `runMs()`, check with `CHECK(cond, "printf-style text", ...)`. Line helpers: `lines`, `since()`, `countSince()`,
   `hasLine()`, `lastWebData()`, `webField()`, `sdEventsContaining()`.
2. Add `{"<topic>_<name>", sc_<topic>_<name>, "one-line description"}` to `scenarios[]` in `harness.cpp`.
3. `tests/host/sim/run.sh <topic>_<name>` (verbose), then the whole suite.

A scenario must not need the network or real files: everything goes through the shims (`https://ecu.example` for
HTTP). Keep an expected text exact when the dashboard parses it.

## Limits

- Single-threaded: the esp_timer callback and the SD task run between `loop()` passes or during injected stalls, never
  in the middle of a statement (except the chosen orders of `button_race`, which run one loop pass at an output write
  inside a supervisor tick, or a supervisor tick inside a loop pass: at the serial read, at the button read, or inside
  applyOutputs() at an output write); the real cross-core interleaving (Core-0 prints, mutex contention) is not
  exercised.
- No time cost for NVS, SD, WiFi or HTTP calls; blocking calls are injected explicitly (`simHttpGetHook`, `stallMs`).
  Serial costs time only with the UART model. Each RPM ISR run costs the loop 3 us.
- LEDC period quantisation is not modelled; the ESC PWM is checked as pulse widths on the pad model only.
- The real IDF panic path (core dump, reboot) is not modelled; only the hook and what it writes are checked.
- SD: one card size, no FAT behaviour (directory limits, fragmentation, write latency); a card is either good, absent
  or refusing every write.
- Hardware facts (ESC arming, MAX31855 noise on the real wiring, brown-out, DTR/RTS resets by the USB serial port)
  need bench tests on the real ECU.
- E-stop button, accepted residual (pinned by `button_residual`, not a goal): interference that holds the button input
  LOW over two consecutive supervisor samples (all 4 reads of each, 50 ms apart; for example 500 us LOW every 9970 us,
  in step with the tick) is a press for the supervisor and stops the engine (one E-STOP report, the purge runs, no
  ALL-OFF). A single LOW pulse shorter than 177 us never makes a LOW sample, nor do spike trains with a LOW duty of
  10 % (periods 20.8 us .. 1 ms tested, `button_interference`). Remedy on the hardware:
  an RC filter on the button input. The loop debounce (one read per pass, 30 ms) can alias with periodic interference
  at slow loop passes; that path is unchanged.
