# X-r3-fw-main notes (engineer, pass 3: stop-button path, loadcfg URL, mutant pins)
Work dir: fix/r3main/ (tree/ = git archive 4d50432 + my files synced by sync.sh; bin/; mutants)
Owned: PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino, tests/host/sim/**. RpmV2.h / tests/host/rpm: NOT mine.

## Status
- [ ] item 1 (button: supervisor independent of loop; one report per press; tests i..vii)
- [ ] item 2 (loadcfg clears earlier default only when the file has otaurl)
- [ ] item 3 (pins: nohost, norepo, nourlwrite, println_pair)
- [ ] suites (2 compiles, run.sh, SIM_UART_ALL)

## Design (item 1)
- supervisorTick: gate + supBtnArm + btnSvcMs removed; cut = `supBtnLow >= 2` and fuel/ign on (as 8f08115); sample reads at
  0/60/99/177 us (SUP_BTN_READ_US); HIGH sample sets `supBtnHigh`; first cut stores supBtnCutMs and clears supBtnHigh.
- loop: `btnSupPress` (set when buttonSupervisorCut reports; cleared only by a release: loop read HIGH or supBtnHigh).
  Debounce accept: btnSupPress -> no report, btnPressMs = supBtnCutMs; else buttonEstop(). NOT cleared at accept (so a
  re-raised cut flag of the same press is recognised). buttonSupervisorCut: guard 200 ms (existing) + guard
  `btnSupPress && nothing energised` (cut flag raised again for an already reported press: race supervisor fuel check vs
  loop report). BTN_DEBOUNCE_MS moved back to the button section.
- extra (priority 2, false A05): hold fires only while raw == LOW (a press released during a stall no longer gives
  ALL-OFF when the loop resumes after 3 s; back-dating to the cut made that window larger).
- tests: new tests/host/sim/scenarios_button.inc (read hook = level function of time, simPinReadHook/simPinWriteHook/
  simTimerNow in shim+harness). button_press_gaps (fixed rv_lostpress x2 + lead pattern + 20 ms-before-stall),
  button_press_sweep (3000 cases, ~3 s). 4d50432 sketch: gaps FAIL 4/4 (3 lost), sweep 892/3000 broke a rule; 8f08115 passes.
- more tests: button_hold, button_race (write hook runs a loop pass inside the supervisor tick), button_interference
  (stalled loop trains + 12 spike periods x 20 phases x 201 ticks, 48255 probes, 0 LOW samples; equal-spacing mutant: 30 us
  period -> 401 LOW samples), button_residual (9970/500: stopped, 1 report, purge kept, no A05 - running and stalled).
- existing changed: safety_button_interference: 9970/500 removed from the "no cut" list (now the residual scenario);
  "pressed again after the stall" now expects TWO reports (300 ms same-press window removed); 6 s after-cut pulses now
  3 trains (9970/500, 500.01/50, 10010/100). safety_button_supervisor: texts only (177 us, residual note).
- full default sim 118/118 (private tree, committed RpmV2.h).
- 4d50432 sketch with new tests: gaps 4/4 FAIL (3 lost), sweep 892/3000 (lost 19, later 873 (>1 ms 308)), hold 5 FAIL,
  race 4 FAIL (incl. re-energise while held: 4d50432 gate kept fuel on), interference spike FAIL, residual PASS. 8f08115: gaps+sweep pass.
- mutants (mut1_result.txt, mut1b_result.txt): all 17 killed (equal_spacing, one_read, count1, gate_readded,
  no_loop_high_clear, no_sup_high_clear, hold_not_backdated, hold_backdated_new, rawcopy, guard200_unbounded, no_guard2,
  guard2_unconditional, hold_no_raw, suphigh_never_reset, boot_low_counts, new_press_window_300/3000).
- ITEM 1 DONE (pending final suites). Next: item 2, item 3.
- ITEM 2 DONE: loadConfigFromSd sets otaUrlMigrate = (file had an otaurl key) around validateConfig("SD");
  validateConfig clears only `if (otaUrlMigrate && otaUrlOldDefault(otaUrl))`. Test in ota_url_typo (fails on 4d50432).
- ITEM 3 DONE: ota_url_typo + other host / other repo (NVS and loadcfg), power cut after setup on the first boot
  (rebootKeep, forward-declared in scenarios_ota.inc); safety_estop_single_ev checks each EV:A0x is one UART write.
  mut2_result.txt: nohost, norepo, nourlwrite, println_pair, loadcfg_clears_always, loadcfg_never_clears all KILLED.
- NEXT: review diff, CI compiles (default + bench), run.sh in private tree, SIM_UART_ALL default+bench.
- verifier experiments on the new sketch (xbuild.py, -DRV_BASE): rv_lostpress, rv_lostsweep, rv_heldclear,
  rv_url_loadcfg_other, rv_url_powercut PASS. rv_interf_loop (slow loop passes 2/5/10/20 ms, 10 s): new = 4d50432 counts
  except 9970/500 at 2 and 5 ms passes (1 stop each = accepted residual, supervisor); 500.01/50: 10 reports at every pass
  length in ALL versions (loop debounce aliasing, pre-existing, docs). Files interf_loop_4d.txt / interf_loop_8f.txt.
- CI compile default: exit 0, 1,227,807 B (4d50432: 1,227,819).

## Final verification (private tree = git archive 4d50432 + my sketch/sim files; committed RpmV2.h of 4d50432)
- CI compile (core 3.3.11, --warnings all): default exit 0, 0 warnings, 1,227,807 B (-12 B vs 4d50432);
  bench exit 0, 0 warnings, 1,281,030 B (-28 B; limit 1,290,000). Logs: fix/r3main/compile_{default,bench}.log
- tests/host/run.sh: rc 0, 3/3 suites: egt 30/0 + replay-without-folders PASS; rpm 49/0 + 66/0; sim 118/118 default
  and 118/118 bench (fix/r3main/runsh.log, 80 s).
- SIM_UART_ALL=1: default 115/118, bench 115/118 - only tel_help_cfg, cmd_deferred_nvs, rpm_rpmfilter_clamp.
- Status: items 1, 2, 3 done. Residuals for docs: see the structured result (open_issues).
