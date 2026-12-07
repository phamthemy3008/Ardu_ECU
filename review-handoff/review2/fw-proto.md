# Review round 2 - dimension fw-proto (serial protocol + configuration)

Tree reviewed: /home/user/Ardu_ECU working tree (HEAD c293472, `git status` clean - everything committed), firmware sha256
ECU_ManualV1.ino 4f570a23.., RpmV2.h 7e5db8d3.., EgtGuard.h 7fb0d2bf...
Work dir: SCR/fix/review2/work/fw-proto/ (copy of the repo layout
`repo/PROJECT_CURRENT/Firmware/ECU_ManualV1` + `repo/tests/host/sim`; my scenarios in `repo/tests/host/sim/scenarios_review.inc`).

## Plan (checks I intend to run)
1. RX framing by code reading + sim: 255-char limit, overflow, 250 ms partial line, CR/LF, non-printable bytes, STOP rescue.
2. CRC rules, checksum-mode expiry, STOP always accepted (garbage prefix, wrong CRC, checksum mode, stale).
3. Echo / password masking (every echo path, refusal paths, SD rows).
4. Strict number parsing (int + float), argument case preservation.
5. Refusal matrix: every command x {idle, starter only, fuel on, latched, hold, EGT invalid, esccal} driven in the sim,
   compared with SPEC 1.2 (+ A5/A11c/A12 and the authors' deviations).
6. hb / link watchdog: arm, feed, time-out action, disarm, linktimeout 0, change while armed.
7. Deferred NVS writes, validateConfig on NVS / SD / setters, loadcfg / savecfg semantics, password never on SD.
8. esccal guards.
9. Fuzz in the sim: random bytes, long lines, split frames, mixed CRC, bursts after a stall; assert no crash, no
   energising from a non-exact line, STOP always honoured.
10. Lead question (a): worst-case time loop() spends in serial writes (core 3.3.11 UART driver), effect on every
    protection deadline, bounded fix.
11. Lead question (h): SD logging (no card at boot, 1000 slots full) - data loss / mixing; consumers.

## Findings
(filled in below as they are confirmed)

### Tools / experiments (all in the work dir, nothing written to the repository)
- `build/harness` = repo sim + `scenarios_review.inc` (+ a scan-result hook in my copy of `shim/WiFi.h`):
  `exp rv_burst` (env BURST, N, STATE=fuel|purge|idle, CSUM, ESTOP, BUTTON, OVERSPEED, OSJUMP), `exp rv_matrix`,
  `exp rv_fuzz` (SEED, UNITS), `exp rv_cfgmax`, `exp rv_scan_inject`, `exp rv_stop_merge`.
  Build: `cd <work>; g++ -std=gnu++17 -O1 -w -I repo/tests/host/sim/shim -o build/harness repo/tests/host/sim/harness.cpp`
- `build/harness_fix` = the same scenarios against `fix/` = the firmware with my prototype fix for fw-proto-1
  (`build/prototype_fix.diff`, 12 lines in rxDispatch/processSerialRx).
- Baseline: the repo sim scenarios `cmd_*`, `tel_help_cfg`, `tel_wifi_timeout`, `tel_sd_*` all PASS on the reviewed tree.

---------------------------------------------------------------------------------------------------------------------

## fw-proto-1 (HIGH, confidence high) - lead question (a): RX is drained without bound in one loop() pass and every
## reply blocks on the 115200-baud UART: a pasted burst stalls loop() for seconds (E05 false trip, task-WDT reboot,
## hardware button / serial STOP / E06 / E02 / E03 / E07 / link watchdog blind for the whole stall)

Code: `processSerialRx()` ECU_ManualV1.ino:510-520 (`while (Serial.available())` dispatches every complete line in the
same pass), every reply is a blocking `Serial.print*` (rxEcho :455, refuse :1501, showCfg :1875-1888, printStatus,
printRpmDetail, printSdStatus, "Unknown command" :2270). Only `help` got a guard (:1731-1734), and that guard still
prints echo + busy line per pasted `help`.

Core 3.3.11 facts (cores/esp32/HardwareSerial.cpp:586 -> esp32-hal-uart.c:1771 `uartWriteBuf` -> `uart_write_bytes`):
the IDF driver copies into a RINGBUF_TYPE_NOSPLIT TX ring with `portMAX_DELAY`, i.e. a write blocks until the bytes are
queued. No hardware flow control is configured (Serial.begin default), so the ring drains at 11,520 B/s whatever the
host does: "USB bridge not read by the host" and "cable unplugged" (bus-powered bridge unpowered) do NOT make it worse -
the bound is always (bytes written in the pass - ring capacity) / 11,520 B/s. `availableForWrite()`
(esp32-hal-uart.c:1673) returns `uart_get_tx_buffer_free_size()` - per driver/uart.h:607 "the tight conservative bound
for NOSPLIT ring buffer overall enqueueable payload across up to two chunks" - and, when that is 0 (ring full), the free
HW FIFO count (0..128): a test `availableForWrite() > 0` would be wrong, the `help` guard (compares with 1.45 kB) is not.
Each `Serial.print` is one ring item plus one event item (8-byte headers, 4-byte alignment), so the many small prints
of showcfg / refuse / rxEcho fill the real ring with fewer data bytes than the sim's data-only model: the sim numbers
below are a LOWER bound (by up to ~0.35 s).

Measurement (sim UART model 115,200 Bd, ring 4096 + 128 FIFO; engine at 140k on fuel unless stated; burst = what the
RX ring holds, <= 1152 B; `STATE=..` env of `exp rv_burst`):

| burst (pasted lines) | input | longest loop() pass | consequence |
|---|---|---|---|
| 25 x `showcfg` | 200 B | 931 ms | supervisor cut at 829 ms -> ERR:E05, engine shut down |
| 20 x `showcfg` | 160 B | 677 ms | no trip, RPM service gap 649 ms (E06 fast path blind) |
| 300 x `x` (any unknown word) | 600 B | 885 ms | E05 |
| 576 x `x` | 1152 B | 2014 ms | E05 |
| 230 x `help` (guarded) | 1150 B | 1243 ms | E05 - the help guard does not bound the burst |
| 164 x `status` / 164 x `getcfg` / 115 x `rpmdetail` / 128 x `sdstatus` | ~1150 B | 3215 / 4932 / 3797 / 2431 ms | E05 |
| 144 x `showcfg` | 1152 B | 6977 ms | E05 |
| 170 x `cfg`, STATE=purge (fuel off, cooling starter on) | 680 B | 8234 ms | task-WDT panic at 8000 ms -> panic hook drives every pad low -> reboot: the COOLING PURGE of a hot engine is lost |
| 288 x `cfg`, fuel on | 1152 B | 14189 ms (panic at 8000) | supervisor cut at 829 ms (E05 never printed), then task-WDT reboot |
| 576 x `x` in checksum mode (dashboard connected -> NOISE echo only) | 1152 B | 911 ms | E05 |
| 115 x `pump 2500` (RANGE refusals) | 1150 B | 143 ms | refusal lines alone are cheap (ratio 5:1) |
| 96 x `wifi status` | 1152 B | 42 ms | - |

Effect on every protection deadline (same runs):
- E06 window and fast path: blind for the whole stall (RPM service gap = stall). OVERSPEED run (engine at 157.5k, ramp
  25k RPM/s, true limit crossed 100 ms into a `showcfg` burst): no ERR:E06 at all; fuel cut only by the supervisor at
  804 ms (rotor ~176k by then) and reported as E05 - the over-speed is never reported.
  `OVERSPEED=1 OSJUMP=1 BURST=showcfg ./build/harness exp rv_burst`.
- E02 / E03 / E07: not evaluated during the stall; the only bound is the supervisor (fuel/igniter cut at 800-850 ms).
- Serial STOP: executed after every line queued before it (estop appended to 143 x showcfg: EV line at 6930 ms).
- Hardware button: polled only by loop() - press at the start of a 576 x `x` burst in the purge state handled at
  2044 ms (normal: 30 ms debounce). In the 288 x `cfg` purge run it is never handled before the reboot.
- esp_timer supervisor: works (fuel/igniter cut at ~0.8 s), starter untouched (by design), latch E05 only after the
  stall ends; a burst > 8 s ends in a reboot instead.
- Task WDT: one loop pass > 8 s -> panic -> reboot (EV:BOOT|RST=TASK_WDT), all outputs off incl. the purge starter.
- Link watchdog: not evaluated during the stall (and the buffered `hb` lines refresh it afterwards).

Trigger: a burst of lines on the serial port - pasting a command list into a serial terminal (Arduino monitor, PuTTY)
during bench work. The dashboard itself cannot produce it (sendCmd collapses a paste into one <= 250-char line and
writes one command at a time), and while a terminal holds the port the dashboard is not connected (so the operator's
only serial STOP is queued behind the burst).

Bounded fix (prototype, `build/prototype_fix.diff`, measured): in `rxDispatch()` before echo/dispatch:
`txBusy = Serial.availableForWrite() < 1536` (largest reply ~700 B); when busy a non-STOP line is not executed but
counted (`rxBusyDropped`), a STOP line runs without its echo (its EV line confirms it); NOISE echoes are counted
instead of printed when busy; at the end of `processSerialRx()` one summary line `-> [RX BUSY DROPPED] <n> lines` when
there is room again. ERR:/EV: lines are never dropped (a dropped non-STOP line produces none; STOP and trip lines are
still written, and the reserve guarantees they fit). Results with the same bursts (`build/harness_fix exp rv_burst`):
longest loop pass 0.1 ms for every burst above (cfg, showcfg, x, status, help; fuel and purge state), no E05, no panic,
estop at the end of a 143 x showcfg burst executed at 0.0 ms, button press at 29.5 ms, OVERSPEED run ERR:E06 33 ms after
the crossing. The full repo sim on the prototype: 89/91 PASS; the 2 FAILs (tel_help_cfg, rpm_cadence sub-case) only
expect the old `help: serial output busy` line, which the prototype replaces by the summary line.
(Alternative/complement: process at most N lines per pass; not sufficient alone because a STOP then waits behind the
burst and the 1 kB RX ring overflows.)

---------------------------------------------------------------------------------------------------------------------

## fw-proto-2 (LOW-MEDIUM, confidence high) - WIFISCAN prints raw SSIDs: a nearby access point can inject complete
## protocol lines (ERR:E06.., EV:BOOT.., CONFIG_DATA..) into the ECU -> dashboard stream

Code: loop() ECU_ManualV1.ino:2420-2429 `Serial.print(WiFi.SSID(i))` - SSIDs are 0..32 arbitrary octets
(core WiFiScan returns `String((char*)ssid)`), '\n', '\r', '|' and ',' are printed as they are. The dashboard splits the
stream on '\n' and routes each line by prefix (index.html:2351-2400: `checkStopConfirm`, `/^(ERR|EV):/`,
`CONFIG_DATA|`, `EV:BOOT|`). CONFIG_DATA/WIFI_SSID are sanitised (cfgFieldCopy), the scan line is not.
Experiment (`exp rv_scan_inject`, scan results with SSIDs "\nEV:BOOT|RST=PANIC|PROTO=2\n" (28 B),
"x\nERR:E06|RPM=999|LIMIT=1\n" (26 B), "\nCONFIG_DATA|MAX_RPM=250000\n" (28 B)) - ECU output:
```
WIFISCAN: HomeNet,-50,OPEN|
EV:BOOT|RST=PANIC|PROTO=2
,-50,OPEN|x
ERR:E06|RPM=999|LIMIT=1
,-50,OPEN|
CONFIG_DATA|MAX_RPM=250000
```
Consequence: the dashboard shows a false "ECU rebooted abnormally" banner / a false trip / a configuration the ECU does
not have (MAX_RPM shown as 250000 while the ECU still uses its own limit), and a line `-> [RX OK]: estop` or `EV:A04`
would satisfy `checkStopConfirm` for a pending STOP. `wifi scan` is refused while live, but the results print up to
10 s later, possibly while the engine runs. Needs an attacker in radio range and an operator scan -> low-medium.
Fix: build the WIFISCAN line in one buffer with SSIDs passed through the cfgFieldCopy rule ('|', ',', non-printable ->
'?'), one Serial.write.

---------------------------------------------------------------------------------------------------------------------

## fw-proto-3 (LOW, confidence high) - STOP rescue is skipped when the merged prefix is a known command that was
## refused: "pump 1500<ctl>estop" loses the estop, "status<ctl>estop" runs it

Code: rxLine() ECU_ManualV1.ino:498-500 - the rescue (text after the last non-printable byte, STOP only) runs only when
`rxDispatch()` returned false, and rxDispatch returns `!cmdWasUnknown` (:481), i.e. TRUE for a refused command.
The non-printable byte is dropped from rxBuf (:517), so a lost/corrupted '\n' between two plain lines glues them.
Experiment `exp rv_stop_merge` (plain mode, engine on starter + valve1 + pump 1200):
```
'pump 1500\x01estop'            -> -> [RX Received]: pump 1500estop / ERR:REFUSED|RANGE|pump      (estop NOT run, valve1=1)
'starter 1400\x02off'           -> ERR:REFUSED|RANGE|starter                                       (off NOT run)
'set pegtmax 750\x03valve1 off' -> ERR:REFUSED|RANGE|set pegtmax                                   (valve1 off NOT run)
'status\x01estop'               -> Unknown command / -> [RX Received]: estop / EV:A03|START=1300   (run)
```
Only plain (non-CRC) lines are affected: with the dashboard's CRC the merged line fails the CRC and the rescue runs.
Also (by design of the 250 ms rule, not counted as a finding): a printable partial line < 250 ms old swallows the next
STOP ("pump 13" + "estop" -> `pump 13estop` RANGE); the dashboard's 300 ms STOP retry covers it, a terminal does not.
Fix: when the line contained a non-printable byte, never execute it as a non-STOP command (SPEC 1.1 "printable ASCII
only"): try the stripped line as STOP only, then the segment after the last non-printable byte as STOP only.

---------------------------------------------------------------------------------------------------------------------

## fw-proto-4 (LOW, confidence high) - lead question (h): SD logging gaps (no card at boot; 1000 names used)
- No card at boot: `initSdLogging()` (:1312-1344) returns with `sdQueue == NULL`; nothing retries; only `set sdlog on`
  (refused while live, :2000-2005) starts it. A card inserted later is not used for the whole run unless the operator
  reads `SD=-` and sends the command with the engine stopped -> trip/estop EVENT rows of that run are lost (the dashboard
  session log keeps the console lines). Visible: telemetry `SD=-`, boot line `SD LOG: card not available...`,
  sdstatus hint. Acceptable as documented deviation D2; improvement: start the SD task anyway in state FAIL (it already
  re-mounts every 10 s on Core 0) and defer the NVS `logidx` write until not live.
- All 1000 names used: `sdPickLogSlot` -> -1 -> every later boot appends to `/ECU999.CSV` without a header (:1326-1328),
  `logidx` stays 0 (only written when slot >= 0), so from then on ALL sessions are concatenated in one file; boundaries
  only via the `BOOT SD_LOG_READY (slots full)` EVENT row and `ms` restarting; the warning is one serial line at boot and
  telemetry keeps `SD=OK`. If ECU999.CSV came from the old firmware (old 18-column header
  `ms,type,mode,stage,...` as in LogFileFromSD/) the new 15-column rows land under a wrong header. With one new file per
  boot and 273 files already on the owner's card this is reachable.
- Consumers: no tool in the repository reads SD CSV files - the dashboard has no CSV import (its only file inputs are
  `.bin`; index.html:623, 893) and `/api/analyze-logs` receives the dashboard's console/telemetry lines, not SD files
  (index.html:3884-3930, server.js:641-659). So the mixing only hurts manual analysis; no data is lost.
- Suggested: when every slot is used, reuse the slot after `logidx` (overwrite the oldest, header first) and show
  `SD=FULL`-like state or at least an EV line the dashboard displays.

---------------------------------------------------------------------------------------------------------------------

## Checks that passed (evidence)
- Refusal matrix (`exp rv_matrix`, 63 commands x 7 states idle / starter / fuel / latched / hold / EGT invalid / esccal,
  `matrix.txt`): every reply equals SPEC 1.2 + A5/A11c + A12 except the documented deviations (F4 D1 `set ota off`/
  `ota cancel` not refused live, F4 D2 lowering a running pump with EGT invalid allowed, `set ota on|off` -> DISABLED,
  esccal refusals use ENGINE_LIVE). TRIP_LATCHED / ESTOP_HOLD refuse exactly pump>1000, valve1/2 on, ign on,
  esccal start; starter never refused by latch/hold; limit setters applied live with CONFIG_DATA and no NVS write
  (written after the engine stops); every STOP cancels esccal first; ack refused with fuel on.
- Fuzz (`exp rv_fuzz`, 6 seeds x 5000 units: random byte replace/insert/delete of energising commands with/without CRC,
  random binary up to 600 B, > 255-char lines, split frames with < 250 ms gaps, 1/3 of the units in checksum mode, 10 STOP
  forms incl. upper case, wrong CRC, garbage + non-printable prefix, CR LF): no crash, 0 outputs energised by a line that
  is not an exact valid command, 0 STOPs missed. Lines that only contain inserted non-printable bytes are executed after
  stripping (~6 %, by design F4; with CRC this is the intended text).
- CRC / checksum mode / 255 limit / partial line / CR LF / hb silent: repo scenarios cmd_* pass; code read
  (rxDispatch :459-482, processSerialRx :505-522); wrap-safe expiry in processSerialRx :506.
- Echo masking: every echo path goes through rxEcho (OK / Received / NOISE / STALE); quoted SSID, unterminated quote,
  upper case, CRC'd lines masked (`exp rv_cfgmax`: `set wifi "My Net" ****`). Password absent from SD rows, SD export
  (saveConfigToSd :789-802), CONFIG_DATA, showcfg. (A mistyped command such as `set wif Net pw` or a TAB instead of the
  space is echoed unmasked - not a `set wifi` command, no finding.)
- Strict numbers: parseIntStrict (<= 9 digits, sign) / parseFloatStrict (charset + strtof + isfinite) reject nan/inf/
  hex/trailing garbage/empty; all setters + SD import use them; ranges as SPEC.
- CONFIG_DATA worst case (32-char SSID, 191-char URL, all max values): 462 B incl. CRLF in one write (buffer 512).
- validateConfig on NVS load (+ write-back of repaired values), SD import, every setter; NaN/inf/out-of-range -> default
  + notice; pump=/start= in the file ignored; loadcfg/savecfg refused live.
- Deferred NVS: limit setters live -> RAM + CONFIG_DATA, NVS write only when !engineLive() (also after the purge),
  max 1/s (cmd_deferred_nvs passes; matrix shows no `NVS: Saved` line in live states).
- Link watchdog: arm on first hb, fed by hb and CRC lines, E04 only when something runs, disarm in every case,
  linktimeout 0 disarms, wrap (cmd_link_*, cmd_wrap pass).
