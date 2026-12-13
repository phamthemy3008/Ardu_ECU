# Docs check (independent checker) — documentation against the code at 85a7fe9

Code checked: firmware `PROJECT_CURRENT/Firmware/ECU_ManualV1/{ECU_ManualV1.ino,RpmV2.h,EgtGuard.h}`, dashboard
`PROJECT_CURRENT/Tools/index.html`, `server.js`, `.env.example`, `.github/workflows`, `tests/host/**`.
HEAD at the end of the check: a486450 (review-handoff only on top of dbadd77 / 85a7fe9).

## 0. Working tree at the end of the check

`git status --short`: doc files only from this workflow (README.md, PROJECT_CURRENT/README.md, Docs/CHANGELOG.md,
Docs/EGT_GLOWPLUG_GROUNDING.md, Docs/RPM_FRONTEND_REWORK.md, Docs/STARTER_MOTOR_IMPLEMENTATION_GUIDE.md, new
Docs/BENCH_DRY_RUN_CHECKLIST.md, new tests/host/README.md) PLUS `tests/host/rpm/policy_tests.cpp` (+117/-1, new
P18ah.. rows "ppr 1 after a doubling of the reference"). That test file was NOT touched by the docs writer or by this
checker: it is the parallel RPM round-5 job (order-r5-fw-rpm, owns `tests/host/rpm/**` and RpmV2.h comment lines).
Firmware, dashboard, server, CI and `.env.example` have no uncommitted change. Lead: commit the doc files separately
from the round-5 test file. After round 5 is committed, refresh the test numbers in PROJECT_CURRENT/README.md
("Kiểm thử" table) and tests/host/README.md (policy_tests PASS/INFO counts, mutate accepted list) — they quote the
85a7fe9 numbers (rpm_tests 49/0/1, policy_tests 100/0/7, 187 mutants).

## 1. What was run (all on localhost, nice'd, single scenarios)

Host simulation (tests/host/sim, built in scratch with `nice -n 10 g++ -std=gnu++17 -O1`), single scenarios, all PASS:
safety_boot_report, safety_estop_table, safety_estop_raise, cmd_link_fuel, cmd_link_idle, egt_refusals,
egt_estop_purge, rpm_a5, safety_latch_ack, safety_purge, safety_alloff_warning, safety_button,
safety_button_stuck_boot, egt_e03, cmd_refusals, ota_refusals. Lines compared with the checklist / README:
- boot: `booted` -> `Boot EGT` -> `EV:BOOT|RST=..|VER=8.0|PROTO=2|BUILD=..` (4.423 s);
- E-STOP cold with starter running: `EV:A03|START=<us>`, PURGE=0; button: `EV:A04` then `-> [BUTTON]: ...`;
- link loss: `EV:A03|START=1500`, `ERR:E04|LINK_LOST|MS=3000`, `EV:LINK|DISARMED`, COOL_DONE 5 s below 80 C;
- EGT invalid: `ERR:REFUSED|EGT_INVALID|valve1 on` / `valve2 on` / `pump`; E03: `EV:A03|EGT=ERR` then
  `ERR:E03|EGT_INVALID|FAULT=OPEN`; purge without a valid EGT: COOL_TIMEOUT at 60 s;
- NO_ROTATION: `ERR:REFUSED|NO_ROTATION|ign on`, `...|pump`, `EV:A01`;
- trip + ack: `ERR:E02|PEGT=..|EGT=..`, `TRIP_LATCHED` refusals, `EV:ACK|E02`, `EV:ACK|NONE`, `ENGINE_LIVE|ack`;
- ALL-OFF hot: `EV:A05` + the WARNING line.

Dashboard harness (review-handoff/web/harness, `nice -n -5`, ECU_BOOT_APP0 set, no run_all.js running), single
scenarios, 0 FAIL: s37_ecu_boot_grace 24, s03_estop_latency 36, s10_protocol_ui 32, s31_busy_hot_engine 55,
s06_heartbeat 35, s35_adv_cmd 54 (236 checks). Outputs in `fix/review2/chk/h_*.txt`.

Own RpmV2 low-speed simulation (`fix/review2/chk/lowspeed.cpp`, synthetic clean pulse train through the real header):
acquisition window 500 ms (`collect(..., 500000u, ACQ_N=8)`); clean-signal acquisition at ppr 1 about 860-880 RPM
(10 % duty), ~900 (50 %), ~1000 (90 %); ppr 2 about 440-500 RPM; coast-down OK -> NONE at about 438-502 RPM.

Starter-guide LEDC sketch compiled with a host shim for core 3 and core 2 (`g++ -Wall`, no warnings) and run once:
"Target reached at 1450us - holding max 10 s", then "STOP (10 s hold over) -> 1000us".

Not run (by instruction or not needed): run_all.js, tests/host/rpm/mutate.sh, full run.sh (the lead's clean-clone
numbers are quoted as given), any request to a non-local host.

## 2. Fixes applied by the checker (doc files only)

PROJECT_CURRENT/README.md
1. Start sequence item 15: "khi đề chưa quay (bugi bật, bơm chưa chạy): chỉ tăng Đề" (index.html start step).
2. Server setup: 503 when ADMIN_TOKEN is missing / shorter than 16 characters / contains whitespace; 401 wrong token;
   429 after repeated failures (server.js order).
3. Item 13 (upload): application/octet-stream only, 64 KiB..1,310,720 B, first byte 0xE9, app descriptor 0xABCD5432
   at offset 32, else 400 / 413 / 415 and nothing saved; rate limits /api/* and /firmware.bin 120 per minute, admin
   10 per minute, 5 failed authentications per minute -> 429 with Retry-After.
4. `ERR:E03` row: E-STOP line is `EV:A03|EGT=..` or `EV:A03|START=<us>` when the starter is running.
5. ppr 2: "below half the limit: 0" refined to "at 0.30 x limit: 0; just below half the limit (0.35..0.49 x) with
   dense bursts (>= 1 per second): about 0.3 per minute (present in every earlier version)" — reverify-r3 §4.5 wins
   over the lead's J.1 line.
6. "Cả hai ppr": the 80 ms ride-through qualified (ppr 1; ppr 2 only below half the limit), as pinned by the
   tBurstShort comment of policy_tests.
7. Clean-signal acquisition "khoảng 1 150 RPM" -> "khoảng 900–1 000 RPM với ppr 1 tùy độ rộng xung (mô phỏng)".
8. ppr 1 limit from reverify-r4 (new defect 1) / SPEC A22 a: a real 1.8..2.2 x step after a gap / noise burst / an
   established pair is not believed until the old reference expires (RELOCK_MS 2 s), E07 if qualified; after an
   established pair with random pulse loss the E06 value can be 0 for about 1 s (18 / 5760 targeted runs later, 10 by
   > 100 ms; 12,064 crossings: 61 later, 6 earlier, none missing). Two over-long lines rewrapped.

PROJECT_CURRENT/Docs/CHANGELOG.md (Unreleased)
9. Masking line: the console masks the Wi-Fi password in `set wifi ...`; the assistant export additionally masks
   Wi-Fi name, IP and URL; admin token kept in sessionStorage (earlier text implied the console masks SSID/IP/URL).

PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md
10. Step 7: SD-log cross reference "(bước 16)" -> "(bước 17)".
11. Step 15.5: with the starter at 1100 us (LIVE=1) "📂 Tải Config SD" and the advanced box are locked
    (`data-live-lock`), so the page never sends `loadcfg`; `ERR:REFUSED|ENGINE_LIVE|loadcfg` only from a separate
    serial terminal.
12. Step 16.3: "🔎 Kiểm Tra Bản Mới" is locked while LIVE=1; ENGINE_HOT tested with starter off and thermocouple
    heated above 100 C -> `ERR:REFUSED|ENGINE_HOT|ota check`.
13. Step 2.2: banner names the kept "starter running" state; cooling button only when EGT > 100 C or invalid.
14. Step 5.3: Valve 1 pressed while the button is held: within 1.5 s of the last cut
    `ERR:REFUSED|ESTOP_HOLD|valve1 on`; later it is cut again and reported; EV:A05 starts a new 1.5 s hold.
15. Step 11.2: 1 150 -> "khoảng 1 000 RPM".

PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md
16. Safety note (line 13): pump motor unplugged from the pump ESC, or suction line out of the tank and outlet into a
    catch container; never open the fuel line at the engine.
17. SIG row "~900–1 150" -> "~900–1 000"; RNOISE row adds AMBIG / UNTRUSTED with meanings.
18. §4 range: window 400 ms -> 500 ms; threshold ~900–1 000 RPM by duty (ppr 2 ~450–500), marked as simulation.
19. M0.3 and §9 `set ppr`: recommend ppr 1 unless a scope shows two near-equal, evenly spaced (±15 %) pulses at
    several speeds; reason given (ppr 2 errs toward under-read).

PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md
20. §2 second-path list adds the RPM sensor board on the engine body (hw-docs-9).
21. §2 statistics (hw-docs-6, hw-docs-M3): 71 newer-firmware logs, 45,395 rows, 50 invalid, 0 with pump running;
    the ECU222 episode is a starter-only cool-down spin (1260 us, glow OFF, ~28 s span, ~21 s invalid); 200 older logs
    66 invalid, 4 isolated with pump running; cause unknown (old firmware did not log fault bits).
22. hw-docs-M5: "one of two" -> "one of three" (third: grounded junction whose sheath has no DC contact with the
    body); new step T1b (sheath-to-body ohms with the probe fitted, repeat after re-mounting).
23. T2 (hw-docs-8/9): measure DC volts first (≈ 0 V), then ohms; ~0 Ω diagnosis also names the RPM board bracket.
24. §6 firmware text corrected: three E03 rules (>= 1 s invalid, >= 13/24 bad reads, >= 1.8 s without a confirmed
    sample -> FAULT=UNCONFIRMED); purge rule (EGT > 80 C or invalid with a history that does not rule out heat; E03
    always uses the history); E02 = 2 of the last 3 samples, provisional samples vote but cannot complete a trip.

PROJECT_CURRENT/Docs/STARTER_MOTOR_IMPLEMENTATION_GUIDE.md
25. esccal advice (hw-docs-7): unplug the ESC batteries first; if forced powered: remove the starter coupling and
    unplug the pump motor (or suction line out of the tank, outlet into a catch container); never open the engine-side
    fuel line, with the reason.
26. Version 1 (AVR) sketch: hold forever -> 10 s hold, then 1000 us and halt.
27. Version 2 (LEDC) sketch rewritten (hw-docs-M4): preconditions, `ESP_ARDUINO_VERSION_MAJOR` gate (ledcAttach /
    ledcWrite(pin) vs ledcSetup + ledcAttachPin + ledcWrite(channel)), HOLD_MS 10000 then 1000 us, 's' stops at once,
    clamp 1000..2000; raw LEDC, no Servo library (CLAUDE.md).
28. §3.3 step 2: preconditions added.

## 3. Mismatches NOT fixed (code side or outside the doc scope) — see the structured result

- (low) server.js assistant prompt (commit 9764ee5), RNOISE AMBIG sentence: describes the drop as a fast change; in
  RpmV2.h the 0.4..0.625 x drop against a reference <= 2 s old has no rate condition, only the 1.6..2.5 x rise needs
  > 20,000 RPM/s. The other nine sentences of 9764ee5 match firmware and dashboard.
- (low) `.env.example` line 18 names a specific tunnel product; neutral wording suggested. server.js comments mention
  the same product (comment only).
- (low) firmware HELP_TEXT omits accepted aliases (`cfg`, `set rpmcal` no-op, `scan wifi`, `check ota`,
  `set ota check|confirm|cancel|host`, `esccal off`, `set wifi disconnect`). The README command table lists them.
- (low) dashboard loopback warning text does not name 0.0.0.0 and `[::]` is not treated as local (accepted K.2,
  documented in README known limitations).
- (note) `VER=8.0` appears in doc tables; it will go stale after the next CI version bump.
- (note) root README carries an Issues URL with the repository owner's account; present before this change-set.

## 4. Binding lists — item by item

docs-carry-forward.md (K over J over B.4 and F):
- A.1–A.5 stop button: PROJECT_CURRENT/README.md item 5 (50 ms, 4 reads 0/60/99/177 us, ~100 ms, 106.8 ms bound,
  one report per press + per re-energise cut, 3 s hold from the reported cut) and "Giới hạn đã biết / Nút dừng cứng"
  (a)–(g) plus round-5 items (E05 twice, one 50 Hz frame); A.4 E-STOP table in README; checklist presses the button
  before every start and expects `-> [BUTTON]`. Done.
- B.1–B.3: README RPM section and telemetry legend (PAIR, RNOISE incl. AMBIG / UNTRUSTED, W07 / W08, E06 / E07).
  Done. B.4 a–f: superseded by J.1 / K.1 where they differ; B.4 a per-minute rate replaced by J.1 figures; B.4 c / d / e
  present ("cả hai ppr"); B.4 f superseded (187 mutants).
- C.1–C.3: README E03 row / EGT doc §6 (three rules, UNCONFIRMED, EV:A03|EGT=ERR); help-line gap of EV:A04 noted;
  grounding notes kept per HW_DECISIONS.md. Done.
- D.1–D.4: README serial section (BUSY, RX_BUSY, txmin / rxdrop, STOP first), esccal start, pump refused with both
  valves closed, %XX scan names, EN reset reads POWERON. Done.
- E.1–E.4: README OTA section and known limitations (empty default URL, x-MD5 / 304, access-proxy exemption stated
  without host, refusal order, old firmware does not fill config). Done.
- F.1–F.3 and F.a–h: README dashboard section; F.h harness count superseded by K.2 (1008 / 37). Done.
- G.1–G.2: README server section (admin token, upload checks, rate limits, 413 + close) and .env.example. Done
  (checker added the token / upload / rate-limit details; .env.example wording item reported).
- H.1–H.4: checklist (EN capacitor / separate USB-UART, RC filter, front-end rework, nothing run on hardware at the
  top). Done.
- I.1–I.3: tests/host/README.md; numbers superseded by K (187 mutants, 1008 / 37). Done.
- J.1: per-minute figures in README; "below half the limit 0" REFINED (reverify-r3 §4.5 wins: 0 at 0.30 x, ~0.3 per
  minute at 0.35..0.49 x with dense bursts); four ppr-2 limits listed; recommendation ppr 1. Done.
- J.2: README / CHANGELOG use the verifier's list; round-2 masking gap not described as a feature (checker corrected
  the CHANGELOG masking line). Done. J.3: prompt not edited; checked under K.3.
- K.1: README ppr-1 text (627 / 601 -> 0 of 960, 492 -> 499 / 720, limit (4) ppr 2 only), rpmfilter floor note (i),
  steep-ramp display lag (ii); r4 report numbers win and the r4 new limit added (fix 8). Done.
- K.2: README / CHANGELOG / known limitations (masking in every accepted form, start-sequence toasts, loopback note
  incl. `localhost.` / 0.0.0.0; open networks named off / disconnect; `[::]`; warning text). Done.
- K.3: ten sentences re-read against code: nine OK, AMBIG sentence reported (low, code side).

curated-final-docs.md:
- §1 checklist items: reconnect / auto-reset on every PC, txmin / rxdrop, rpmdetail pickup check, T1 / T1b / T2 and
  unplugged thermocouple, every stop tried dry, hot-engine cooling button, OTA set-up incl. bypass for the firmware path
  and USB test before publishing, SD before power-on. All present.
- §2 known limitations: all listed items present in README "Giới hạn đã biết".
- §3 protocol tables: BUSY, RX_BUSY, OTA_BUSY (bench), NO_URL, NO_MD5, OTA error tokens, %XX SSIDs, E-STOP table,
  third E03 rule, AMBIG, status additions, Lệnh nâng cao, 2-click rule. Present.
- §4 hardware: DTR/RTS note with "page orders the signals but cannot control the driver" (README line ~80); RPM
  front-end precondition covered by RPM doc P4 ([ĐO] tone in 15 / 71 SD-log sessions) and README known limitations.
  The "6 of 17 fuelled sessions" figure was not re-derived and is not added.

curated-docs.md (re-checked, still true):
- hw-docs-1 (no gain set at hand speed), -2 (acquisition floor; now ~900–1 000 RPM against the current 500 ms
  window — code wins over the item's 1 140), -3 (A3 OK -> NONE, 350–500 RPM; simulation 438–502), -4 (rpmreset /
  rpmdetail before the starter, refused while it runs), -5 (40 ms grid claim narrowed): present in RPM doc.
- hw-docs-6, -7, -8 (RPM-doc parts already present; T2 volts-first added), -9, M3, M4, M5: fixed by the checker
  (fixes 16, 20–28). M1, M2: present in RPM doc (M0.4 criterion after rework; STALE legend "≤ 1/3 at once").

## 5. Other checks

- Commands: every command in the README table exists in the firmware parser; accepted aliases are listed; `rpmlearn`
  only as "removed"; no removed command documented as current (dashboard help, firmware help, README, checklist).
- Later-commit states (lead check 3): console masking, start-up banner (~5 s, at most 7 s), one report per button
  press, `set wifi` forms (unquoted, quoted with / without blank, off | disconnect) match the code. CHANGELOG v7.x lines
  are historical.
- Hygiene: no host names, e-mail, tokens or infrastructure details in the edited docs; security changes described by
  what the software does. Only finding: `.env.example` product name (reported).
- Hardware docs vs HW_DECISIONS.md: values consistent; estimates marked [TÍNH] / simulation, measurements [ĐO].
- "Nothing has run on real hardware" stated at the top of the checklist and in the README behaviour-change section.
