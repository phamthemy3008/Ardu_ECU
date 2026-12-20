# Verification v6-text-b - final report for the owner, hand-off record (SPEC A24, carry-forward M), hand-off README / RESUME

State checked: branch tip `feb4640` (working tree clean). Read-only; experiments and copies under
`fix/review2/work/reverify-v6-text-b/`. No git write command, no outside service, no dashboard harness, server check,
mutate.sh or arduino-cli compile (order v6-text-b, "How to work").

## Verdicts

| Item | Verdict | In one line |
|---|---|---|
| T4 final report `review-handoff/BAO_CAO_CUOI.md` | PARTLY_FIXED | numbers of sections 1, 3, 4, 7 and the old-vs-new table hold; the sentence that draws the conclusion from the old-vs-new table is wrong (medium), plus eleven low imprecisions |
| T5 SPEC A24 + carry-forward M | PARTLY_FIXED | numbers match the raw outputs except M.1 (30 % loss after noise that ended) and the "one band" conclusion of A24 e / M.3 (both medium); a few low points |
| T6 missing limits | PARTLY_FIXED | nothing high or medium missing; two low gaps (reading lag during a fast rise; every-third-pulse loss) |
| T8 hand-off README / RESUME | PARTLY_FIXED | facts consistent with the logs; stale commit labels (low) |

## What I ran

- `tests/host/rpm/run.sh` at the tip (nice 10, temporary build in the work directory): rpm_tests 49 PASS / 0 FAIL /
  1 INFO; policy_tests 102 PASS / 0 FAIL / 13 INFO; ALL RPM HOST TESTS PASSED (`rpm_run.out`). The INFO rows
  P18ai..P18an printed the numbers used below.
- The lead's prebuilt tools of `SCR/lead_noise/bin` (same as in the archive):
  - `estn 100000 0.20 1.0 1.0 50000 0.0 8 0` (pair, idle 20,000 RPM): output identical to `pairq_q1.0_early.txt`
    (`pair_L100_s020.txt`); trace of offset 0 (`pair_L100_s020_k0_trace.txt`): AMBIG at 2 x until 5.1 s, VALID
    (UNTRUSTED) from 5.2 s during the +50k RPM/s rise, E06 34 ms after the crossing - the state after a pair ENDED.
  - one old-vs-new cell, limit 100k, +50k RPM/s, share 30 %, 16 runs: old algorithm no cut in 2, new module no cut in
    11 (`old_L100_r50_s030.txt`, `new_L100_r50_s030.txt`) - same as `cmp_old_new3.out` line 24.
- Counting on the raw outputs (`SCR/lead_noise/*.txt`, `cmp_old_new3.out`, `summary.txt`), e.g. early E06 per loss level
  in `pairq_q1.0_early.txt`: p 0.00 14 of 32 (limit 100k: idle 20k 6 of 8, idle 25k 8 of 8; limit 60k: 0 of 16).
- Logs read: `SCR/final_suites.out` (clean clone of 1ef4325), `SCR/final_mutate.log`, `SCR/verify_r6rpm.out`,
  `SCR/server5_check.out` (06:14, 467 / 0) and `SCR/server5_check_quick.out` (06:17, 466 / 0; the only check missing is
  the `--slow` AI-timeout item; commit e16f957 at 06:17:59), `SCR/LEAD_LOG.md`, `SCR/tip2_suites.out` (in progress:
  harness s01..s36 all pass so far), the verification reports and result files in `review-handoff/review2/` and
  `review-handoff/notes/`.
- Code read for the section-3 statements: `ECU_ManualV1.ino` (refuseEnergise / refuseNoRotation / refuseEgtInvalid,
  pump / ign on / valve / ack handlers, emergencyStop / allOff / allOffReport, updateButton / buttonEstop /
  supervisorTick, linkTimeoutMs, OTA refusal), `RpmV2.h` (qualification, E07, W07, state / noise names, header
  comment), `server.js` (ADMIN_TOKEN rule, prompt lines 602 / 609), `index.html` (BOOT_GRACE_MS), original firmware
  `SCR/old_main.ino` (E06 path), `tests/host/rpm/policy_tests.cpp` (distRun, P12i).

## T4 - final report (BAO_CAO_CUOI.md)

### WRONG

- W1 (medium) Section 4 (A), after the old-vs-new table (lines 202-204): "với giới hạn đặt thấp và tăng tốc chậm, bản cũ
  cắt được dưới nhiễu thưa kéo dài ... còn bản mới thì không ... Đây là điểm duy nhất mình đo được mà bản mới kém bản cũ".
  Evidence `SCR/lead_noise/cmp_old_new3.out` (16 runs per line): limit 100k, share 30 %: old no cut 2, new 7 (+20k
  RPM/s, line 10) and old 2, new 11 (+50k RPM/s, line 24; reproduced by me); limit 60k, +20k RPM/s, share 100 %: old 1,
  new 10 (line 6); share 20 %: no run without a cut on either side, but the new module is much later (worst 1704 /
  1815 ms against 290 / 580 ms at +20k RPM/s, lines 2 / 9). The report's own table row "giới hạn 100.000: 2/16 vs 7/16"
  already contradicts the sentence. Corrected sentence: "Ở giới hạn mặc định bản cũ không bảo vệ gì. Với giới hạn đặt
  thấp hơn, dưới nhiễu thưa kéo dài khi động cơ chưa đạt chuẩn bản mới kém bản cũ ở nhiều ô hơn: giới hạn 60.000 với
  tăng tốc 20.000 RPM/s (30–100 % số vòng), và cả giới hạn 100.000 ở 30 % số vòng với cả hai tốc độ tăng tốc (bản cũ
  không cắt 2/16, bản mới 7/16 và 11/16); ở 20 % cả hai đều cắt nhưng bản mới trễ tới 1,8 s (bản cũ 0,6 s). Ngoài dải
  nhiễu thưa kéo dài, bản mới không kém bản cũ ở trường hợp nào mình đo."

### MISLEADING / imprecise (all low)

- L1 Section 0 point 4: "Tín hiệu sạch: E06 cắt sau 35–40 ms trong mọi thí nghiệm." `summary.txt` 9a / 9b: new module,
  clean signal, +20k RPM/s: worst 44 ms (the report's own table: "trễ 0,04 s"); other cells 25..30 ms. Corrected: "Tín
  hiệu sạch: E06 cắt chậm nhất khoảng 45 ms sau khi vượt giới hạn trong mọi thí nghiệm."
- L2 Section 4 (A): "từ một thời điểm ... có thêm một xung ... kéo dài mãi; 1 s sau máy tăng tốc". In the experiment
  (`estn` mode 12, `policy_tests.cpp` distRun: tA = t0 + D + q with D = q = 1 s; trace in summary section 8: noise from
  3.0 s, rise from 5.0 s) the acceleration starts 2 s after the noise begins. Corrected: "2 s sau máy tăng tốc".
- L3 Section 4 (B): "50.000 RPM/s từ 12.000–15.000 RPM thì thoát, từ khoảng 17.400 RPM trở lên thì không". At idle
  20,000 RPM 2 of 8 runs leave the state during the rise (pairq_q1.0_early.txt L 100000 S0 0.20 k 0 and k 7; my trace:
  VALID from 5.2 s, E06 34 ms after the crossing). Corrected: "từ khoảng 17.400 RPM trở lên thì thường không (ở
  20.000 RPM: 6/8 lần không thoát, 2/8 lần thoát)". The same applies to SPEC A24 a, carry-forward M.1, README ppr-1
  bullet and the RpmV2.h header comment ("from 20,000 RPM or more stays in it").
- L4 Section 4 (A), qualified engine: "đa số lần E07 cắt trước cả khi vượt (181 / 250 / 256 trên 256 lần ở mức 30 / 50 /
  100 %)". P18am prints "before the crossing" for cuts by E07 OR E06; at 100 %: E07 254, E06 2. Corrected: "nhiên liệu bị
  cắt trước khi vượt (phần lớn bởi E07) ở 181 / 250 / 256 trên 256 lần".
- L5 Section 4 (A): "Các con số này nay nằm trong bộ test (dòng thông tin P18al, P18am, P18an)". P18al covers shares
  10/20/30/50/100 %; the 5 % and 75 % figures and the 2,560-run grid (35 runs, 1,515 ms) are only in the lead's
  summary / the round-6 notes. Corrected: "... phần lớn các con số này (trừ mức 5 %, 75 % và lưới 2.560 lần) nay nằm
  trong bộ test".
- L6 Section 4 (B): "Bộ test ghim cùng kịch bản với 48 lần chạy". P18aj is an INFO row: it prints, it never fails.
  Corrected: "Một dòng thông tin trong bộ test (P18aj) chạy cùng kịch bản ...".
- L7 Section 0 point 2: "ở đó thuật toán cũ cắt được khoảng một nửa số lần còn bản mới không cắt". The "about half"
  pools two limits (the lead's own log, 13/12 06:15Z, says so); per limit: 60k / +20k RPM/s old cut 16 / 16 / 12 of 16 at
  30 / 50 / 75 %, 100k old no cut at >= 50 %. Corrected: "ở đó, với giới hạn đặt thấp (60.000) và tăng tốc chậm, thuật
  toán cũ cắt được gần như mọi lần còn bản mới không cắt ở 10–16 trên 16 lần (ở giới hạn 100.000 cả hai thường không
  cắt)".
- L8 Section 4, "Cái giá của quy tắc vòng 4": only the broad experiment is quoted (12,064 crossings, 2 later by more
  than 100 ms). The targeted family of the same verification (a pair at idle, then an acceleration with pulse loss;
  5,760 runs; `reverify-r4-fw-rpm.md` lines 56-60) has 18 later, 10 by more than 100 ms, worst 35 ms -> 1,044 ms. The
  README states it; for decision 8 the report should too. Add: "trong thí nghiệm nhắm vào trường hợp xung đôi rồi mất
  xung (5.760 lần): trễ hơn ở 18 lần, 10 lần trễ hơn 100 ms, tệ nhất từ 35 ms thành 1,04 s".
- L9 Section 5, decision 1, option (a): described as "số đọc RPM không hợp lệ quá một thời gian ... tức là biến cảnh báo
  W07 thành trip". The W07 condition (`RpmV2.h` line 902) is "no TRUSTED VALID": it is also true with SIG=OK /
  RNOISE=UNTRUSTED (after an ECU restart while the rotor spins, an episode acquired above 25,000 RPM - e.g. the exit
  from the pair state in my trace). Promoting W07 as it is would also stop the engine on such correct-but-untrusted
  readings - a cost the option text does not state (carry-forward M.4 words it correctly: "no trusted VALID reading").
- L10 Section 3 point 4: "Dừng khẩn cấp (... mọi lỗi E0x, mất liên kết)". E01 is a refusal (pump with both valves
  closed, `ECU_ManualV1.ino` lines 2477-2481), not an emergency stop. Corrected: "mọi trip E02…E07".
- L11 Section 1, mutation row: "chạy khoảng 70 phút" - the clean-clone run took 80 minutes (`final_suites.out`
  05:38:59 -> 06:59:11, 2 jobs). Cosmetic.

### CONFIRMED (evidence)

- Section 0: no hardware run (nothing contradicts); qualification definition (`RpmV2.h` 886-889: trusted VALID >=
  30,000 for QUAL_MS 2,000, holds <= 500 ms); W07 after 3 s of fuel, every 5 s, only while not qualified (133, 902);
  E07 only when qualified (891-898); share 30 %: 21 / 32 without E06 (P18al, summary 5); qualified: every run cut,
  latest 1,476 ms (P18am); 4 code rounds + 2 test rounds (ed96678, b0bfdd4, a2e18de, 85a7fe9; bcb1068, 527dabb); 69 mV
  (HW_DECISIONS.md, RPM_FRONTEND_REWORK.md "~70 mV").
- Section 1 table 1: 1,229,200 / 1,282,416 B, 0 warnings, 1,310,720 B limit (2.2 %, 28,304 B) - `final_suites.out`,
  `verify_r6rpm.out`; EGT 30 / 0, RPM 49 / 0 / 1 and 102 / 0 / 13 (14 INFO), sim 118 / 118 x 2 (`verify_r6rpm.out`, my
  run.sh); mutate 187 = 174 / 0 / 13 at 1ef4325 (`final_mutate.log`), targeted 59 = 46 / 0 / 13 (notes X-r6-fw-rpm);
  harness 1008 / 0 / 37 at 1ef4325 and no change of index.html or the harness since (`git diff 1ef4325 feb4640`);
  server 467 / 0 / 1 SKIP before e16f957, 466 / 0 quick after (logs + timestamps); the "three changes after 1ef4325".
- Section 1 table 2: EGT daeb9a7; eab9704 one sketch line + tests (git show --stat), 18,100 + 39,100 = 57,200
  schedules, 0 outputs on again, 0 duplicate / missing button reports, 21 mutants, the pre-existing double report, 1
  case in 2,000 of one seed (`reverify-r5-fw-main.md` lines 19, 56-87, 175-197); RPM round 4: 2 FIXED, 1 PARTLY, 3 new
  (all low in the result file; the report says "2 low, 1 very small" - the md calls one a nit); cc260c8 = 26 lines
  (20 + 6); docs check 28 corrections, 16 sim + 6 harness scenarios (`docs-check.md`). All commit ids exist with the
  subjects the report gives them.
- Section 3: every point matches the code: ack refused with fuel on (2536-2537), 1.5 s hold (204-206, 254), linktimeout
  default 3,000 ms and 0 = off (260, 274-285, 2273-2276), NO_ROTATION condition = starter output > 1,000 us or
  rotationProven() (1803-1806, 2484, 2503), EGT_INVALID on fuel-adding commands (2474, 2507, 2519), estop / alloff
  semantics and the hot warning (1651-1716), button at boot ignored by loop and supervisor (2659-2663, 224, 1890), the
  "-> [BUTTON]" line (2668), RNOISE / SIG names (`RpmV2.h` 238-245), BOOT_GRACE_MS 7,000 (`index.html` 1815), OTA
  refused above 100 C or with EGT invalid (2383-2384), ADMIN_TOKEN >= 16 characters without whitespace, else 503
  (`server.js` 25-28, 769-770), "15 mục" (README lines 187-286: 15 items).
- Section 4 (A): 5 / 10 / 20 / 30 / 50 / 75 / 100 % figures (summary 5, P18al: 68 / 382 / 1327 ms, 4 > 1 s, none 21 /
  32 / 32 / 20 + 5 early); qualified 1,280 runs, 16 later than 1 s, 1,476 ms; 2,560 runs 35 / 1,515 ms (notes); old
  default limit could never trip (`old_main.ino` 621-628, 730-741: the filtered value is an EMA of values capped at
  min(160,000, ...), the trip needs > maxRpmLimit; 450 us = 133,333 RPM at ppr 1); every number of the old-vs-new table
  (`summary.txt` 9a / 9b / 9d, `cmp_old_new3.out`).
- Section 4 (B): 1 / 2 / 3 s persistence figures and pair + loss figures (pairq_q1/q2/q3: 267 ms; 2 > 1 s, 1 none; 10 >
  1 s, 8 none, 2,045 ms; 23 none); 14 / 32 early at +50k RPM/s (counted), 32 / 32 at +20k RPM/s (summary 9b); P18aj
  21 / 7 / 3 and 19 / 6 / 3 (A23 b, row output).
- Section 4 (C): loss alone 43 / 100 / 177 / 691 ms over 96 runs, none missing; ended noise 366 / 691 ms at 1 s; 1,493 ms
  and 2 of 192 at 40 % / 0..0.1 s, both in the densest mode (P18an, summary 2: outq_m3_q0.1).
- Section 4 rest: idle-noise 0 / 960 (627 / 601 before), 60,000 differential runs, 3718 -> 3546, 163 / 36, 40,000 ppr-2
  runs, 499 / 492 of 720, 122 / 114 of 180, 61 later / 6 earlier of 12,064 (L.1, reverify-r4); P18ai 3 / 96; ppr-2
  per-minute figures and (D - 30 ms) / 100 ms (reverify-r3-fw-rpm 4.1, 4.2); SIM_UART_ALL 115 / 118 and the three
  scenario names (`verify_r6rpm.out`, tests/host/README.md line 32-35); 28 kB flash.
- Section 7: 4d50432 high finding "press of 100-150 ms lost" (reverify-r2-fw-main result), 5 stop-button rounds,
  round-2 RPM "partly + 5 new", usage figures 264M / 156M (LEAD_LOG lines 115 and 07:05Z entry).
- Section 9: 50 commits origin/main..7a54a8e, 300 files, +50,983 / -3,200, review-handoff 27,006 lines.

### NOT CHECKED

- Section 4 (B) "0,51 × giới hạn trong các lần mình xem chi tiết" (no trace kept for it).
- Section 6 beyond the numbers above (left to the hardware documents); section 2 dashboard / server feature list
  beyond the points tested in section 3.
- The correctness of the port `estold.cpp` itself (order v6-lead-measure); I used its outputs as the lead did.

## T5 - SPEC A24 and carry-forward section M

### WRONG

- W2 (medium) carry-forward M.1 lines 269-271: "Pulse loss alone, or random-phase extra pulses that ENDED before the
  loss (row P18an): E06 at most 43 / 100 / 177 / 691 ms late ...; after noise that ended, the same up to 30 % loss".
  P18an (my run): after noise that ended, acceleration 1 s later, 30 % loss: worst 366 ms (summary 1: out_m2 p 0.30
  366 ms), against 177 ms for loss alone. Corrected: "Pulse loss alone (row P18an, 96 runs per level): at most 43 / 100
  / 177 / 691 ms ...; after random-phase noise that ended: at most 43 / 100 / 366 / 691 ms (acceleration 1 s after the
  noise), ... ".
- W3 (medium) SPEC A24 e last paragraph and carry-forward M.3 lines 297-301: "'not a regression' holds for every measured
  case except one band: ... a LOW limit (60k) and a gentle acceleration (+20k RPM/s)" / "In ONE band ... limit 60k, +20k
  RPM/s". The per-limit numbers listed in the same paragraph of A24 e show limit 100k, share 30 %: old 2 / new 7 (+20k)
  and old 2 / new 11 (+50k); limit 60k / +20k at 100 %: old 1 / new 10 (`cmp_old_new3.out` lines 6, 10, 24). Corrected
  as in W1.

### MISLEADING / imprecise (low)

- A24 a, M.1: "from about 17,400 RPM (M.1: 17,400..20,000) or more" stays in the state - see L3 (2 of 8 runs at 20,000
  RPM leave it).
- M.4: "Operator rule in the README and the assistant prompt: ... stop if it lasts longer than 1-2 s". The prompt
  (`server.js` line 602) gives the rule only for "W07 and SIG other than OK" and says "dừng nếu kéo dài" without 1-2 s.
- M.5: "R02 is still on the table of accepted survivors ... to be removed with the next change of the script" - removed
  in feb4640; the sentence is now stale (M.5 is not updated; harmless).
- Not corrected by M although M "wins over B": B.4 a "Below half the limit: no E06" and J.1 "below half the limit 0"
  (ppr 2). reverify-r3-fw-rpm 4.2: about 0.28 false E06 per minute at 0.35..0.49 x limit under dense bursts (pre-existing).
  The report (section 4) and the README already give the corrected statement; the record does not.

### CONFIRMED

- A24 a: 41 / 92 / 131..366 / 691 ms, 177 ms up to 30 %, 1,493 ms and 2 none (summary 1, 2); 1 / 2 / 3 s: none 1 / 0 / 1,
  8 / 10 / 9, 23 / 21 / 16 (summary 3); 14 / 32 and 32 / 32; 38..40 ms as worst case.
- A24 b: all shares (summary 5, P18al); the qualified statement is corrected by A24 f (P18am, notes).
- A24 e: every listed number (summary 9a / 9b / 9d, `cmp_old_new3.out`); only the conclusion is wrong (W3).
- A24 f, g, h; M.2 (P18al / P18am), M.5 (eight mutants = X1..X6, B06, Y1 in LEAD_LOG), M.6 (reverify-r5-fw-main), M.7,
  M.8 (= report section 5, 7 decisions in both).

## T6 - missing (recorded limit an operator needs, stated in neither the README nor the report)

Nothing of medium or high weight found. Checked: every `open_issues` entry and every medium / high `new_defects` entry
of `review-handoff/notes/*.result.json`, the INFO rows of `rpm_tests` / `policy_tests`, carry-forward A..M, SPEC
A14..A24. Low gaps:

- MS1 (low) The VALID reading lags the true speed during a fast rise: 0.85 x at +50k RPM/s, 0.65 x 0.13 s into a
  +150k RPM/s rise (notes X-r6-fw-rpm.md, carry-forward M.5; measurement cadence, E06 not affected through the fast
  path). The README only says "Starter tăng tốc rất dốc (40k RPM/s): giá trị hiển thị trễ"; the report says nothing.
  With SIG=OK an operator who throttles by the displayed RPM reads up to 15 % low at turbine accelerations.
- MS2 (low) P12i [known limit]: every third pulse lost from the start: never VALID (AMBIG), the E06 value is 2/3 of the
  true speed, so E06 trips only at 1.5 x the limit. The README states only "chuỗi mất 2 trong 3 xung đọc 1/3 tốc độ"
  (a different pattern). Covered by the operator rule (SIG other than OK), and the row calls it "not a shaft pattern".

## T8 - hand-off README.md and RESUME.md

### MISLEADING / stale (low)

- README.md line 6: "Trạng thái của nhánh (code tại `bcb1068`, tài liệu tại `cb51cf5`, 13/12/2026)" - the code
  (header comments + tests) was last changed in 527dabb, the docs in 8489f45, and feb4640 (mutation script) is not
  mentioned anywhere; the text says "commit thêm sau đó chỉ đưa file báo cáo vào repo".
- RESUME.md line 27: "Kiểm tra mốc xuất phát (code tại `bcb1068`)" - the expected values in the table (policy 102 / 0 /
  13 INFO, server 467) are those of 527dabb / e16f957; at bcb1068 they are 101 / 0 / 10 and 463 (L.2, L.5). The
  procedure checks out the branch tip, so the values fit the tip; only the label is wrong.
- README.md: "e16f957 ... bộ kiểm tra server 467 qua / 0 lỗi" - the 467 run preceded the last wording refinement of that
  commit; after it only the quick run (466 / 0) - the report states this correctly.

### CONFIRMED

- The status bullets agree with the verification reports and logs: rounds and verdicts of EGT / sketch / RPM / server /
  dashboard (result files), 446 / 0 (reverify-server2-lead.md line 50), 899 / 36 (reverify-web-a.md line 44), 985 / 37,
  1008 / 37, final run of 1ef4325 (`final_suites.out`), archives (`work-experiments-rpm-r6.zip` holds `final_logs/` and
  `lead_noise/`; `-rpm-r5.zip` holds `lead_final/`), round 6 (102 / 0 / 13, 59 = 46 / 0 / 13), eab9704 verified, the
  pair-loss / loss-alone summary (0.2 s at 30 %, 0.7 s at 40 %, 38..40 ms).
- RESUME.md table: 49 / 0 / 1 and 102 / 0 / 13 (my run at the tip), sim 118 / 118, sizes, 1008 / 37, 467 with --slow;
  "about 13 minutes" for the harness and "about 1.5 h" in the report agree with `final_suites.out`.

## Suites

- Ran: `tests/host/rpm/run.sh` at feb4640 (49 / 0 / 1, 102 / 0 / 13, pass); single cells of the lead's `estn` / `estold`
  binaries (listed above). Not run by order: dashboard harness, server check, mutate.sh, arduino-cli compile, the
  whole-firmware simulation. The lead's complete run at the tip (`SCR/tip2_suites.out`) was still in the harness stage
  (s01..s36 passed) when I finished.
