# Independent re-verification: r2-fw-main (commit 4d50432, against 8f08115)

Verifier work directory: `fix/review2/work/reverify-r2-fw-main/`
- `tree/` = `git archive 4d50432` (the committed RpmV2.h of that commit), `base/` = `git archive 8f08115`
- `xbuild.py <name> <ino> [json subs]` builds `bin/<name>` = 4d50432 sim harness + `reverify.inc` (verifier scenarios,
  registered from `reverify_reg.txt`) with the given sketch (mutations applied); `mut.py <list>` runs mutant lists
  (`muts.txt`, `muts2.txt` -> `mut_result.txt`, `mut2_result.txt`)
- the repository was only read (no git write command, no edit); every compile / test ran with `nice -n 10`, at most 2 jobs.

## Suites (run by the verifier)

| suite | result |
|---|---|
| CI toolchain compile (core 3.3.11, `--warnings all`), default | exit 0, 0 warnings, 1,227,819 B |
| same, bench (`-DECU_ENABLE_ARDUINO_OTA=1` + placeholder password) | exit 0, 0 warnings, 1,281,058 B (limit 1,290,000) |
| `tests/host/run.sh` on the export of 4d50432 | rc 0: egt 30 tests / 0 failed + "PASS replay without the log folders"; rpm 49 PASS / 0 FAIL and 66 PASS / 0 FAIL; sim 112/112 (default) and 112/112 (bench) |
| sim `SIM_UART_ALL=1` | default 109/112, bench 109/112 - only tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp |
| sim `SIM_UART_ALL=1 SIM_UART_CAP=1` | default 109/112, bench 109/112 - the same three |
| dashboard harness / server checks | not run (lead: no dashboard harness on this shared machine; nothing in this work order touches dashboard or server) |

The lead's facts (a) are confirmed exactly (sizes, warnings, test counts).
New tests against the 8f08115 sketch (4d50432 harness): safety_button_interference FAIL (15), safety_button_supervisor
FAIL (4), egt_e03_unconfirmed_purge FAIL (7), safety_estop_table FAIL (4), ota_url_typo FAIL (14), tel_cfg_repair FAIL (8),
tel_sd_swap FAIL (2), tel_logidx FAIL (2); the item-8 gap tests pass there (the code was already right - they are pinned
by mutants instead).

## Items

### 1 E-stop button in the supervisor tick - FIX_INTRODUCED_DEFECT
What the lead asked for is in place and works: 4-read sample (180 us), two LOW ticks, gate `now - btnSvcMs > 40 ms`,
one report, no raw copy into `btnStable`, same-press window 300 ms with back-dating only while held. The four pulse
trains no longer cut with the loop running (verified also with loop passes of 2 / 5 / 10 / 20 ms: no supervisor cut),
no phantom 3 s hold, a 3.2 s hold that starts in a stall gives EV:A05, held-at-boot ignored.

NEW DEFECT (regression of this round, proven): `updateButton()` clears `supBtnArm` on every run, also when the loop
debounce has NOT accepted the press yet. If the loop saw the press late (one pass > ~20 ms when the press began), the
next pass comes < 30 ms later (no debounce accept) and clears the arm that the second LOW tick had just set, and a stall
starts right after it, then a press released before the following tick is lost completely: no cut, no report, fuel stays
on. On 8f08115 every such press was cut at the second LOW tick.
Experiment `rv_lostpress` (bin/fixed vs bin/base):
- 100 ms press starting 0.5 ms before a tick; loop gaps 23 ms, 29 ms, then a 700 ms stall:
  4d50432 "valve1 cut NEVER, EV:A0 0, BUTTON 0, fuelOn 1"; 8f08115 cut 50.5 ms after the press, one report.
- 139 ms press starting 40 ms before a tick; loop gaps 81 ms, 15 ms, then a 700 ms stall:
  4d50432 NEVER cut; 8f08115 cut after 90 ms.
- random sweep `rv_lostsweep` (400 patterns: 1-3 gaps of 5-45 ms then a 300-700 ms stall, press 100-160 ms): 4d50432 1 lost
  (101.6 ms press, gaps 44.7 / 25.7 ms, stall 386 ms), 8f08115 0, candidate fix 0.
Window: press length up to (first LOW tick - press start) + 100 ms, i.e. up to ~150 ms; needs the loop timing above.
Suggested fix (verified): keep the arm until the loop debounce owns the press or sees the button released -
`btnSvcMs = now;` at the top of updateButton() and, after the debounce block, `if (raw == HIGH || btnStable == LOW)
supBtnArm = false;`. With it: rv_lostpress cuts in all cases (100.5 / 140 ms after the press, one report), sweep 0/400,
full default sim 112/112 + both verifier scenarios pass, safety_button / _supervisor / _interference / _stuck_boot and
ser_deadlines pass. (It keeps the arm only while the loop's own read is LOW, so the extra false-trip window is the
accepted residual class (c).)

Other attack points (no defect): press during setup (supervisor not started, nothing energised); stalls >= 800 ms (E05
path unchanged); two-core races on btnSvcMs / supBtnArm / supBtnCut (a stale read can only produce a cut while the loop
is about to service the button; no lost flag: supBtnCut is consumed by the next pass); millis() wrap (signed / unsigned
differences everywhere). Report twice: only when the loop debounce accepts > 300 ms after the supervisor report (two
consecutive stalls) - by the 300 ms definition of the lead. Cut latency with the loop running: the loop debounce alone,
worst case about 110 ms with passes just under 40 ms (two ticks before: <= 100 ms) - consequence of the lead's design.
Pre-existing, for the docs owner (same counts on 8f08115): the loop debounce samples once per pass, so with constant
loop passes it aliases with periodic interference - 500.01 / 50 us is accepted as a press with 2-20 ms passes,
9970 / 500 and 9990 / 200 with 10-20 ms passes (`rv_interf_loop`); test (i) runs the loop every 250 us only.

### 2 E03 purge decision - FIXED
`emergencyStop()`: cause E03 -> `thermalHistory()`, report `EV:A03|EGT=ERR` (or START=, raised to 1300). E03 needs
`tripFuelOn()` for >= 1000 ms (EgtGuard timer resets with fuel off), so `outputsEverOn` is always true at an E03 -> purge
always armed; TRIP2 path (another trip latched) unchanged; purge already active is impossible under fuel (handover);
updatePurge() untouched. `egt_e03_unconfirmed_purge` fails on 8f08115 (EV:A04) and passes now. Mutants e03_no_rule and
e03_starter_noraise killed; `thermal = e03 ? true : ...` survives = equivalent (history always true at E03).

### 3 ESC calibration not "energised" - FIXED
`outputsEverOn` from `tripFuelOn() || ignCmd`. All three paths that clear `escCalActive` (escCalEnd, emergencyStop,
allOff) set the pump to 1000 us first, so fuel after a calibration (valve / pump commands) sets the history as before;
the supervisor and link-loss paths do not depend on it. Test fails on 8f08115 (pad max 1300) and passes; mutant
esccal_fuel killed.

### 4 OTA URL one-shot migration - PARTLY_FIXED
Correct: exact match (host + either spelling + exact tail), one-shot key `otamig` written with the URL on the first
boot (URL first, key second: a power cut between them repeats the harmless migration), no NVS write when the key exists
or when there is no config, `set ota url` kept across boots (saveConfigToNvs writes the key), deferred save still once.
`rv_url_powercut` (power off right after setup on the first boot) keeps the URL cleared.
Open part: `loadcfg` of a file that does NOT contain `otaurl` still clears a URL the operator set to the earlier default
(`validateConfig("SD")` tests the URL in RAM, not the file's). `rv_url_loadcfg_other`: `set ota url <earlier default>`,
`/ECUCFG.TXT` = `pegtmax=740`, `loadcfg` -> otaUrl '' with "CFG(SD): otaurl old repository default" notice. The lead's
text clears it only "in a file imported with loadcfg" and keeps a URL the operator set. Low.
Surviving non-equivalent mutants: nohost (host prefix removed), norepo (repository-name test removed), nourlwrite
(migration writes only the key, not the cleared URL: a power cut before the deferred save brings the earlier default
back at the next boot - killed by rv_url_powercut). `migalways_write` survives but is equivalent under the NVS model
(identical values are not rewritten).

### 5 NO_URL before NO_WIFI - FIXED
otaPrecheck() order changed only; ota confirm keeps refuseLive -> EGT -> cancel-on-change -> NO_URL -> no pending ->
precheck. Test fails on 8f08115, mutant precheck_order killed.

### 6 SD probe name - FIXED
Local buffer; also covers the card-swap path in the SD task (line 1394). Tests fail on 8f08115 (16/17 and 18 probes);
mutant sdprobe_global killed.

### 7 Mixed STOP floods - FIXED (cheap part)
`Serial.printf("%s\r\n", ev)` = one write, same bytes; comment corrected; `ser_stop_mixed` passes (pass <= 60 ms,
outputs off first). The one-write change itself is not pinned: mutant println_pair survives every scenario (low).

### 8 Test gaps G5/G7/G13/G16/T2/E7/M5 - FIXED
Tests present and passing; they pass on 8f08115 as expected (behaviour already right) and are pinned by the engineer's
mutants.

### 9 E03 UNCONFIRMED latch test - FIXED
Verifier mutant V6 applied to EgtGuard.h: new test file FAIL ("held 35 of 500 calls"), 8f08115 test file 30/0 (survives).

### 10 Replay without log folders - FIXED
New binary: empty root rc 1 naming both folders; only the SD folder present rc 1 naming the telemetry folder. 8f08115
binary: empty root SIGSEGV (rc 139).

## Own mutants (sketch of 4d50432)
Killed: gate200, nospread, tworeads, win20, cutmsalways, e03_starter_noraise, nosavekey, onlyardu, nogate, b2_onetick,
rawcopy, noarmkeep, bootminus1, e03_no_rule, sdprobe_global, precheck_order, esccal_fuel.
Survived, NON-equivalent (test gaps):
- gate0 (`now - btnSvcMs > 0`): the sim loop runs every 250 us; killed by rv_interf_loop (2 ms passes, 9970/500 -> cut).
- heldnoclear (`if (raw == HIGH) supBtnHeld = false;` removed): ALL-OFF 2.35 s into a new press (held at the stall end,
  released 15 ms later, pressed again 85 ms after) - killed by rv_heldclear.
- win3000 (same-press window 3 s): a separate press 0.3-3 s after a supervisor report would not call emergencyStop - with
  the 1.5 s estop hold the operator can re-energise before it; nothing pins the 300 ms upper bound.
- nohost, norepo, nourlwrite (item 4), println_pair (item 7).
Survived, equivalent: noearlyret, noreportedclear, svcinit0, e03hist_true, migalways_write.
