# Independent check v6-text-a: README, assistant prompt, RpmV2.h header passages, pull-request description

State checked: branch tip feb4640 (repository read-only, no git write command). Work directory:
fix/review2/work/reverify-v6-text-a/ (experiments in exp/). Order: fix/orders/order-v6-text-a.md; SPEC addenda up to A24.
Not run, as the order says: dashboard harness, server check, mutate.sh, arduino-cli compile.

## Runs and experiments

- tests/host/rpm/run.sh at feb4640: rpm_tests 49 PASS / 0 FAIL / 1 INFO; policy_tests 102 PASS / 0 FAIL / 13 INFO
  (work dir rpm_run.out). INFO rows: K01, P11, P12i, P15e, P18i, P18ae..ag, P18ai..an (P18i is a data row, the other
  13 are "[known limit]" rows; C01b of the concurrency test is not counted in 49 / 102).
- exp/gapstep.cpp (built against tests/host/rpm/edges.h = tip RpmV2.h): ppr 1, clean VALID train at S0, from 3.0 s a
  gap (no pulses) / one random-phase extra pulse per period / 30 % pulse loss for G s, then a CLEAN train at 2 x S0.
  Result (gapstep.out, 4 offsets per line): first VALID at 2 x after the end of the disturbance:
  S0 15k: 0.66..0.90 s (G 0.2), 0.30..0.40 s (G 0.5), 0.10..0.19 s (G 1.0);
  S0 25k: 1.10..1.39 / 0.80..0.90 / 0.30..0.40 s; S0 40k: 1.80..2.09 / 1.50..1.59 / 1.00..1.09 s.
  I.e. the 2 x train is believed once the rise is plausible at 20,000 RPM/s against the reference age (about 0.73 s
  at 15k, 1.2 s at 25k, 2 s at 40k), not generally "when the old reference expires (2 s)".
- exp/estn (the lead's estn.cpp unchanged, built against the tip header): qualified engine (L 120k idle 36k, L 160k
  idle 40k, 8 offsets each), a 1 s pair from 6.0 s: E07 at 7.53..7.63 s = 1.5..1.6 s after the pair started.
  Confirms "E07 sau 1,5 s ... tính từ lúc cặp xung bắt đầu".
- exp/estn, pair then +50k RPM/s, no loss, limit 80k, 8 offsets (pair_threshold.out): runs that stay in the state
  after the pair (early E06 at about half the limit): idle 16,000: 0/8; 17,000: 1/8; 17,400: 1/8; 18,000: 3/8;
  19,000: 3/8; 20,000: 6/8. Lead's raw data (pairq_q1.0_early.txt, p 0.00): 12k 0/8, 15k 0/8, 20k 6/8, 25k 8/8.
- Lead's raw data pairq_q1.0_early.txt, p 0.00 (the "no loss 38..40 ms" case): 18 runs without an early trip have
  latencies 27..40 ms; 14 runs tripped at about half the limit before the crossing (cleared by the tool).

## T1 PROJECT_CURRENT/README.md

### T1a ppr-1 bullet (sub-bullets, operator rule) - PARTLY_FIXED (low items only; nothing that makes protection look better than measured)
CONFIRMED
- Idle noise: E07 0 / 960 (before 627 / 601), no E06, no wrong VALID, back to VALID within 0.8 s (reverify-r4-fw-rpm.md
  "Idle grid": 0.78 / 0.23 s).
- 499 / 492 of 720 (reverify-r4 gap.cpp); 122 / 114 of 180 (P18ak now; A23 b for 114); 18 / 5760 later, 10 by > 100 ms;
  61 of 12,064 later, 6 earlier, none lost (reverify-r4 lines 49-57). (The 5760-run experiment also had 8 earlier -
  not mentioned, not wrong.)
- After an established pair: state persists while each value is 0.8..1.25 x the previous one (header and code
  RpmV2.h 806 / 864-867); escape at 50k RPM/s from 12k..15k (0/8 stay each); E07 1.5 s after the pair start for a
  qualified engine (my estn run, 16 runs).
- Pair + loss numbers (0.27 s; 1.3 s / none 1; 2.0 s / none 8; none 23; 32 runs per level): summary section 1,
  out_m0_D1.0.txt. P18aj 48 runs: 21 / 7 / 3 (my run); "without the rule 19 / 6 / 3" = a2e18de against 85a7fe9 (A23 b;
  the only functional change of round 4 is the ppr-1 contradiction rule, reverify-r4 verdict table).
- Loss alone 96 runs: 0.04 / 0.10 / 0.18 / 0.69 s, none missing (P18an: 43/41, 100/92, 177/131, 338/691 ms).
  Ended noise: up to 0.37 s at 30 %, 0.69 s at 40 %; 40 % with the rise within 0.1 s: one run 1.5 s (1493 ms), none in
  2 of 192 (P18an; summary outq_m3_q0.1 >1s 1, none 2).
- Continuing noise, not qualified: 0.4 s (382 ms) / 1.3 s (1327) / none 21 / 32 / 20 with 5 false early (P18al: 100 %
  none 23 of which 3 after an early E06 -> 20 without any E06; early 5). NOISY trace: summary section 8.
- Qualified: limit 80k / 100k, 31k..45k, 256 per level, every run cut, latest 1476 ms, later than 1 s in 16 / 1280
  (P18am: 0 + 9 + 7 + 0 + 0).
- Rare 3 / 96 with or without the rule (P18ai; A23 b).
- Operator rule: W07 condition = fuel > 3 s, no trusted VALID, not qualified, every 5 s (RpmV2.h 900-903).
MISLEADING / IMPRECISE (low)
- "một bước tăng tốc thật 1,8..2,2 lần ngay sau một khoảng mất xung / đợt nhiễu ... số đọc không hợp lệ tới khi tham
  chiếu cũ hết hạn (2 s)": true when the train at the new speed stays ambiguous (noise continues; reverify-r4 gap.cpp),
  not in general: with a clean train after the disturbance the reading is VALID once the rise is plausible at
  20,000 RPM/s against the age of the reference (gapstep: 0.87..1.1 s after the last VALID at 15k, about 1.3 s at 25k,
  about 2 s at 40k). The near-doubling rule plays no part there (it acts only on candidates without a measurement,
  RpmV2.h 783-792; a measured value takes the 1.6..2.5 x / 20k RPM/s check, line 807). Corrected: "... không được tin
  ngay: số đọc không hợp lệ cho tới khi bước tăng đó hợp lý ở 20 000 RPM/s so với tuổi của tham chiếu (khoảng 0,7 s ở
  15 000 RPM, tới 2 s ở 40 000 RPM trở lên), và tới khi tham chiếu hết hạn (2 s) nếu chuỗi xung ở tốc độ mới vẫn còn nhiễu".
  Pessimistic direction (availability), not a safety issue.
- "không mất xung — 38..40 ms": 38..40 is the range of the worst values of three cells; in the described cell the
  latencies are 27..40 ms, and 14 of 32 runs tripped at about half the limit before the crossing. Corrected: "không mất
  xung — E06 sau tối đa 40 ms (14 / 32 lần đã cắt sớm ở khoảng nửa giới hạn)".
- "tăng tốc 50k RPM/s từ khoảng 20 000 RPM trở lên vẫn ở trong trạng thái đó": right as "about"; the transition is
  gradual (17k: 1/8, 18-19k: 3/8, 20k: 6/8, 25k: 8/8 stay).
- "đa số lần E07 cắt trước khi vượt (181 / 250 / 256 trên 256 lần ...)": P18am counts any cut before the crossing (E07
  or E06; at 100 % 254 E07 + 2 E06). Corrected: "E07 (đôi khi E06) cắt trước khi vượt".
- "Hiếm ... chuỗi 2× đó được đọc là hợp lệ ... và số đọc giữ như vậy": P18ai: 6 VALID rows in 3 runs (about 0.2 s per
  run), then no VALID in the last 1.5 s ("lock" counter = runs without a VALID row at the end): the 2 x is kept as the
  reference / E06 value, the displayed reading is not VALID. Same safety direction (over-read).
NOT CHECKED: the 960 / 720 / 5760 / 12,064 experiments themselves (taken from the round-4 verification report); "0,20..0,28 × giới hạn".

### T1b RNOISE / NOISY in the protocol section - FIXED
CONFIRMED: NOISY = state LOST_NOISY without ambiguity (RpmV2.h 240-246), RPM 0 (825-837); E06 value 0 only when there
is no candidate (853-860) - "có thể không có giá trị nào để xét E06" is right (trace section 7 shows NOISY with an E06
value 20,531, section 8 NOISY with 0).

### T1c "Giới hạn đã biết": RPM, Nút dừng cứng, Dừng - FIXED
CONFIRMED: RPM bullet against P18al (30 %: none 21/32) and the round-4 report (E07 about 2.0 s after the last pulse);
untrusted after a high-speed acquisition (TRUST_MAX 25,000). Stop button: supervisor sample = 4 reads at 0/60/99/177 us,
cut on 2 consecutive LOW samples 50 ms apart with fuel or igniter on (ECU_ManualV1.ino 1875-1907); LOW since boot
ignored until HIGH (supBtnLow = -1, initButtonState); release-bounce second report = reverify-r5-fw-main.md new defect 1
(loop stalled, supervisor cut, no output energised; the 1.5 s hold restart is not mentioned - not wrong). Dừng: alloff /
stop / off / shutdown -> allOffReport() without purge (2533, 1707).

### T1d test numbers - FIXED
CONFIRMED against logs: rpm_tests 49/0/1 and policy_tests 102/0/13 (my run at feb4640); 118/118 both builds,
1,229,200 / 1,282,416 B, 0 warnings, 1008 / 37, 187 mutants (final_suites.out at 1ef4325; verify_r6rpm logs); server
467 / 0 with 1 skip (server5_check.out, --slow); tests/host/README "115/118 expected with SIM_UART_ALL=1"
(verify_r6rpm.out UARTALL).
NOTE (no defect): both tables are headed "Kết quả ở commit hiện tại (chạy trong clone sạch)" / "Results at the
current commit (clean clone)". When 8489f45 / feb4640 were committed the numbers came from 1ef4325 (harness, sim,
mutate), the lead's round-6 check (host tests, compile) and server5 (server); the lead's clean-clone run at feb4640
(SCR/tip2_suites.out) finished its fast part during this check and reproduces every number of both tables: harness
1008 pass / 0 fail in 37 scenarios, server 467 / 0 (1 IPv6 skip), EGT 30, rpm_tests 49/0/1, policy_tests 102/0/13,
sim 118/118 in both builds, images 1,229,200 / 1,282,416 B. Its mutate.sh part was still running; the README quotes
only the mutant count (187, unchanged in mutate.sh since 1ef4325: feb4640 only shortened the accepted list).

## T2 server.js assistant prompt (0776669..feb4640: 9764ee5, 918bbd8, e16f957) - PARTLY_FIXED (low items)
(i) CONFIRMED: only two comment lines ("reverse proxy / tunnel", neutral) and prompt text changed; no route, header,
limit, handler or constant.
(iii) CONFIRMED: check.sh only adds checks (memory measurement alive, health probe after the floods, 19 new has / hasnt
lines) and replaces two has-strings by the new longer wording (stricter); nothing removed; every has / hasnt fails when
its sentence is changed. Server check not run (order: How to work); the lead's log server5_check.out: 467 / 0.
(ii) Sentence by sentence, CONFIRMED against firmware / dashboard: ack (firmware refuses with fuel on, 2537; dashboard
sendAck needs LIVE=0); E06 ppr 2 (pairV only at ppr 2, two above the limit within LOSS_MS 1500 trip, 877-883; occV first
occurrence, 787 / 860); E06 at half the limit; E07 while pulses continue; stop button at any boot; EV:BOOT asked restart
(ASKED_REBOOT_RST usb POWERON/EXT, ota SW; banner text "Nguyên nhân: khởi động lại theo yêu cầu (...)"); "ECU ĐANG KHỞI
ĐỘNG" up to 7 s (BOOT_GRACE_MS 7000, stop button still sends); W07 condition; AMBIG drop 0.4..0.625 x without a rate
check and rise 1.6..2.5 x faster than 20,000 RPM/s (806-808); established pair 1.6..2.5 x kept reference (793);
"xung thừa đều đặn từ khoảng 0,8 s" (PAIR_FACT_MS 800); "trễ tới khoảng 2 s hoặc không đến" (summary section 1);
AMBIG > 1.5 s with a qualified engine -> E07 (891-893; my estn run); OTA confirm button and second click with the hot
warning (confirmOtaCmd), restart RST=SW; typed loadcfg / ota confirm force / ota confirm with hot warning need a second
submit within 5 s (index.html 1704-1708, needsSecondClick 5000 ms); ppr 2 with one pulse per revolution reads half.
MISLEADING / IMPRECISE (low)
- "Với ppr 1, giá trị ứng viên khoảng gấp đôi ... luôn bị coi là xung thừa chứ không phải tăng tốc: ngay sau một đợt
  nhiễu hoặc mất xung, một lần tăng tốc thật cỡ đó chỉ được tin khi giá trị tham chiếu cũ hết hạn (khoảng 2 s)": same as
  T1a first item (gapstep). Corrected: "... chỉ được tin khi bước tăng đó hợp lý ở 20 000 RPM/s so với tuổi tham chiếu
  (khoảng 0,7 s ở 15 000 RPM, tới 2 s ở tốc độ cao), hoặc khi tham chiếu hết hạn (khoảng 2 s) nếu chuỗi xung vẫn nhiễu".
- NOISY "... tức là không có bảo vệ quá tốc nào đang hoạt động": stated as certain after "có thể không có giá trị";
  NOISY can carry an E06 value (trace section 7, 7.2 s). Conservative direction. Corrected: "... thì có thể không có bảo
  vệ quá tốc nào đang hoạt động".
- Operator rule narrower than the README: prompt "Khi có W07 mà SIG khác OK", README "SIG khác OK hoặc có EV:W07"
  (the general "không khuyên tăng nhiên liệu khi RPM không hợp lệ hoặc chưa đáng tin" covers the advice on fuel, not
  "dừng nếu kéo dài").
- "giá trị hợp lệ gần nhất (bất kể nhanh hay chậm)": the reference can also be an ambiguous extension and must be at
  most 2 s old (RELOCK_MS); a slow decline while VALID moves the reference along. Wording only.

## T3 RpmV2.h header passages - consistency - PARTLY_FIXED (low)
Same numbers in README / header / prompt / PR / final report for: pair + loss (0.27 / 1.3 / none 1 / 2.0 / none 8 /
none 23), continuing noise (21 / 32 / 20 + 5 early; 0.4 s / 1.3 s), qualified (about 1.5 s; 16 / 1280), loss alone,
ended noise (0.7 s, 1.5 s once, none 2 / 192), E07 1.5 s.
Differences:
- Start speed from which the state after a pair survives +50k RPM/s: header "from 20,000 RPM or more", README "từ khoảng
  20 000 RPM trở lên", final report section 4 (B) and SPEC A24 a "từ khoảng 17.400 RPM trở lên thì không [thoát]". Right:
  README ("about 20,000"); 17,400 is wrong (1 of 8 runs stays at 17,000 and at 17,400, 3 / 8 at 18-19k, 6 / 8 at 20k,
  8 / 8 at 25k). The header's "from 20,000 RPM or more" is slightly too sharp (2 of 8 escape at 20,000).
- "without loss 38..40 ms" in header, README and report: see T1a (27..40 ms; 14 / 32 early trips).
- Stop button LOW at start: README and prompt "any boot"; PR and final report (lines 155, 265, decision 4) "từ lúc cấp
  nguồn". Right: any boot (supBtnLow = -1 and initButtonState() at every start).

## T7 pull-request description (SCR/pr44_body_final.md) - PARTLY_FIXED
CONFIRMED: compile sizes and 0 warnings; EGT 30 tests; RPM 49 + 102; sim 118 / 118 both builds; 187 mutants 174 / 0 / 13
at 1ef4325 (final_mutate.log); 1008 / 37; 467 / 0 / 1 skip with --slow (server5_check.out); "last complete clean-clone
run at 1ef4325" (final_suites.out); continuing noise 21/32 at 30 %, 32/32 at 50 %; pair + loss "8/32 at 30 %"; clean
signal about 40 ms; qualified E07 at the latest about 1.5 s; operator rule = README; order files exist
(review-handoff/orders/order-v6-measure.md, order-v6-text.md); bench image 97 % (1,282,416 / 1,310,720); "Mức độ kiểm
chứng" list of lead-only parts is complete (cc260c8, 9764ee5 / 918bbd8 / e16f957, bcb1068 / 527dabb, README numbers
8489f45 - which rewrote the ppr-1 text of 1ef4325 / cb51cf5 -, the old-firmware comparison; eab9704 has
reverify-r5-fw-main.md).
MISLEADING (medium)
- "Hai trường hợp nó **không** tự cắt được nhiên liệu: (1) ... (2) ...": the README ("Giới hạn đã biết", RPM bullet) and
  the final report section 4 (D) list more cases in which the RPM chain does not cut or cuts far above the limit: noise
  that dominates the pickup signal (P11: tone amplitude 1.5, no E06 on a ramp through 160k), a train that loses 2 of 3
  pulses reads 1/3 of the speed, every 3rd pulse lost reads 2/3 (P12i: E06 at 1.5 x the limit), after an ECU restart at
  high speed the reading is never trusted (no E07) and pulse loss near the limit is not cut. A reader of the PR may
  take the two cases (and the first open decision) as the whole RPM risk. Corrected: "Hai trường hợp chính ... (danh
  sách đầy đủ, gồm nhiễu lấn át tín hiệu, chuỗi mất 1 trong 3 / 2 trong 3 xung và ECU khởi động lại lúc đang quay nhanh,
  ở README mục Giới hạn đã biết)".
IMPRECISE (low)
- "nếu chân nút ở mức LOW ngay từ lúc cấp nguồn": any start of the ECU (power-on or restart), see T3.
- "(chưa có 2 s RPM hợp lệ từ 30.000 trở lên)": qualification needs a valid AND trusted reading (trusted = acquired at
  <= 25,000 RPM, RpmV2.h 61 / 886): after a restart at high speed a valid >= 30,000 reading never qualifies.
- "14 dòng INFO ghi giới hạn đã biết": 14 INFO rows, 13 of them known limits (P18i records E06 times of random cases).
- "Mất liên kết với trình duyệt (đóng tab, rút cáp) là cắt nhiên liệu": only with LINK=ARMED (first hb of the dashboard;
  after linktimeout, default 3 s; not with `set linktimeout 0` or a client without hb) - README item 6 states it.
NOT CHECKED: CI / script / server feature bullets of "Có gì trong nhánh" (outside the RPM / stop / test-number claims).

## Status of the run at the tip
SCR/tip2_suites.out (lead, clean clone of feb4640): fast part done 12:08 - harness 1008/0 (37), server 467/0 (1 skip),
host tests 3 suites passed (30; 49/0/1; 102/0/13; 118/118 x 2), compile 1,229,200 / 1,282,416 B; mutate.sh started 12:08,
not finished during this check.

## Summary
No claim in the four texts makes the protection look better than the evidence, with one exception in completeness:
the PR description presents two cases as the ones in which the RPM chain cannot cut fuel (medium). The other findings
are imprecisions (low): the 2 s cost of a real doubling after a disturbance is stated too generally (README, prompt),
"38..40 ms" is the range of three worst values, "E07 cut before the crossing" includes E06, the boot-time button
wording of the PR / final report, the INFO-row count, the qualification definition and the link-loss sentence of the
PR, and the prompt's narrower operator rule. Consistency: the final report and SPEC A24 a give 17,400 RPM where the
README / header give about 20,000 RPM; the measurement supports about 20,000 (medium, final report = other verifier's text).
Budget: about 65 tool calls used; not checked: the round-4 experiments behind 960 / 720 / 5760 / 12,064 (taken from the
round-4 verification report), the CI / server feature bullets of the PR.
