# Re-verification fw-main-a (ECU_ManualV1.ino part 1, tests/host/sim/**, tests/host/run.sh) - independent verifier

Scope: work order order-fw-main-a.md, commit 0e6d234 (part 1) as it stands at d2b0ab8 (= working tree for every firmware
file and tests/host/**; `git diff --stat d2b0ab8 -- PROJECT_CURRENT/Firmware tests/host` empty). Part 2 (d2b0ab8) hunks
that touch my areas were read too (rxLine "STOP before the first control byte" rescue, sdLogPrio/sdLogRefusal calls).
Work dir: fix/review2/work/reverify-fw-main-a/ (tree/ = scratch copy of sketch + sim with my experiments in
tests/host/sim/reverify.inc and a longest-write probe in harness.cpp; before/ = part-1 sim (0e6d234) + pre-round sketch
(ed96678) for the "before" proofs; mut/mut.py + mut_result.txt = 48 mutants; NOTES.md). Repository untouched, no git write.

## Suites (run by me)
- CI toolchain compile (core 3.3.11, --warnings all), current tree: default 1,227,235 B (93 %), bench
  (-DECU_ENABLE_ARDUINO_OTA=1, test password) 1,280,482 B (97 %), 0 warnings each, exit 0 -> lead fact (a) confirmed
  (9,518 B left under the 1,290,000 B budget in the bench build).
- tests/host/run.sh (TMPDIR in my work dir, nice 10): "3 suite(s) passed (egt rpm sim), 0 failed": egt 30 tests 0 failed;
  rpm 49 PASS + 66 PASS; sim 109/109 default + 109/109 bench.
- run.sh time limit: HOST_SUITE_TIMEOUT=x -> exit 2; fake tree with a 30 s suite and a 2 s limit -> "FAIL (stopped
  after the 2 s limit)", exit 1.
- SIM_UART_ALL=1 (and with SIM_UART_CAP=1): 106/109; the 3 failures are the by-design BUSY refusals the engineer lists
  (tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp: 8 setters pasted 5 ms apart -> ERR:REFUSED|BUSY|set). The
  dashboard's own groups are <= 5 lines (index.html saveSdConfig / saveAndSendSafetySettings) -> no conflict.
- Dashboard harness / server check: NOT run (lead instruction: dashboard engineer is editing index.html + harness; server
  is not in this group).

## Original proofs re-run
Part-1 sim (0e6d234) against the pre-round sketch (ed96678): 87/102 (engineer 88/102; the extra failure is tel_help_cfg,
which checks the new help text). Every "before" number of the notes reproduced exactly: cfg x250 12237 ms pass / 15.3 ms
write / panic; showcfg x120 5972 ms; help x200 1661 ms + E05; x x300 1133 ms + E05; pump off x100 2883 ms + E05; valve2
off x100 2914 ms + E05; mixed 4372 ms, 238 RX bytes lost; E06 never (5952 ms pass); estop valve LOW 787 ms / EV 5921 ms;
button 779 ms; purge + cfg x250: panic, starter pad 0; rpm_cadence E06 90.1 ms, TX block 70.8 ms.
Current tree: all "after" numbers reproduced exactly (pass 0.07 ms, write 0, RPM gap 0.32 ms, E06 39.7 ms, estop 141 us,
button 30.1 ms, purge survives at 1300). Lead fact (b) reproduced exactly: off x3000 1.75/1.81 ms, estop x1500
2.01/2.44 ms, alloff x1500 2.01/2.07 ms, no E05/E04/RX loss.

## Mutation check (mut/mut.py, 48 mutants of the sketch, scenarios unchanged, 2 jobs): 38 killed, 10 survived
Killed: gate removed (G1), hb gated (G2), STOP gated (G3), RX not read while busy (G4), no coalescing (G6), STOP echo
before action (G8), txmin/rxdrop removed (G9), no BUSY refusal (G10), DROPPED off by one (G11), fuel-cut exemption removed
(G12), stale/noise echo always (G14), WEB_DATA not gated (G15), RX_EXEC_RESERVE 384 (G17); valve/ign/pump-us print before
apply (F1-F3); supervisor button removed (B1), held-at-boot counted (B3), debounce not synced (B5), flag never reported
(B7); TRIP2 E04 purge removed (T1); thermal reason without outputsEverOn / egtSeenHot / reset reason (E1-E3), old
fail-closed row 2 (E4), operator=automatic (E5), automatic=operator (E6), raise removed (E8), raise without thermal (E9),
any valid EGT hot (E10), raise shows old value (E11); warning removed / always (W1, W2); old button text (W3); old help
line (W4); rescue only after unknown text (R1 = HEAD behaviour), literal A14 k variant (R2); e03Text -> faultText (X1).
Survived (test gaps, the current code is right in each case - checked by my own experiments where it matters):
- G5 no per-pass RX bound; G7 coalescing across a non-STOP line; G13 fuel-cut exemption widened to a pump RAISE (my
  experiment pumpraise: the current code refuses a raise BUSY and executes a reduction); G16 TX_ESS_RESERVE = 0;
- B2 one-sample button cut (the EMI scenario's random 1 ms glitches never hit a 50 ms sample with its fixed seed, so the
  "two consecutive samples" rule the lead asked a test for is not pinned - see new defect 1);
- T2 TRIP2 of ANY code arms the purge (A14 e allows it only for E04); E7 button press treated as an automatic cause
  (row 3 with the button is not in the sim; my experiment row3: current code keeps a cold 1600 us starter after a press);
- B4 / B6 / B8: race guard (report within 200 ms), applyOutputs honouring supBtnCut, and "no E05 after a button cut" are
  not reachable / design choices without a deterministic test - accepted as equivalent.

## Items
1. fw-egt e03Text request - FIXED. `EGT_INVALID|FAULT=%s` uses egtGuard.e03Text(); egt_e03_unconfirmed fails on the
   pre-round sketch (FAULT=OPEN) and with mutant X1, passes now.
2. fw-boot-safety-5 (sim UART model) - FIXED. harness.cpp models the 12 B event item, <= 1020 B data items, 8 B header,
   4 B alignment, wrap with the tail kept occupied, freeing at FIFO entry, availableForWrite() by the agreed formula on
   real ring positions, SIM_UART_CAP=1 cap 2020, SIM_UART_ALL=1. Acceptance + dashboard scenarios run in both modes.
3. fw-boot-safety-1 + fw-proto-1 additions + txmin/rxdrop (TOP PRIORITY) - FIXED. Every element of the lead decision is
   implemented and pinned (hb before the gate, BUSY refusal + one EV:RX_BUSY|DROPPED=n, STOP always + outputs first +
   echo after, ERR/EV never dropped, reserves 384/1536 with static_assert <= 1900, one write per reply, quiet stale/noise
   with one summary, identical STOP coalescing, RX read every pass, 8 executed lines per pass, dashboard sequences never
   refused, status `| txmin=<n> | rxdrop=<n>`). Acceptance numbers met in both modes. Residual: mixed STOP floods (new
   defect 3) and the test gaps G5/G7/G13/G16.
4. fw-boot-safety-4 - FIXED (valve1/2 off merged, outputs before log/print in every de-energising handler; F1-F3 killed).
5. fw-boot-safety MISSED-1 (button in the supervisor tick) - FIX_INTRODUCED_DEFECT. The intended behaviour works (stall
   presses 100/300 ms cut fuel <= 150 ms, one report, held-at-boot ignored; my phase sweep: 5 press lengths x 17 phases
   of the 50 ms tick -> exactly one E-STOP each, no cut below the 30 ms debounce). But the two-sample filter adds a false
   trip path the loop debounce never had: periodic LOW pulses on the button input whose period is close to a divisor of
   50 ms cut fuel mid-run; and buttonSupervisorCut() copies one raw read into btnStable, so ongoing interference then
   reads as a 3 s hold -> ALL-OFF (EV:A05) on a hot engine, i.e. the purge is cancelled. Pre-round sketch: no trip with
   the same input. See new defect 1.
6. fw-boot-safety-2/-3 help line - FIXED (exact text; W4 killed).
7. fw-boot-safety MISSED-3 (E04 while latched) - FIXED (one TRIP2 line, purge timer armed, COOL_DONE ends it, starter
   command takes over; T1 killed; gap T2).
8. fw-egt-3 + fw-egt MISSED + regression-3 (A14 a table) - FIXED. thermalReason() and the four rows match A14 a;
   E1-E6/E8-E10 killed; cold 1010 us starter + estop is kept at 1010 without purge (no raise outside row 1). Residual: after
   an ESC calibration on a power-on boot with the thermocouple unplugged, an E-STOP still starts the starter for 60 s
   (new defect 2). Gap E7.
9. contract MISSED-3 (raise to purge speed) - FIXED (`EV:A03|START=1300`, faster kept, trip variant; E8/E11 killed).
10. contract-3 two texts - FIXED (exact [BUTTON] line; WARNING after EV:A05 only with a thermal reason and room; W1-W3
    killed). Dashboard counterparts exist (index.html parses the WARNING, txmin/rxdrop, EV:RX_BUSY, RX DROPPED lines).
11. fw-proto-3 (STOP rescue) - FIXED (with the documented deviation). The literal A14 k / lead variant (skip only when
    the whole line is the SAME STOP) is mutant R2: `e<ctl>stop` would run estop AND alloff (purge of a hot engine
    cancelled, second EV line). Whenever the whole stripped line is a STOP X and the segment after the last control byte
    is a different STOP Y, Y is a proper suffix of X (stop/estop, stop/coolstop, off/alloff, off/pump off ...), so X is
    the operator's command; the engineer's reading is the safer one. The lead should align the wording of A14 k. Part 2's
    "STOP before the first control byte" addition was checked: no path can energise (merged text + STOP suffix never
    forms a valid energising command), pre[] is copied before dispatch, bounded by preLen.
12. tests/host/run.sh time limit (lead note) - FIXED.

## New defects
1. MEDIUM - supervisor button sampling: false E-STOP from periodic interference; phantom 3 s hold -> ALL-OFF on a hot
   engine (ECU_ManualV1.ino supervisorTick() ~1838-1852, buttonSupervisorCut() ~2637-2643).
   Proof (h_rv exp btnperiodic; engine on fuel, EGT 300 C, loop running normally, 20 s of LOW pulses on GPIO22):
   period 9970 us / 500 us LOW -> EV:A03|EGT=300.0 + [BUTTON] at 9.97 s, then EV:A05 + WARNING at 12.97 s (phantom hold,
   purge cancelled, starter off); 500.01 us / 50 us -> E-STOP; 9990 us / 200 us -> E-STOP; 10010 us / 100 us -> E-STOP.
   Pre-round sketch with the identical input: 0 EV lines, fuel stays on (the loop needs 30 ms of continuous LOW).
   Mutant B2 (one sample) survives the existing EMI scenario, so the rule is not pinned either.
   Suggested fix (keeps the lead's 2-sample rule): read the pin several times inside each tick (e.g. 4 reads spread over
   ~100-200 us, LOW only if all are LOW) so short periodic pulses cannot line up; in buttonSupervisorCut() do not copy a
   single raw read into btnStable - keep the press reported (suppress the second report with a flag) and let the loop's
   own 30 ms debounce decide press/hold; add a deterministic scenario: 1 ms (and 0.5 ms) pulses placed exactly on
   consecutive supervisor ticks -> no cut, and periodic 100 Hz pulses -> no cut, no EV:A05.
2. LOW - ESC calibration counts as "fuel energised": with the thermocouple unplugged on a power-on boot, `esccal start`
   (pump ESC at 2000 us, valves forced closed) sets outputsEverOn via fuelOn(); an E-STOP afterwards (or during the
   calibration, e.g. to abort it) answers EV:A03|EGT=ERR and runs the starter at 1300 us for up to 60 s on an engine that
   never had fuel - observation (1) of fw-egt-3 survives in this case (h_rv exp esccal: "purge 1 starter target 1300 pad
   1300 outputsEverOn 1" in both variants). A12 already says the calibration does not count as fuel on (tripFuelOn()).
   Fix: `if (tripFuelOn() || ignCmd) outputsEverOn = true;` in applyOutputs() (+ scenario). Not a regression (the
   pre-round sketch purged on every EGT-invalid E-STOP).
3. LOW - mixed STOP floods still block the loop for tens of ms and overflow the RX ring (h_rv exp altflood, engine at
   100k RPM, both modes): `estop`/`alloff` x750: pass 11-26 ms, write 2.3-9.6 ms, RX lost 178-2213 B; 5 different STOPs
   x300: pass 30-31 ms, one 6 B "EV:A04" write waits 27 ms (ring wrap); `estop`/`status` x500: pass 40-42 ms, RX lost 794 B
   hot. Identical floods stay at 1.8-2.4 ms because they are coalesced; different STOP lines each print an EV line
   (2 writes, ~76 ring bytes) and up to 8 run per pass, so TX_ESS_RESERVE (384 B) is not enough and the source comment
   "one loop pass prints at most a few of them" does not hold. Fuel and ignition are off after the first line, no E05 /
   E04 / panic; pre-round sketch: 1.5-2.6 s passes and 5-10 kB RX loss with the same input (big improvement, not a
   regression). Options for the lead: EV lines of STOP handlers as one write (TX_LIT / one buffer), fewer STOP lines with
   EV output per pass while TX is short, or accept and document.
4. LOW (test coverage) - mutants G5, G7, G13, G16, B2, T2, E7 survive (see above); add: per-pass bound with a mixed STOP
   flood, `estop / starter 1300 / estop` in one pass, `pump <higher>` while busy -> BUSY, an EV line after non-essential
   output near the limit never waits, TRIP2 E06 with a running starter -> no purge timer, button press with a cold
   running starter -> kept, PURGE=0.

## Lead facts
(a) confirmed (sizes, 0 warnings, 3/3, 109/109 x2). (b) identical floods confirmed to the 0.01 ms; NOT representative of
mixed STOP floods (new defect 3) - bounded (8 lines/pass) but 30-42 ms passes and RX loss. (c) agree: on the original
ESP32 an EN/CHIP_PU reset (button, serial auto-reset) is reported as ESP_RST_POWERON, so row 2 applies after such a reset
with a failed thermocouple (no purge, EV:A04) - document; the opposite residual (extra purge after esccal) is defect 2.
(d) The NVS repair is written back once (scenarios_ota.inc:168 "written back once"), so for the stored old default the
rule already acts as a one-time migration; "every boot" only bites an operator who sets that URL again with
`set ota url` (lost at the next boot, CFG(NVS) notice printed) or imports an old /ECUCFG.TXT (CFG(SD) notice). No safety
effect (empty URL = no automatic network call; that host sends no x-MD5, so it could only ever give an UNVERIFIED offer).
I agree with keeping it; a true one-time migration needs an NVS marker key, or narrow the match to the two exact former
default paths so another file on that host survives. Depends on it: validateConfig("NVS"/"SD"), scenarios_ota.inc
163-188 (NVS/SD repair + "another host is left as typed"), the CFG(...) notice text, and the docs' OTA section.
