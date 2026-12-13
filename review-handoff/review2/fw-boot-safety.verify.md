# Verification of review round 2 - dimension fw-boot-safety

Verifier work dir: SCR/fix/review2/work/fw-boot-safety-verify/
Tree: working tree of /home/user/Ardu_ECU, unchanged since the review (ECU_ManualV1.ino sha256 4f570a239fa0.., RpmV2.h
7e5db8d35e4f.., EgtGuard.h 7fb0d2bf5ce5..). ELF for disassembly: review2/work/fw-boot-safety/elf (core 3.3.11 build of
the same sources).

## Experiment setup
- `repo/`: copy of the firmware and tests/host/sim, plus the reviewer's review_boot.inc and my verify_boot.inc.
  Harness `harness_v.cpp` (copy in harness_v.cpp.copy) adds a REALISTIC IDF 5.5 NOSPLIT TX ring model (switch
  VF_REAL=1 for my scenarios, VF_REAL_ALL=1 for every scenario):
  each UART write = one 12 B event item + data item(s), 8 B header per item, data rounded up to 4 B; an item is freed
  when its last byte has moved into the 128 B hardware FIFO; availableForWrite = ring free - 28, or the FIFO free count
  when that is 0. This is derived from the disassembly below. It is still slightly optimistic: the shim makes one write
  for print(double), the real Print makes several.
- `repo_fix/`: the same harness with the reviewer's fix prototype (fixproto ECU_ManualV1.ino).
- Build: `cd repo/tests/host/sim && g++ -std=gnu++17 -O1 -w -I shim -o ../../../../harness_v harness_v.cpp`.
  Scenarios: vf_burst, vf_button_short, vf_estop_cranking_cold, vf_dash_seq, vf_stopburst, vf_link_latched_starter
  (and the reviewer's rv_*).

## Core 3.3.11 UART facts (disassembly of the ELF; IDF 5.5 driver sources are not in the toolchain)
- `uart_get_tx_buffer_free_size` (0x400f6204), which is what `availableForWrite()` returns:
  - empty ring: max(size - 8, 20) - 20 = **4068** for 4096 B;
  - otherwise: tail-contiguous chunk + head-contiguous chunk, each `((free - 8) & ~3)` capped at the max item size
    (2040), minus 20.
  - It is therefore NOT capped at ~2040, as the reviewer's finding 5 states.
  - esp32-hal-uart.c 1673-1685: when that value is 0, `availableForWrite()` returns the free hardware FIFO bytes (0..128).
- `uart_tx_all` (0x400f5934):
  - `xRingbufferSend(event, 12, portMAX_DELAY)`;
  - then a loop of `xRingbufferGetCurFreeSize` + `xRingbufferSend(data, min(curFree, left))`. When curFree is 0 it
    busy-polls without blocking.
  - So every `Serial.print` costs payload + 28..31 B of ring space. Examples: `showCfg` (~30 writes) occupies ~1.5 kB for
    ~0.65 kB of text; `refuse()` (5 writes) ~190 B for ~45 B; an echoed unknown line (5 writes) ~190 B for ~50 B.
- No flow control (esp32-hal-uart.c 1425), so a host that does not read, or an unplugged cable, never blocks the ECU. Agreed.
- Brown-out ISR (0x40083308) ends in `esp_rom_software_reset_system` (0x40083390), a digital system reset. Reviewer's C3
  claim confirmed.

## Verdicts on the reported findings

### fw-boot-safety-1 - CONFIRMED, severity HIGH (kept; one more severe consequence found)
Re-ran rv_burst, rv_burst_deadlines, rv_burst_purge and rv_burst_refusals. All of the reviewer's numbers reproduce exactly:
- cfg x250: 12.27 s pass, task-WDT panic at 8003 ms;
- showcfg x120: E05 at 5791 ms;
- help x200: E05 at 1100 ms;
- x x300: E05 at 917 ms;
- 60 x showcfg: supervisor cut 330 ms after the over-speed crossing at 168,244 RPM; estop executed at 2715 ms;
  button handled at 2729 ms;
- purge plus cfg x250: panic at 8003 ms, starter pad 0;
- pump x100 while latched: 2.94 s.

Code check: rxDispatch 459-482 echoes before handleCommand. processSerialRx 510-520 runs to an empty RX ring. The stale
rule (rxLine 502) only applies to one command that takes more than 300 ms. Correct.

New, measured:
- With the realistic ring model (VF_REAL=1, vf_burst) far smaller pastes are enough:

  | paste | repository model | realistic model |
  |---|---|---|
  | x x60 (120 B) | 0 ms | 146 ms |
  | x x200 (400 B) | 460 ms | 725 ms |
  | showcfg x20 (160 B) | 672 ms | false E05 (876 ms) |
  | status x40 | 486 ms | 610 ms |

- **Short presses of the hardware E-stop button are LOST, not delayed** (vf_button_short): the button is pressed for
  100/300 ms, 60 ms after the paste starts.
  - Repository model:
    - x x150: a 100 ms press is lost;
    - x x200: both 100 and 300 ms presses are lost.
  - Realistic model:
    - x x60 (120 B pasted): a 100 ms press is lost;
    - x x150 and x x200: a 300 ms press is lost.
  - In every lost case: no [BUTTON] line, no E05, valve1 pad stays 1, pump pad stays 1300 us, fuelOn=1. The engine keeps
    running after the operator pressed the hardware E-stop, because the stall stays under the supervisor's 800 ms and
    updateButton only samples the pin once per loop pass (see missed item M1).
- Answer to lead question (a):
  - Time inside ONE write: at most the drain time of the queued items, under 0.36 s for a full 4 kB ring.
  - Time inside processSerialRx: unbounded, input-driven, ended only by the 8 s task WDT.
  - Effect on each deadline:

    | deadline | effect |
    |---|---|
    | E06 window and fast path, E02/E03 | not serviced for the whole pass; only the supervisor backstop, cutting at 779-829 ms and reporting E05 instead of E06/E02/E03 |
    | serial STOP | runs after every preceding line and its reply |
    | hardware button | lost if shorter than the pass, otherwise delayed |
    | supervisor | works, and is the only protection during the pass |
    | task WDT | panics at 8 s, which kills an active purge |
    | link watchdog | hb lines are processed inside the pass, so no false E04; a real link loss is detected only after the pass |

Fix guidance:
1. Adopt the reviewer's gate: before executing a non-STOP line, require `Serial.availableForWrite() >=` a reserve; drop and
   count the line; print `-> [RX BUSY DROPPED] n` later.
   - Correction: on 3.3.11 the value reaches 4068 when the ring is empty, so a reserve of 1200 is fine. The "~2040 cap"
     reasoning is wrong but harmless.
   - I re-measured the prototype with the realistic model:
     - every vf_burst case gives a pass of at most 15 ms, no E05 and no panic;
     - every short button press is handled;
     - the dashboard's own sequences (vf_dash_seq: 3 limit setters + getcfg, 4 setters + savecfg, getcfg + showcfg +
       status + pump) run without one dropped line.
   - Full suite with the prototype: 101/102 in my harness. The only failure is tel_help_cfg, an expected change: one help
     line is dropped by the gate.
2. **Residual that the prototype does not cover (measured)**: STOP lines are never gated, and `pump off` / `valve1|2 off`
   call sendWebStatus (~400 B) for every line.
   - `pump off` x100: 2846 ms pass and a false E05, both on the baseline and on the prototype.
   - `valve2 off` x100: 2878 ms pass and E05.
   - `ign off` x150: 349 ms; `estop` x100: 182 ms.
   - Always EXECUTE STOP lines, but skip their echo, their plain-text reply and the sendWebStatus when the free ring is
     below the reserve. Never skip EV:/ERR: lines. Alternatively, collapse identical consecutive STOP lines.
3. Bound the RX work per pass (for example 8 lines or 5 ms).
4. Print the echo after handleCommand, and apply outputs before printing in the valve-off handlers (finding 4).
5. Make the button independent of loop() (M1).

Must test: the sim with the realistic ring model (repository model is optimistic); every dashboard sequence; checksum
mode; that hb is never gated (in the prototype hb is handled before the gate; keep it that way, or the fix creates false
E04 trips); and tel_help_cfg and rpm_cadence updated.

### fw-boot-safety-2 - CONFIRMED, severity MEDIUM (owner decision; behaviour is exactly SPEC 2.2)
rv_button_hold_hot re-run: the press at 0.029 s gives EV:A03|START=1300 and the purge continues. At 3.030 s: EV:A05,
purge=0, starter pad 1000, with EGT 650 C (updateButton 2381-2386 -> allOff 1423-1435 sets purgeActive=false).

Fix warning: do NOT make the long press unable to stop the starter. The hardware button is the only local "stop
everything" control, and personnel safety (starter, intake) outranks heat soak. Preferred options:
- keep allOff on the long press, but print `EV:A05|HOT` when EGT > 80 C or invalid and let the dashboard offer coolstop;
- or require a distinct gesture.
Test: the long press still stops the starter in every state.

### fw-boot-safety-3 - CONFIRMED, severity MEDIUM (owner decision)
Verified:
- index.html 1449-1456: E-STOP within 2 s after ALL-OFF sends alloff;
- 1462-1466 stopAllShutdown;
- 2521: the EV:A05 text has no hot warning;
- 1232 ALLOFF_LIKE contains stop/off/shutdown;
- firmware 2235-2237 alloff aliases.

Additional: the dashboard's normal **"Tắt Bơm" button** (index.html 1077 -> stopPump 2737-2743 -> `pump off`) also ends a
run with no purge, and its EV:A01 toast says only "valves closed". So the most common normal shutdown leaves a hot engine
unpurged without any hint. Note that the ALL-OFF tooltip and the page help (480, 949) do say "including the starter".

Fix: hot hint plus the existing cool button (bootCoolBtn logic) after EV:A05/EV:A01/A02 when EGT > 80 C or invalid.
Firmware may add `|HOT`, which is a contract change (dashboard parser and the server's AI prompt).

### fw-boot-safety-4 - CONFIRMED, severity LOW
ino 2197-2207 and 2210-2220: valve?Cmd=false, then sdLogEvent, then Serial.println("EV:A02"/"VALVE? OFF"), then
applyOutputs. A full ring delays the println by at most one item drain (~40 ms for a CONFIG_DATA item, ~140 ms for the
help text). In the EV:A02 branch, fuelOn() already reads false, so the supervisor would not cover a longer delay. The
echo in rxDispatch (478, before handleCommand) delays every STOP in the same way.
Fix: applyOutputs() directly after the variable change; move the echo after handleCommand.

### fw-boot-safety-5 - PARTIAL, severity LOW
- Confirmed: the repository UART model ignores the per-write overhead (28-31 B of ring per write).
  With VF_REAL_ALL=1, the repository's own **rpm_cadence FAILS**:
  - "6 x help at the crossing": the guard lets 2 help texts through, then TX waits 70.8 ms and E06 comes 90.1 ms after
    the crossing (check <= 60 ms);
  - "help/status/showcfg/getcfg/rpmdetail/sdstatus with rpmdetail on": RPM service gap 59 ms (check <= 10 ms).
  - tel_help_cfg still passes.
  - So the claim in F6.md and the F6 protocol table that F3-H13 is closed rests on the optimistic model.
- Refuted sub-claim: "availableForWrite caps at ~2040 / the help guard sits near the cap". It reaches 4068 (disassembly
  above). The real weakness of the help guard is different: it is sized for one help text, so it lets two through
  back to back.
- Fix: put the overhead model (as in harness_v.cpp.copy) into the repository sim, then rerun rpm_cadence and
  tel_help_cfg. Do not model a 2040 cap.

## Missed by the reviewer

### M1 (MEDIUM) The hardware E-stop button is only sampled in loop(); a press shorter than a loop stall is lost while fuel stays on
- ino 2366-2379: updateButton reads digitalRead once per loop pass; there is no edge latch.
- During any loop stall shorter than the supervisor threshold (800 ms), a press that begins and ends inside the stall
  is never seen.
- Measured (vf_button_short; numbers in finding 1): with a 120-400 B paste, 100-300 ms presses were lost; fuel stayed ON
  and nothing was reported.
- The only stall source found while live today is serial TX (finding 1). But the hardware E-stop must not depend on the
  health of loop().
- Fix: sample PIN_BUTTON in supervisorTick (every 50 ms on CPU0).
  - Two consecutive LOW samples cut valves/IGN/pump as in the stall cut and set a flag.
  - applyOutputs treats the flag like supTrip, and loop() runs emergencyStop("BUTTON") plus the [BUTTON] line when it
    resumes, without a double report from updateButton.
  - Alternative: a falling-edge GPIO ISR that stores the press time.
- Hazards: false E-stops from EMI/bounce (keep at least 2 samples / at least 30 ms LOW); a button held at boot must stay
  "not a press"; the long-press timing.
- Tests: presses of 40/100/300 ms during 0.2-0.7 s stalls, bounce trains, the stuck-at-boot case.

### M2 (LOW, owner decision - input for lead question g) E-STOP while the starter runs keeps it at its current throttle, also on a cold engine
- emergencyStop 1402-1403 (SPEC 2.2 "leave its setting"); measured with vf_estop_cranking_cold.
- `estop`, or a 150 ms button press, while cranking at 2000 us with EGT 25 C gives `EV:A03|START=2000`. The starter stays
  at 2000 us for exactly 5.0 s until COOL_DONE.
- With a hot engine it keeps the cranking throttle for up to 120 s (60 s with EGT invalid). For example, after a hot
  start the operator hits E-STOP at full crank, and the starter runs at full for up to 2 min. That is a starter/ESC
  thermal risk, and an "E-stop" that keeps a motor at full speed.
- Option: cap the kept starter at PURGE_STARTER_US, and skip the purge entirely when EGT is valid and below 80 C.
- Hazard: less airflow on a hot start; owner decision.

### M3 (LOW) Link loss while a trip is latched does not bound a manually commanded starter
- tripEngine 1442-1452: TRIP2 has no side effects. updateLink 279-283.
- Measured with vf_link_latched_starter:
  - E02 latched, operator `starter 1500` (purge cancelled), link lost: only `EV:TRIP2|E04`; the starter still runs at
    1500 us after 150 s.
  - The same without a latch: E04 leads to emergencyStop, the purge, and COOL_TIMEOUT at 120 s (starter off).
- Fix: for a TRIP2 while the starter runs and no purge is active, start the purge timer (purgeActive=true,
  purgeStartMs=now; keep the throttle).
- Test: one TRIP2 line per code still holds; the auto-stop works; an operator `starter` command still takes over.

### M4 (LOW, bench build only, code reading) ArduinoOTA upload: fuel/ignition commands are not refused while otaBusy
- Bench build only (ECU_ENABLE_ARDUINO_OTA=1).
- `valve1 on`, `ign on` and `pump` check refuseDuringCal, refuseEnergise and EGT, but not otaBusy.
- processSerialRx (2409) energises the output; updateArduinoOta (2456) calls allOff("OTA") later in the same pass. The
  window is the rest of the pass plus any CPU1 cache stall from the Core-0 flash writes of the upload.
- Fix: refuse("OTA_BUSY") for energising commands while otaBusy.

## Spot checks that agree with the reviewer
- Output-write census (grep of every digitalWrite/ledcWrite/escWriteUs and of every assignment to
  pump/start/ign/valve state): no unguarded path to fuel or ignition ON; the supTrip guard in applyOutputs 1365-1369 covers
  commands executed after a supervisor cut inside the same pass.
- The supTrip clear at loop top 2396-2405 cannot lose a second cut: the supervisor needs fuelOn||ignCmd, which is false
  after emergencyStop.
- A TRIP2 together with supTrip cannot leave stale "on" variables: fuel and IGN cannot be on while a trip is latched.
- The panic and shutdown hooks and the GPIO32 OUT1 bank are correct.
- ledcAttachChannel re-uses the old duty (esp32-hal-ledc.c 253): at most one PWM frame after a CPU-only reset, with the
  valves already low. This is the F1 residual.
- millis() wrap: rv_wrap re-run, all PASS.
- WiFi.disconnect(false,false,0) is non-blocking (STA.cpp 537-547).
- The suite on the unmodified copy (repository model): 103/103 including the rv_ and vf_ scenarios.
