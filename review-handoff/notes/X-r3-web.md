# X-r3-web notes (round 3 dashboard)
## Status log
- start: branch 1bcac04, diff vs d44718f for my paths empty. Reading reports.
- W3-1 DONE: maskSecrets = firmware parse (sketch regex, checked vs handleCommand set wifi l.2320-2350 of 1bcac04). q1 old 4/1 -> new 5/0.
  New harness/mask_fuzz.js (node mask_fuzz.js; exports used by s35). s35: +2 console checks, table (21), fuzz in page (295149 lines).
  s35 new 54/0, page d44718f 50/4. Own mutants M1..M5 (work-r3-web/mut) all killed by fuzz (0 leak / diff on fixed page).
  Other places checked: no adv-line history; toasts use maskSecrets or no text; localStorage only autoscroll flags; aiRedact untouched.
- W3-2 DONE: starter-only branch uses delayed check (DUAL_CONFIRM_MS, refusedSince starter, busyAtStart/busyOpenedAt) + no toast without writer. s31 +6 checks (open episode, episode opens after step, control, refusal, reconnect (V20), USB lost).
- W3-3 DONE (no page change): s37 part 4 + NVS Saved line, part 7 boot loop, part 8 link-lost then boot lines. s31 reconnect part (V20).
- W3-4 DONE (no page change): s33 restart-cause section (button, REFUSED/OTA_ERR/CANCELED/NO_NEW_VER, >3 min via performance.now shift, egtAfter branch), s33 Wi-Fi chip other WIFI: lines; s31 A05 pointer (A05 intended: hotHint(true)), purge running A01 short note.
- W3-5 DONE: isLoopbackHost strips one trailing dot, 0.0.0.0; s33 table extended.
- mutants: work-r3-web/vmut3.py (V.. + M/R/L own). running next.
- README updated (mask_fuzz.js run line; s31/s33/s35/s37 rows). Page comment of isLoopbackHost names 0.0.0.0.
- mutant runs started 01:58 UTC (mutA.log / mutB.log in work-r3-web); after that: q4 probe, then full run (nice -5, alone).
- mutants (vmut3.py, 29): ALL KILLED: V5 V6 V11 (s37), V20 V21 V22 V61 V62 (s31), V30-V35 V37 V60 V63 (s33), M1-M5 (s35), R1-R5 (s31), L1 L2 (s33).
- acceptance a: q1 old 4/1 -> new 5/0; q4 old 0/1 -> new 1/0; s35 old 50/4 -> new 54/0; s31 old 51/4 -> new 55/0 (W3-2 checks).
- full run started (nice -5, alone) -> work-r3-web/full.txt
- changed existing assertions: s33 loopback table (more hosts, label) = stronger; s37 part 4 one more emitted line = stronger. None weakened.
- FULL RUN 02:17:47-02:31:22 UTC alone, nice -5: TOTAL 1008 pass, 0 fail in 37 scenarios, ALL PASS (work-r3-web/full.txt). node mask_fuzz.js exit 0.
- status: DONE (structured answer next)
