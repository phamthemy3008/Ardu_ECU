# X-r2-fw-main (round 2, main sketch + sim + two EGT test items)

Work dir: fix/r2main/ (tree/ = scratch sim tree: repo sketch + repo sim via symlinks, COMMITTED RpmV2.h copy;
build.sh <name> builds bin/<name>; mut.py <name> <scenarios> '<json [[old,new],...]>' = mutant of the repo sketch).

## Item 1 (button in the supervisor tick) - DONE
Code (ECU_ManualV1.ino):
- supButtonLow(): 4 reads, delayMicroseconds(60) between (spread 180 us), LOW only if all LOW, early exit on HIGH.
- supervisorTick(): count LOW ticks all the time (-1 since boot kept); supBtnArm = count>=2, cleared by updateButton();
  btnCut = supBtnArm && millis()-btnSvcMs > BTN_DEBOUNCE_MS+10; supBtnCutMs = time of the cut.
  DECISION: the arm (count reached 2, kept until updateButton() runs) is needed so a press that begins shortly before a
  stall is not lost: without it a 100 ms press starting 20 ms before the stall is LOST at tick phases 41/46 ms (mutant
  "noarm" killed by the new phase sweep). The extra false-trip window it adds: second LOW tick within the first 40 ms of
  a stall (same residual class).
- BTN_DEBOUNCE_MS moved up to the supervisor globals (needed in the tick).
- updateButton(): btnSvcMs = now, supBtnArm = false; a press accepted <= 300 ms after a supervisor report is not
  reported again; if the button was held continuously since the report (supBtnHeld), the hold timer is back-dated to the
  supervisor cut time (needed for "3.2 s hold that starts inside a 700 ms stall -> EV:A05"), else it starts at acceptance.
- buttonSupervisorCut(): one report, never writes btnStable / btnRawLast.
Harness: sim_advance_us() no longer moves time backwards when a timer callback advanced time itself
(delayMicroseconds inside the tick): `if (sim_us < target) sim_us = target;`. New helpers btnPulses() (edge-exact pulse
trains, us resolution), btnSupNextTickUs(), runUntilUs().
Tests: safety_button_supervisor + phase sweep (press 20 ms before stall, phases 1..46 ms), 50/100 us pulses on every
tick of a stall, 1 ms on every 2nd tick (no cut), 1 ms on 2 consecutive ticks (cut). New scenario
safety_button_interference: 4 trains x 20 s loop running (no cut), cut + 6 s 9970/500 (no A05, purge kept), re-press
after stall (one report, hold from new press), 3.2 s hold starting in a stall -> A05.
Before (committed sketch): 4 trains all cut (1-2 EV:A0), 50/100 us on ticks cut, 9970/500 after cut -> A05 + purge
cancelled, 3.2 s hold -> no A05. After: all pass.
Mutants (all KILLED): nogate, noarm, b2 (one tick), oneread, rawcopy2 (old buttonSupervisorCut body), dblreport,
nobackdate, heldalways, bootheld.
Sim default 110/110 after item 1.
Residual for docs owner: during a loop stall (updateButton() not run > 40 ms) interference whose LOW pulses are longer
than the 180 us read spread and line up with two consecutive 50 ms ticks can still stop the engine; a press needs two
complete samples (100 ms + 180 us at the worst phase).

## Item 2 (E03 purge) - DONE
emergencyStop(): `e03 = cause == "E03"`; thermal = e03 ? thermalHistory() : thermalReason(); EGT value printed only when
!e03 (EV:A03|EGT=ERR; with a running starter EV:A03|START=<us>, raised to 1300 like row 1). thermalHistory() split out of
thermalReason() (same expression). New scenario egt_e03_unconfirmed_purge (low pair 40 C, high pair 700 C, starter 1100
low pair). Before: low pair EV:A04 + no purge; high pair EV:A03|EGT=700.0; starter 1100 -> START=1100 (no raise).
After: EV:A03|EGT=ERR + purge at 1300 / EV:A03|START=1300. Mutants noe03, e03print KILLED.
Behaviour change: E03 trip always reports EV:A03|EGT=ERR (was EGT=<provisional value> when a provisional sample was valid).

## Item 3 (esccal not "energised") - DONE
applyOutputs(): outputsEverOn from tripFuelOn() || ignCmd. safety_estop_table + 2 subcases (esccal 6 s then estop;
estop during esccal): before EV:A03|EGT=ERR + starter 1300; after EV:A04, starter pad max 1000. Mutant esccalfuel KILLED.
Full default sim 111/111 after items 1-3.

## Item 4 (OTA URL one-shot migration) - DONE
otaUrlOldDefault(): prefix https://raw.githubusercontent.com/ + "/Adru_ECU/" or "/Ardu_ECU/" + exact tail
/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin (no account name). validateConfig(): clears only for src "SD" or
("NVS" && otaUrlMigrate). loadConfigFromNvs(): otaUrlMigrate = !isKey("otamig"); after validate, when the key was missing,
writes otaurl (as migrated) + otamig=1 at once (whether or not something was cleared); the deferred save of a repaired
config still happens ("NVS: Saved" once). saveConfigToNvs() always writes otamig=1 (a config this firmware wrote is past
the migration - needed for a NEW device: set ota url <old default> -> save -> reboot keeps it).
Notice text unchanged. Tests: ota_url_typo (+key set check; old default + key -> kept, not rewritten; other file on that
host without key -> kept, key set; loadcfg both spellings -> cleared; loadcfg other file -> kept), tel_cfg_repair (new
device: set + 2 reboots kept; NVS old default no key: cleared once, set again, reboot kept).
CHANGED EXPECTATION: tel_cfg_repair subcase 1 used ".../someone/Adru_ECU/main/f.bin" as the "old default"; under the
exact-tail rule that URL is kept, so the subcase now uses the exact earlier default path (it still checks the repaired
values written back once). ota_url_typo "written back once" additionally checks the key.
Before (committed sketch): written-back-once+key fails, set+reboot -> cleared at boot 2. Mutants migevery, notail, nosd,
nokeysave, keyonlycleared all KILLED.

## Item 5 (ota check NO_URL without WiFi) - DONE
otaPrecheck(): URL test before WiFi test. ota_url_typo + "empty URL, WiFi off/on: ota check / ota confirm -> NO_URL".
Before: WiFi off -> ota check EV:OTA_ERR|NO_WIFI. After: NO_URL in all four.
Behaviour change: `ota check` / `ota confirm` with an empty URL and WiFi off answer EV:OTA_ERR|NO_URL (was NO_WIFI for check).

## Item 6 (SD probe name) - DONE
sdLogUsed(): local name buffer; sdLogPath set only in sdStartFile(). Shim SD.h: simSdExistsHook (called on every
SD.exists()). tel_sd_swap "every log name used" + tel_logidx "ECU000..ECU149": sdLogPath unchanged during the search.
Before: 16 of 17 / 18 probes saw a probe name. After: 0.

## Item 7 (mixed STOP floods) - DONE (cheap part)
emergencyStop(): `Serial.printf("%s\r\n", ev)` (one write; Print::printf formats then writes once). The other STOP-handler
EV lines were already one write (TX_LIT). Comment at TX_ESS_RESERVE corrected. New scenario ser_stop_mixed (4 floods x
cold/hot x both availableForWrite modes): outputs off 234 us after the first line, before its first serial write; fuel/ign
off; no E05/E04/reset; longest pass <= 60 ms. Numbers (both modes identical) before -> after the one-write change:
  estop/alloff x750 cold 11.27 -> 10.62 ms (rx lost 178 -> 277), hot 26.14 -> 16.05 ms (2213 -> 2396)
  5 STOP words x300 cold 30.37 -> 22.33 ms, hot 31.17 -> 30.39 ms (rx lost 0)
  estop/status x500 cold 39.73 -> 25.72 ms (0), hot 42.38 -> 26.81 ms (794 -> 561)
  estop/estop#00/coolstop x500 cold 13.64 -> 10.77 ms (0), hot 18.84 -> 15.54 ms (1913 -> 2108)
  longest single write: 27.43 ms (5 STOP words hot) unchanged. RX bytes are still lost in some floods (accepted).
Mutant G5 (no per-pass bound): pass 945 ms -> KILLED by ser_stop_mixed.

## Item 8 (test gaps) - DONE
G5 -> ser_stop_mixed; G7 -> ser_stop_lines (estop / starter 1300 / estop in one pass -> 2 EV); G13 -> ser_stop_lines
(pump raise while busy -> BUSY, target unchanged; reduction executed); G16 -> ser_stop_lines fill sweep (fill 0..4000 B
step 8, only states with >= reserve+64 free: 'help' + 'estop' in one pass, EV write never waits; mutant: 44 of 501 waited);
T2 -> safety_trip2_e04_purge (direct tripEngine(3/5/6/7) while E02 latched with starter 1200: TRIP2 line, no purge,
starter kept - the other codes need fuel on, so only a direct call reaches them); E7 -> safety_estop_table (cold
starter 1600 + button 100 ms: EV:A03|START=1600, kept, PURGE=0); M5 -> ota_pending_window (loadcfg alone: no window,
one EV:OTA_CANCELED, OTA=OFF; later confirm flashes nothing). All six mutants + G5 KILLED.

## Item 9 (E03 UNCONFIRMED latch test) - DONE
test_trips.cpp "E03: no confirmed sample...": after the trip, fuel on + 5 s of good 700 C frames -> e03() true and
e03Text() "UNCONFIRMED" on all 500 calls, EGT valid again; fuel off -> false. Verifier mutant V6 (from
fix/review2/work/reverify-fw-egt/mut/mut.py): KILLED (held 35 of 500); survives the committed test file.

## Item 10 (replay without log folders) - DONE
test_replay.cpp: missing LogFileFromSD / PROJECT_CURRENT/Docs/BringUp_Logs -> failed check(s) "missing directory <path>
(recorded logs needed for the replay)" in the first replay test, no replay; percentile note guarded for an empty list.
tests/host/egt/run.sh: second run against an empty root must exit 1 and name the folder (committed code: SIGSEGV 139).
egt suite rows: 30 (unchanged with the logs present).

## Final verification (run once)
- CI toolchain (toolchain/compile.sh = --warnings all, esp32:esp32:esp32, core 3.3.11), sketch copy = current .ino +
  committed RpmV2.h + EgtGuard.h: default exit 0, 0 warnings, 1,227,819 B (committed 1,227,235 -> +584 B);
  bench (-DECU_ENABLE_ARDUINO_OTA=1 + placeholder password) exit 0, 0 warnings, 1,281,058 B (committed 1,280,482 -> +576 B,
  limit 1,290,000).
- tests/host/run.sh in the repo (nice 10): rc 0, "Host tests: 3 suite(s) passed (egt rpm sim), 0 failed";
  egt 30 tests 0 failed + "PASS replay without the log folders"; rpm 49 PASS/0 FAIL and 66 PASS/0 FAIL; sim 112/112 x2.
- Sim built with committed RpmV2.h: default 112/112, bench 112/112.
- SIM_UART_ALL=1: default 109/112, bench 109/112; SIM_UART_ALL=1 SIM_UART_CAP=1: default 109/112, bench 109/112.
  Only failures: tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp (known BUSY refusals) in every run.
STATUS: all 10 items done.
