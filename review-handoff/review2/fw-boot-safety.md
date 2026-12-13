# Review round 2 - dimension fw-boot-safety (firmware hard-safety core)

Reviewer work dir: SCR/fix/review2/work/fw-boot-safety/
Tree reviewed: working tree of /home/user/Ardu_ECU (ECU_ManualV1.ino sha256 4f570a23.., RpmV2.h 7e5db8d3.., EgtGuard.h 7fb0d2bf..).
ELF used for disassembly: copy of review2/work/fw-rpm/build/ECU_ManualV1.ino.elf (built from the identical sources,
core 3.3.11) -> work/fw-boot-safety/elf/.

## Planned checks
C1  Output-write census: every statement that changes pumpUs / pumpTargetUs / startUs / startTargetUs / valve1Cmd /
    valve2Cmd / ignCmd or calls escWriteUs / ledcWrite / digitalWrite on an output pin, with its guard.
C2  setup() ordering after a CPU-only reset (GPIO/LEDC energised), ledcAttach behaviour (core 3.3.11 source).
C3  Panic hook: is the core wrapper linked and reached on every panic path (exception, abort, task WDT, int WDT)?
    Brown-out path (IDF 5.5 ISR) and esp_restart() path (shutdown handler).
C4  Supervisor (esp_timer, CPU0): missed stall, false trip, cross-core races, loop() undoing the cut.
C5  Task WDT configuration (reconfigure semantics, idle mask 0) and every blocking call reachable while live.
C6  Common trip function / latch / ack / E-stop hold.
C7  emergencyStop / allOff / purge state machine (fail-closed, auto-stop, time-outs, operator override).
C8  Button handling (debounce, short/long press), applyOutputs.
C9  millis() wrap: whole-firmware sim with the clock started just before the 32-bit ms wrap.
C10 Lead question (a): blocking serial output - core 3.3.11 HardwareSerial/UART driver semantics, availableForWrite(),
    sim measurement of the worst-case time loop() spends in a serial write and the effect on every deadline.
C11 Lead question (g): which operator actions / automatic causes end in alloff (no purge) vs estop (purge).

## Results
(filled in below as the checks run)

### Experiment harness
Copy of tests/host/sim + firmware under work/fw-boot-safety/repo/ (layout kept), extra scenario file
`work/fw-boot-safety/repo/tests/host/sim/review_boot.inc` (registered as rv_* in the copied harness.cpp).
Build: `cd work/fw-boot-safety/repo/tests/host/sim && g++ -std=gnu++17 -O1 -w -I shim -o ../../../../harness harness.cpp`
Run:   `cd work/fw-boot-safety && QUIET=1 ./harness rv_burst` (rv_burst_purge, rv_burst_deadlines, rv_burst_refusals,
rv_wrap, rv_button_hold_hot).
RX model added for the experiments: pasted bytes arrive at 115200 baud (one per 86.8 us) into a 1024+128 B ring
(overflow counted); TX: the repository's UART model (simTxUsPerByte = 1e6/11520, ring = 4096 + 128 B FIFO, payload
only - the real NOSPLIT ring also stores an 8 B header per item and an extra event item per write, so the real ring
holds LESS and blocks EARLIER than the model: every number below is a lower bound).

### C1 Output-write census (ECU_ManualV1.ino)
| writer (line) | what | guard | verdict |
|---|---|---|---|
| setup 2282-2291, 2323-2326 | all outputs LOW / 1000 us | first statements | ok |
| ecuOutputsSafeRegs 1572-1580 (panic/shutdown hooks, setup) | W1TC + pads to GPIO | IRAM only (nm/objdump: 0x40081490, calls only esp_rom_gpio_connect_out_signal @0x4008287c IRAM) | ok |
| supervisorTick 1593-1594 | valves/IGN LOW, pump 1000 | only writes safe values | ok |
| applyOutputs 1364-1380 | the only path from the *Cmd/*Us variables to the pads | supTrip forces fuel/IGN off | ok |
| updateRamps 334-361 | pumpUs/startUs follow the targets | targets raised only by the commands below | ok |
| `pump <us>` 2178 | pump target up | RANGE, refuseDuringCal, refuseEnergise (latch+hold), EGT_INVALID (raise), E01 (no valve), A5 | ok |
| `ign on` 2193 | IGN | refuseDuringCal, refuseEnergise, A5 | ok |
| `valve1/2 on` 2196/2209 | valves | refuseDuringCal, refuseEnergise, EGT_INVALID | ok |
| `esccal start` 2225 -> escCalBegin 1541 / updateEscCal 1561 | both ESC 2000 us | refuseEnergise + refuseLive; valves/IGN forced off; supTrip guard still forces pump 1000 | ok |
| `starter <us>` 2142, purge 1405 | starter only | never refused by latch/hold (SPEC) | ok |
| `set pumpramp off` 1994 / `set starterramp off` 1996 | jump to the existing target | refuseDuringCal | ok (target already guarded) |
| `valve1 off`/`valve2 off` 2197-2220 | valve LOW | prints BEFORE applyOutputs | see fw-boot-safety-1 detail (pin stays HIGH while the reply waits for TX space; the supervisor ignores it because valve1Cmd is already false) |
Result: no unguarded path turns fuel/ignition ON or keeps it on after a trip. Every trip goes through tripEngine ->
emergencyStop (outputs first, then text).

### C2/C3 Boot ordering, hooks, brown-out (code + ELF)
- setup() starts with ecuOutputsSafeRegs() + pinMode/LOW for all five outputs before Serial/NVS/SD/WiFi: ok.
- core 3.3.11 ledcAttachChannel() re-reads ledc_get_duty() (esp32-hal-ledc.c:255) -> one PWM frame at the pre-reset duty
  is possible after a CPU-only reset (F1 residual, documented) - not re-reported.
- Panic hook: platform.txt links with -Wl,--wrap=esp_panic_handler; ELF: panic_handler @0x400f0c3d calls
  __wrap_esp_panic_handler (flash; panicHandler -> panic_enable_cache() first, so flash is readable) -> handle_custom_backtrace
  -> ecuPanicSafe (IRAM). task WDT: task_wdt_timeout_abort sets g_panic_abort and goes through the same handler. ok.
- Brown-out (IDF 5.5 in core 3.3.11): rtc_brownout_isr_handler ends in esp_rom_software_reset_system (0x40083390) = digital
  system reset (GPIO/LEDC reset) - NOT esp_restart_noos. So the comment "outputs float low" is right; no hook needed. ok.
- esp_restart_noos (esp_restart, panic) ends in esp_rom_software_reset_cpu = CPU-only reset -> the shutdown handler and the
  panic hook are the only protection there; both registered in setup(). ok.

### C9 millis() wrap (sim, rv_wrap, clock 0.5..9 s before the 32-bit ms wrap): all PASS
estop hold 1.5 s across the wrap (refused at 1.49 s, accepted at 1.51 s); purge COOL_TIMEOUT 60.000 s across the wrap;
COOL_DONE 5.14 s after EGT < 80 across the wrap; button press 30 ms / hold 3030 ms across the wrap; supervisor stall
from millis 4294966796 to 750: pads cut 822 ms into the stall + ERR:E05; E03 1521 ms after the sensor opened, across
the wrap. (cmd_wrap in the repo suite already covers checksum mode, link watchdog, esccal, NVS gap.)

### C4 Supervisor (esp_timer 50 ms, CPU0) - code trace + sim
- supervisorTick (ECU_ManualV1.ino:1588-1597) cuts when loop age > 800 ms AND (fuelOn() || ignCmd): writes valves/IGN
  LOW and pump 1000 us, sets supTrip. applyOutputs (1364-1380) forces fuel/IGN off while supTrip is set, and the loop top
  latches E05 via tripEngine. loop() cannot undo the cut: every output write in loop() goes through applyOutputs (C1).
- Residual race (documented in F1): a cut that lands inside applyOutputs on the other core can be followed by one HIGH
  re-write; the next 50 ms tick cuts again. Not re-reported.
- Missed stall: none found. The sim cut lands 779-829 ms into every stall measured (C10), also across the ms wrap (C9).
- False trip: the only source found while live is a long serial burst (C10, fw-boot-safety-1). WiFi.disconnect(false,
  false, 0) does not block (WiFiSTA.cpp 537-569, timeout 0).
- Not covered by the supervisor: a valve pin that is still HIGH while valve1Cmd/valve2Cmd is already false (valve-off
  handlers print before applyOutputs) - fw-boot-safety-4.
- "Supervisor start FAILED" (startSupervisor 1600-1608) only prints a line; esp_timer_create/start cannot fail in
  practice after a normal boot. Low, not listed as a finding.

### C5 Task WDT and blocking calls
- startLoopWdt (1610-1624): esp_task_wdt_reconfigure 8 s, idle_core_mask 0, trigger_panic true; loop task added. The
  panic goes through the wrapped panic handler (C3) -> ecuPanicSafe -> outputs safe. OK.
- LoopWdtPause is used around the OTA check and the OTA update (not live). The other blocking calls reachable while live
  are serial writes only (UART driver, portMAX_DELAY). These are the subject of C10. SD writes are queued
  (sdLogEvent 1262 -> sdQueueRow), not blocking.
- A WDT reboot during a cooling purge kills the purge (starter pad 0 at the panic hook); the dashboard then shows the
  boot banner with a cool button when EGT > 100 or invalid (index.html 1667-1672, 2458-2463). That mitigation needs the
  dashboard to be the connected host.

### C6 Trip / latch / ack / E-stop hold
- tripEngine (1441-1463): first code wins, later codes print EV:TRIP2; every trip -> emergencyStop (outputs first).
- refuseEnergise covers latch + 1.5 s hold for pump/ign/valves/esccal; starter is never refused (SPEC 2.2). ack refused
  while fuelOn(). Hold timing across the wrap verified (C9). No defect found.

### C7 emergencyStop / allOff / purge
- emergencyStop (1386-1420): outputs first; purge fail-closed (!egt.ok || isnan || c > 80); a running starter keeps its
  setting (EV:A03|START=...). allOff (1423-1435): purgeActive = false, starter 1000. updatePurge (1466-1497): COOL_DONE
  after 5 s < 80 C, COOL_TIMEOUT 120 s / 60 s, handover when fuel comes on. All as SPEC 2.2. What ends a purge on a hot
  engine is listed in C11.

### C8 Button / applyOutputs
- updateButton (2366-2387): 30 ms debounce, press -> emergencyStop("BUTTON") at once, held >= 3 s -> allOff("BUTTON") +
  EV:A05. Measured (rv_button_hold_hot): press seen at 0.029 s; hold -> EV:A05 at 3.030 s, purge cancelled with EGT
  650 C (fw-boot-safety-2).
- The button is read only from loop(); during a serial stall it is dead (C10: press at +50 ms is handled at 2729 ms).

### C10 Lead question (a): blocking serial output
Core 3.3.11 semantics (source, not hardware):
- HardwareSerial::write -> uartWriteBuf (esp32-hal-uart.c 1771-1779) takes UART_MUTEX and calls uart_write_bytes, which
  waits with portMAX_DELAY for room in the TX ring (NOSPLIT ring buffer; each write stores an 8 B item header plus an
  event item). The firmware sets a 4096 B TX ring.
- No flow control (esp32-hal-uart.c 1425 UART_HW_FLOWCTRL_DISABLE): the TX FIFO always drains at 11520 B/s (115200 8N1),
  whether or not the host reads. So "host not reading" or "cable unplugged" never blocks. Only the ECU's own output rate
  above 11.5 kB/s blocks, and output is driven by input (echo + reply per command line).
- availableForWrite() = uart_get_tx_buffer_free_size (1673-1685): free contiguous NOSPLIT space, at most ~2040 B for a
  4096 B ring. The sim model reports up to 4096 (+128 FIFO) and ignores headers, so every number below is a LOWER bound.
- processSerialRx (505-522) runs `while (Serial.available())` until the RX driver ring is empty. Every complete line is
  dispatched in that same pass (rxLine 494-503 -> rxDispatch 459-482: echo, then handleCommand, then the reply; refusals
  add sendWebStatus ~300-450 B). The stale logic (rxLine 502) only marks bytes stale when ONE command took > 300 ms, so a
  burst of short commands (each waiting ~20-60 ms for TX room) is never marked stale. Amplification: ~580 B of output per
  4-8 B `cfg`/`showcfg` line. Random RX noise amplifies ~0.57x (< 1), so noise alone cannot sustain a stall.

Measured (sim, rv_burst / rv_burst_purge / rv_burst_deadlines / rv_burst_refusals; engine 100k RPM on fuel unless
noted; paste arrives at 115200 baud):
| paste (RX bytes) | longest loop pass | RPM service gap | supervisor cut | ERR line | TX bytes |
|---|---|---|---|---|---|
| cfg x250 (1000 B) | 12.27 s | 12.24 s | 829 ms | none: task-WDT PANIC at 8003 ms (reboot) | 150.7 kB |
| showcfg x120 (960 B) | 5.75 s | 5.72 s | 829 ms | E05 at 5791 ms | 82.1 kB |
| getcfg x140 (980 B) | 4.15 s | 4.12 s | 829 ms | E05 at 4194 ms | 64.6 kB |
| rpmdetail x100 (1000 B) | 3.22 s | 3.19 s | 829 ms | E05 at 3264 ms | 54.6 kB |
| status x150 (1050 B) | 2.88 s | 2.85 s | 829 ms | E05 at 2925 ms | 51.0 kB |
| sdstatus x100 (900 B) | 1.81 s | | 829 ms | E05 | |
| help x200 (1000 B) | 1.06 s | 1.03 s | 829 ms | E05 at 1100 ms (help guard prints the short busy line, the echo still amplifies) | 30.9 kB |
| unknown `x` x300 (600 B) | 869 ms | 841 ms | 829 ms | E05 at 917 ms | 29.1 kB |
| pump 1500 x100 while latched (1000 B) | 2.94 s | 2.91 s | - | 100 TRIP_LATCHED refusals + 138 WEB_DATA | 50.4 kB |
Deadlines during a 60 x showcfg paste (480 B):
- Over-speed ramp 25k RPM/s crossing 160k 0.5 s into the paste: no E06 fast path (loop stuck). The supervisor cut came
  330 ms after the crossing at a true 168,244 RPM (+5.2 %); the error reported is ERR:E05 at 2244 ms, not E06.
  Normal E06 latency (F3 notes) is ~33.5 ms.
- `estop` behind the paste: bytes in at 42 ms, executed at 2715 ms (the supervisor had already cut fuel at 829 ms).
- Hardware button pressed at +50 ms: fuel cut at 779 ms by the supervisor; [BUTTON] line / EV:A03 at 2729 ms.
- Cooling purge (EGT 500 C, starter 1300) + cfg x250: task-WDT panic at 8003 ms, the panic hook drops the starter pad to
  0 -> the purge of a hot engine is killed (dashboard boot banner offers coolstop afterwards, if the dashboard is the host).
This is the accepted hazard F3-H13 ("> ~4 KB queued, e.g. 6 x help ... service gap ~100 ms") but much worse than stated:
~0.5-1 kB of SHORT commands (not long replies) stalls the loop for 0.87-12 s, gives a false E05 on a running engine,
replaces E06 with a late supervisor cut, delays serial STOP and the button by ~2.7 s, and can reboot via the task WDT.
Trigger: a host other than the shipped dashboard (Arduino Serial Monitor / terminal paste, a bench script, a polling
tool). The dashboard cannot send it: sendCmd rejects non-printable/newline text and > 250 chars (index.html 1349), Space
ignores key repeat (2782) and the longest scripted sequence is 5 commands (2753-2757). A sustained poll whose replies plus
telemetry exceed 11.5 kB/s (derived: roughly 40 Hz of `status`, not measured) would hold loop() in processSerialRx
indefinitely -> E05, then a WDT reboot loop.

Bounded fix that never drops ERR:/EV: lines (prototype measured):
1. Gate on the free TX ring: before executing a NON-STOP line, require Serial.availableForWrite() >= a reserve
   (prototype 1200 B; on the real core <= ~2040 is reachable, so use ~768-1200 and keep every reply < reserve; help keeps
   its own guard). If not, drop the line, count it, and print one aggregated `-> [RX BUSY DROPPED] n lines` when space
   returns. STOP lines (estop/alloff/... and the rescue path) and every ERR:/EV:/BOOT line always run/print: with the
   reserve held back they find room without waiting (worst case one ~20 B line waits ~2 ms).
2. Optionally bound the RX work per pass (e.g. 8 lines or 5 ms) and leave the rest in the 1024 B driver ring.
3. Print the STOP echo after handleCommand (rxDispatch 478-480) and write outputs before printing in the valve-off
   handlers (fw-boot-safety-4).
Prototype of item 1 (copy under work/fw-boot-safety/fixproto/, 3 small edits in rxDispatch/processSerialRx): every burst
above -> longest loop pass 0 ms (sim granularity), TX wait 0, no supervisor cut, no E05, no panic; E06 during the burst
at 40 ms after the crossing (normal fast path); estop behind the paste executed at 42 ms (on arrival); button handled at
30 ms; latched-refusal burst no stall. Full sim suite with the prototype: 96/97 (baseline 97/97); the one failure is
tel_help_cfg, whose check "full + busy == 5" counts help lines and now sees one help line dropped by the gate (expected
change of the test, no TX wait). Not tried on hardware.

### C11 Lead question (g): estop (purge) versus alloff (no purge)
Code trace (firmware + index.html) plus sim (rv_button_hold_hot):
| path | actions / causes |
|---|---|
| emergencyStop -> purge if EGT > 80 or invalid (or a running starter kept) | dashboard E-STOP button / Space (EXCEPT within 2 s after an ALL-OFF: stopEmergencyPurge sends alloff, index.html 1449-1456); typed estop / coolstop; boot-banner cool button (coolstop, 2082); hardware button short press; every trip E02-E07; link loss E04; supervisor E05 (only once loop() resumes) |
| allOff -> purge cancelled, starter 1000, no purge | dashboard ALL-OFF / Shift+Space (stopAllShutdown 1462-1466); typed alloff / stop / off / shutdown (firmware 2235-2237; dashboard routes typed stop/off/shutdown to issueStop); hardware button held >= 3 s (2381-2386, cancels a running purge); OTA confirm (refused while live) |
| no purge started at all | pump off / valve off / ign off (STOP commands); `starter off` / `starter <us>` (cancel the purge, by SPEC 2.2) |
| reboot, outputs off, no purge | task-WDT panic (C10); DTR/RTS reset; power loss / brown-out |
| purge ends while hot | COOL_TIMEOUT at 120 s (60 s with EGT invalid), by SPEC |
Measured: hot engine (EGT 650 C, purge running after E02), hardware button held: press at 0.029 s keeps the purge;
at 3.030 s EV:A05, purge=0, starter pad 1000, WEB_DATA PURGE=0. So yes: a normal operator action (ALL-OFF, Shift+Space,
typed stop/off/shutdown, or simply keeping a mushroom E-stop pressed for 3 s) leaves a hot engine without a purge. The
dashboard's EV:A05 message (index.html 2521) says only "all outputs off", with no hot-engine warning and no cool button,
although the same dashboard already has that pattern for an abnormal boot (bootCoolBtn 1667-1672). The dashboard sends
no stop on disconnect (disconnectSerial); the firmware link watchdog (E04 -> emergencyStop with purge) covers a closed
page when armed.

## Findings

### fw-boot-safety-1 (high, confidence high) Serial TX back-pressure from a burst of short commands stalls loop() for seconds: false E05, late over-speed cut, dead STOP/button, task-WDT reboot that kills the purge
Files: ECU_ManualV1.ino processSerialRx 505-522, rxLine 494-503, rxDispatch 459-482 (echo before handleCommand), every
reply site in handleCommand 1891-2271 (refusals call sendWebStatus), printHelp guard 1731-1734.
Evidence: C10 (core source + sim). Worse than the accepted hazard F3-H13.
Fix: C10 items 1-3; prototype measured.

### fw-boot-safety-2 (medium, confidence high; owner decision) Holding the hardware button >= 3 s cancels the cooling purge of a hot engine
Files: ECU_ManualV1.ino updateButton 2381-2386 -> allOff 1423-1435 (purgeActive = false, starter 1000).
Evidence: rv_button_hold_hot: EGT 650 C, purge running; EV:A05 at 3.030 s, purge=0, starter 1000. Per SPEC 2.2
("held >= 3 s = allOff()"), but a latching/mushroom E-stop or a panicked operator naturally holds the button.
Fix: the long press should not cancel an active purge while EGT > 80 C or invalid (keep the purge, print a hint), or use
a distinct gesture (e.g. second press within 2 s after release) for all-off; update SPEC 2.2 accordingly.

### fw-boot-safety-3 (medium, confidence high; owner decision, overlaps web-control) Normal stop actions leave a hot engine without a purge and the dashboard does not warn
Files: ECU_ManualV1.ino 2235-2237 (alloff/stop/off/shutdown -> allOff), allOff 1423-1435; index.html stopEmergencyPurge
1449-1456 (E-STOP within 2 s after ALL-OFF is turned into alloff), stopAllShutdown 1462-1466, EV:A05 text 2521.
Evidence: C11 table. allOff cancels or never starts the purge whatever the EGT; the operator gets only "all outputs off".
Fix: when allOff runs with EGT > 80 C or invalid, print a hint line (e.g. EV:A05|HOT) and let the dashboard show the
existing cool button (reuse bootCoolBtn logic) with a warning; optionally keep the purge unless `alloff` is repeated.

### fw-boot-safety-4 (low, confidence high) valve1/valve2 off write the pins only after the serial reply
Files: ECU_ManualV1.ino 2197-2207 and 2210-2220: valve1Cmd = false, then Serial.println("VALVE1 OFF" / "EV:A02"), then
applyOutputs(). In the EV:A02 branch pumpUs is set to 1000 before the print but the pump duty is written only by the
later applyOutputs.
Evidence: code trace. With a full TX ring the println waits for room (~2 ms for ~20 B incl. header; longer if the ring
is held by another writer), the valve stays open and the pump at its old duty meanwhile, and the supervisor does not see
it (valve1Cmd already false, pumpTargetUs already 1000). Small in time, but against the "outputs first" rule of SPEC 2.2.
Fix: call applyOutputs() right after changing the variables, then log/print (as emergencyStop does).

### fw-boot-safety-5 (low, confidence high) The sim UART model is optimistic, so the telemetry/cadence scenarios pass where hardware blocks earlier
Files: tests/host/sim (UART model: payload-only ring of txBufSize + 128, availableForWrite up to 4096).
Evidence: core 3.3.11 NOSPLIT ring stores an 8 B header per item and an extra event item per write;
uart_get_tx_buffer_free_size caps at ~2040 for 4096 B. rpm_cadence / tel_help_cfg pass in the model; on hardware the
ring fills earlier and the help guard (needs ~1.6 kB free) is the limit.
Fix: model the header and the contiguous-free cap in the sim (availableForWrite <= ring/2 - 8, 8 B per item).

## Coverage and limits
Checked C1-C11 (code trace of the whole firmware hard-safety path, core 3.3.11 sources, ELF disassembly of the panic
path, sim experiments). Not checked: anything on hardware (ISR/timer timing, real UART NOSPLIT overhead - derived from
source only, real WDT timing); dashboard behaviour beyond code reading; the ArduinoOTA bench build in the review
scenarios. Did not compile for ESP32 (reused an ELF built from identical sources). Repo sim suite run on the unmodified
copy (97/97 incl. the review scenarios) and on the fix prototype (96/97, C10).
