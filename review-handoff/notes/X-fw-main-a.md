# X-fw-main-a - main sketch part 1 (stop paths, serial gate, E-STOP table)
Owner files: PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino, tests/host/sim/**, tests/host/run.sh.
Work dir: SCR/fix/work-main-a/ (scratch copies, experiments).

## Status log
- started: read order, curated-final-fw (D, B fw-egt-3, G, F proto-3), A14, X-fw-egt, X-fw-rpm notes,
  fw-boot-safety(.verify), fw-proto.verify.
- Plan / order: (0) e03Text() sketch change (fw-egt ask); (1) sim UART model (fw-boot-safety-5); (2) serial gate
  (fw-boot-safety-1 + fw-proto-1 additions + txmin/rxdrop); (3) fw-boot-safety-4; (4) button in supervisor tick (MISSED-1);
  (5) help line (-2/-3); (6) MISSED-3 E04-while-latched; (7) E-STOP table A14a + purge-speed raise; (8) contract-3 texts;
  (9) fw-proto-3 STOP rescue.

## Progress (dev tree SCR/fix/work-main-a/dev/tree; repo holds only the e03Text() line until sync)
- e03Text(): repo sketch line `EGT_INVALID|FAULT=%s` uses egtGuard.e03Text(); repo sim run.sh green with it (32 s).
- UART model (harness.cpp, dev tree): IDF 5.5 NOSPLIT ring 4096 (12 B event item + <=1020 B data items, 8 B header,
  4-aligned, wrap, freed when the last byte enters the 128 B FIFO), availableForWrite formula + SIM_UART_CAP=1 (2020 cap),
  println = 2 writes, simTxMaxBlockUs. SIM_UART_ALL=1 enables 115200 timing for every scenario.
- BEFORE (old sketch, new model): rpm_cadence E06 90.1 ms after crossing, TX wait 70.8 ms, RPM gap 59.1 ms (= verifier).
  bursts on a running engine (longest pass / longest write / RPM gap / outcome):
  cfg x250 12237 ms / 15.3 ms / 12208 ms / task-WDT panic; showcfg x120 5972 / 15.1 / 5937 / supervisor cut;
  help x200 1661 / 88.5 / 1649 / E05; x x300 1133 / 7.9 / 1125 / E05; pump off x100 2883 / 31 / 2852 / E05;
  valve2 off x100 2914 / 30.8 / 2882 / E05; mixed 4372 / 88.5 / - / 238 RX bytes lost.
  deadlines: E06 never (supervisor cut instead); estop valve LOW 787 ms, EV line 5921 ms after the line; button cut 779 ms;
  purge + cfg x250: panic, starter pad 0.
- AFTER (dev sketch, both availableForWrite models): every burst: longest pass 0.07 ms, longest write 0 ms, RPM gap 0.32 ms,
  no E05/E04/panic, no RX loss; cfg x250 5 executed / 240 dropped (reported), showcfg x120 5/115, help x200 2/198,
  x x300 28/272, mixed 7/173. Deadlines: E06 39.7 ms; estop valve LOW 141 us after the line; button cut 30.1 ms;
  purge survives cfg x250 (starter 1300). rpm_cadence: E06 39.1 ms (6 x help paste) / 33.5 ms, RPM gap 321 us, TX block 0.
- Changed expectations of existing scenarios (each because of A14):
  safety_supervisor_stall: after a 1.2 s stall the EGT sample is stale (invalid) and fuel was on -> thermal row ->
    EV:A03|START=1300 (running 1250 raised) + purge (was START=1250).
  safety_button_stuck_boot / egt_estop_purge / ota_block_wdt / cmd_stale_rx / safety_purge(a): the purge-with-EGT-invalid
    paths now need mayBeHot; the scenarios create it (EXT / SW reset, or a valid EGT >= 80 C seen first) so the purge
    paths stay covered; the power-on/never-energised row 2 is covered by the new estop_table scenario.
  safety_purge_cancel: operator estop with a running starter on a cool engine -> starter kept, NO purge timer (row 3).
  tel_single_write: status grammar + ` | txmin=<n> | rxdrop=<n>`; tel_help_cfg + rpm_cadence: help burst -> printed /
    busy line / BUSY-refused (counted by EV:RX_BUSY).
- SIM_UART_ALL=1 over every scenario: 93/96; tel_help_cfg (earlier output still in the ring: 0 printed), cmd_deferred_nvs
  and rpm_rpmfilter_clamp paste > 5 CONFIG_DATA-answering setters 5 ms apart -> refused BUSY + EV:RX_BUSY by design (A14 b).
  The dashboard's own sequences (<= 5 lines per group) are never refused: ser_dash_seq in both models.
- Deviation (fw-proto-3): the rescue is skipped when the whole stripped line is ANY STOP (not only the same STOP):
  `e<ctl>stop` runs estop only - a glitch inside "estop" must not add an alloff that cancels the cooling purge.

## New scenarios (all fail on the HEAD sketch, pass on the fixed one; ser_dash_seq / tel_help_cfg are guards that also pass before)
- ser_burst, ser_deadlines, ser_stop_lines, safety_button_supervisor (serial gate, STOP order, button in supervisor tick)
- ser_dash_seq (dashboard sequences in CRC mode: never BUSY, both availableForWrite models)
- safety_estop_table (rows 1..4 incl. TC unplugged + button -> EV:A04 no starter motion; starter 1600 cold / TC unplugged
  + estop -> still 1600 after 30 s, PURGE=0, ign on / valve+pump accepted; E04 starter alone -> purge timer, COOL_DONE;
  TC fails mid-run -> E03 purge; task-WDT reset + TC unplugged -> purge; igniter energised earlier -> purge; hot -> purge)
- safety_estop_raise (hot + starter 1010 -> EV:A03|START=1300, PURGE=1; 1600 kept; E02 trip with 1010 -> raised)
- safety_trip2_e04_purge (E02 latched, operator starter 1500, link lost -> one EV:TRIP2|E04, purge timer, COOL_DONE;
  second loss: no TRIP2 line, timer again; `starter 1200` takes over)
- safety_alloff_warning (cold: no warning; hot: one WARNING line; 3 s hold while hot; EGT invalid after hot -> EGT=ERR)
- cmd_rx_rescue (pump 1500<ctl>estop -> estop, pump never > 1300; status<ctl>estop; estop<ctl>estop one EV;
  e<ctl>stop -> estop only; CRC-valid lines with a leading glitch run)
- egt_e03_unconfirmed (FFFFFHLHLHH loose-connector pattern, fuel on -> ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED; HEAD
  printed FAULT=OPEN)
- HEAD sketch against the new sim: 88/102 (fails: the 13 above that test new behaviour + safety_supervisor_stall,
  safety_purge_cancel, tel_single_write, rpm_cadence whose expectations changed).

## run.sh decision
tests/host/run.sh: each suite runs under `timeout --kill-after=10 $HOST_SUITE_TIMEOUT` (default 1200 s, 0 = no limit,
non-numeric -> exit 2); a stopped suite is reported "FAIL (stopped after the N s limit)"; without `timeout` the suites
run unlimited with a notice. Tested on a fake tree (2 s limit / sleep 30 -> FAIL stopped; 0 -> no limit).

## Repo sync
Dev tree copied into the repo (sketch, tests/host/sim/*, tests/host/run.sh). Repo sim run.sh: 102/102 in both builds
(38 s). SIM_UART_ALL=1 (and with SIM_UART_CAP=1): 99/102 - the same three by-design refusals as above.

## Final verification (repo tree)
- CI toolchain compile, 0 warnings: default 1,223,707 B (baseline 1,221,223, +2,484); bench (ArduinoOTA) 1,276,918 B
  (baseline 1,274,394, +2,524) -> 13,082 B left under the 1,290,000 budget for part 2.
- tests/host/run.sh: 3 suites PASS (egt 30, rpm, sim 102/102 in both builds), 76 s.
- Open (not my files): PROJECT_CURRENT/README.md EV:A04 row text ("máy nguội <= 80 C") no longer covers row 2 (EGT
  invalid, nothing energised since a power-on boot); protocol docs should list ERR:REFUSED|BUSY, EV:RX_BUSY|DROPPED,
  status txmin/rxdrop, the WARNING and [BUTTON] lines, EV:A03|START=1300 raise.
- Not done (outside the decision text): a STOP before the first control byte of a merged line (`estop<ctl>status`)
  is not rescued - only the segment after the last control byte is (A14 k as written).
