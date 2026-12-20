# Curated findings for group "docs" (early review round, verified). Handle EVERY item.
Files: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md, EGT_GLOWPLUG_GROUNDING.md, BringUp_Logs/README.md,
JETENGINE_ECU_DESIGN_REFERENCE.md, STARTER_MOTOR_IMPLEMENTATION_GUIDE.md.
Full reports: fix/review2/hw-docs.md and hw-docs.verify.md (experiments and scripts under fix/review2/work/hw-docs*/).
The reviewers confirmed that all designators, pins and the M3/M4/W1/W2 numbers are correct - do not change those.
"Proof" for a documentation item = quote of the corrected text plus the calculation/log line/header line it rests on.
Keep each document's language (Vietnamese with English technical terms), structure and the [ĐO]/[TÍNH]/[CHƯA BIẾT] marking.
Whatever the documents say about firmware behaviour must be copied from RpmV2.h / EgtGuard.h as they are NOW (they may still
receive small fixes later; a final docs-vs-code check follows).

## hw-docs-1  [CONFIRMED, severity medium]  Gain is calibrated at hand speed (~1 Hz), where C15 and W2(a) attenuate the signal, so U1 clips at engine speed and the M3 hand check drops pulses
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 145-147, 191-211, 233-238, 271-285, 346
- Reviewer evidence: M2 sets U1 = 1.5-1.8 Vpp while turning 'quay tay/khí' (by hand or air) at 200 ms/div; M0.3 gives hand speed as ~1 rev/s. The R37 table uses in-band gain only. The C15 high-pass corner is 1/(2π·10µF·(R37‖1M)): 3.40 Hz at 4.7k, 1.61 Hz at 10k, 0.74 Hz at 22k, 0.18 Hz at 100k. hpf.py gives |H(1 Hz)| = 0.28 / 0.53 / 0.80 / 0.985. So 1.6 Vpp set at 1 Hz becomes 5.7 / 3.0 / 2.0 Vpp in band, against LM358 headroom of +1.0-1.3 V above VREF (line 201). After W2(a), which adds a 3.39 Hz high-pass (the doc wrongly calls it 'giống C15', same as C15), hpf2.py gives a correct in-band 1.6 Vpp shrinking to 0.13-0.45 Vpp at 1 Hz (0.03-0.22 Vpp at 0.5 Hz). That is about the 0.31-0.33 V M3 hysteresis or below it. The M2 fail branch has no case for 'clipped with RP1 already 0'.
- Failure scenario: Small magnet, A_nut 0.1 Vpp, R37 = 10k. The owner turns the shaft by hand and raises RP1 until U1 reads 1.6 Vpp. In band, U1 is then 3 Vpp, so the LM358 clips at every engine speed: the P1 defect the rework is meant to remove. Alternatively, after W2 the M3 hand check shows missing pulses. The doc diagnoses that as 'biên độ U1 quá nhỏ' (U1 amplitude too small), the owner adds gain, and the result is again clipping at speed.
- Reviewer suggested fix: Set and verify gain (M2, M3 step 3, the section 10 table) at a steady air-driven speed of at least ~20 Hz (≥ 1 200 RPM), or divide the reading by |H(f)| for the fitted R37. Read A_nut with DC coupling or at ≥ 10 Hz. Correct the W2 corner text. Add the fail branch 'flat tops with RP1 = 0 → raise R37 one step'.
- VERIFIER reasoning: `RPM_FRONTEND_REWORK.md` sets the gain and checks U1 at hand speed:
- M0.3 (lines 145–147) turns the shaft at about 1 rev/s.
- M2 (lines 197–198, 202) raises RP1 'khi quay tay/khí' (while turned by hand or air) until U1 = 1.5–1.8 Vpp.
- §10 line 346 checks U1 the same way.

C15 is a high-pass of 1/(2π·10µF·(R37‖1M)). `hpf.py` gives |H(1 Hz)| = 0.282 / 0.528 / 0.804 / 0.943 / 0.985 for R37 = 4.7k / 10k / 22k / 47k / 100k. Setting 1.6 Vpp at 1 Hz therefore gives 5.67 / 3.03 / 1.99 / 1.70 / 1.62 Vpp in band. The largest unclipped LM358 swing is 2.0–2.6 Vpp (1.85–2.45 with W1), so a weak-magnet build clips again at engine speed.

With R37 = 4.7k, the RP1 needed is 238k, above the pot's range. The fail branch ('giảm R37', lower R37) then raises the gain further.

After W2(a) (3.39 Hz in series), U1 at 1 Hz is only 0.13–0.45 Vpp for any R37. So the §10 / M3 hand-spin checks fail even on a correct build.

The W2 text '3,4 Hz, giống C15' (3.4 Hz, same as C15) is true only for R37 = 4.7k.

Why medium and not higher: the owner's past air spins ran at about 33 Hz, where |H| is about 1.
- VERIFIER fix guidance (follow this where it differs from the reviewer): How to set the gain:
- Set and check U1 in band, with an air spin of at least 10–20 Hz (600–1200 RPM, checked with a tach).
- Or set it at 100–700 Hz with the M4 dummy bridge and generator, with U3 adjusted to A_nut.
- Measure A_nut at U3 DC-coupled, or at 10 Hz or more.

Text changes:
- Change W2's '3,4 Hz, giống C15' to 'C15: 0,15–3,4 Hz tùy R37' (C15: 0.15–3.4 Hz depending on R37).
- In §10, change the U1 hand-spin expectation to an in-band check.
- Add a fail branch: 'đỉnh phẳng khi RP1 = 0 → tăng R37' (flat tops at RP1 = 0 → raise R37).

Test: no flat tops at 700 Hz and at 2.5 kHz during the M4 sweep.

Hazards of the fix:
- Keep air spins short (dry bearings, no oil flow).
- Keep the starter ESC battery unplugged.
- Guard against debris and against air entering the intake.
- LEAD DECISION (binding): Accept the verifier guidance. Gain is set and checked IN BAND (air spin >= 10-20 Hz verified with a tach, or the dummy bridge + generator at 100-700 Hz); A_nut is measured DC-coupled at U3 or at >= 10 Hz. Keep air spins short and say so.

## hw-docs-2  [CONFIRMED, severity low]  The acquisition floor is wrong (about 1 140 RPM, not 'possibly 1 050'), and a clean signal at about 1 000-1 130 RPM shows SIG=LOST, which the doc calls noise
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 91, 117-124, 235
- Reviewer evidence: acq.cpp runs an identical copy of RpmV2.h on a clean square wave, 20 phases each, for 8 s. ppr 1: at 1060-1120 RPM OK in 0/20 phases, all of them showing LOST; at 1140-1180 RPM 20/20; at exactly 1200 RPM 11/20 (zero-jitter phase lock with the 100 ms evaluation). Causes: a pulse is pushed only when its active run ends, and collect() needs interval ends within 400 ms of nowUs, so about 7.5 periods plus the evaluation delay must fit in 400 ms. edgesPs_ is computed per 100 ms window, so at 33-37 edges/s it reads 30 or 40, and `state_ = (edgesPs_ >= 40u) ? LOST_NOISY : NO_SIGNAL` reports LOST.
- Failure scenario: During M3 step 4 or acceptance, the owner air-spins at about 1 050-1 130 RPM, the speed the doc says may acquire. SIG never becomes OK and flickers LOST. The doc tells them to read that as noise, so they chase a non-existent noise problem or reject a good board.
- Reviewer suggested fix: State that the firmware acquires from about 1 150 RPM (ppr 1), and that LOST can appear with a clean signal between ~1 000 and ~1 150 RPM. Ask for ≥ 1 400 RPM in M3 step 4.
- VERIFIER reasoning: `RPM_FRONTEND_REWORK.md` lines 121–123 say acquisition is 'chắc chắn từ ~1 200, có thể từ ~1 050 RPM' (certain from ~1,200, possible from ~1,050 RPM).

`acq2` (`RpmV2.h` copy, random loop timing plus 6 ms stalls, 20 seeds × 10 s):
- 920–1120 RPM: never acquired. In 6–59 of 340 frames the state is LOST; the rest are NONE.
- 1140–1400 RPM: acquired in 20/20 runs. At 1180–1200 RPM, 11–31 frames still drop to LOST/NONE.

The cause: a pulse is pushed at the end of its active run, so acquisition needs about (7+duty)·P ≤ 400 ms, i.e. at least ~1140 RPM.

As a result:
- 1050 RPM cannot happen.
- 1200 RPM is marginal.
- The `SIG` legend (line 91) calls LOST noise, although a clean signal just below the floor shows it.
- VERIFIER fix guidance (follow this where it differs from the reviewer): - State the floor as '~1 150 RPM (ppr 1), ~575 (ppr 2)'.
- Add to the LOST legend: 'cũng xuất hiện với tín hiệu sạch ngay dưới ngưỡng bắt' (also appears with a clean signal just below the acquisition floor).
- In M3 step 4, ask for a steady speed of at least ~1400 RPM.
- No firmware change is needed.

## hw-docs-3  [CONFIRMED, severity low]  Acceptance A3 expects 'STALE → NONE' on coast-down, but the firmware goes from OK directly to NONE at about 430 RPM
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 310 (also 123)
- Reviewer evidence: rpmsim.cpp with the real RpmV2.h. Linear coast-down 3000→0 over 20 s: 't=19.100 true=435 state NONE', previous state OK. Exponential with τ = 3 s: 't=7.500 true=430 state NONE'. STALE requires sinceLast > 3 × period_ (RpmV2.h line 345), which never happens while pulses keep coming. Tracking fails first, when 3 intervals no longer fit into the 400 ms span, and with edges/s below 40 the state becomes NO_SIGNAL.
- Failure scenario: A tester applying A3 literally sees OK→NONE without STALE and marks a correct build as failing, or starts debugging the firmware.
- Reviewer suggested fix: Change A3 to 'RPM tracks the reference tach down to about 430-450 RPM, then SIG=NONE (a brief STALE is acceptable)'.
- VERIFIER reasoning: `coast` (exponential decay from 3000 RPM, τ = 1 / 2 / 4 s) goes OK → NONE at 391 / 437 / 474 RPM, with 0 STALE evaluations. STALE needs a gap longer than 3× the period, which a smooth coast-down never produces.

A3 (line 310) expects 'STALE → NONE' at 300–450 RPM. The doc's own §4 says OK → NONE.
- VERIFIER fix guidance (follow this where it differs from the reviewer): Change A3 to: 'RPM giảm đều tới ~400–500 RPM rồi SIG chuyển OK → NONE (có thể không thấy STALE)' (RPM falls smoothly to ~400–500 RPM, then SIG goes OK → NONE; STALE may not appear). Keep the 'no OK while stopped' criterion.

## hw-docs-4  [CONFIRMED, severity low]  A2 asks for `rpmreset` before each starter step, but `rpmreset` is refused while the starter runs (ENGINE_LIVE)
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 309
- Reviewer evidence: A2 runs the starter at 1100→1400 µs and asks for 'tổng cạnh / tổng xung hợp lệ (đếm từ rpmreset trước mỗi bước)' (totals counted from an rpmreset before each step). SPEC §2.1 defines engineLive() = … || startUs > ESC_SAFE_US || …, and the ENGINE_LIVE refusal list includes rpmreset (SPEC line 73). The doc itself says so at line 103.
- Failure scenario: The tester sends rpmreset between steps and gets ERR:REFUSED|ENGINE_LIVE. The per-step edge/pulse ratio cannot be measured as written, or the tester stops the starter between steps and invalidates the steady-state test.
- Reviewer suggested fix: Issue rpmreset once before A2, then record the edge and pulse totals at each step boundary and use the differences.
- VERIFIER reasoning: A2 (line 309) says 'đếm từ rpmreset trước mỗi bước' (count from an `rpmreset` before each step). The starter runs at 1100–1400 µs, above `ESC_SAFE_US`, so the engine is live. SPEC line 73 refuses `rpmreset` and `rpmdetail on` while `ENGINE_LIVE`. A plain `rpmdetail` is still allowed (SPEC line 199).

The same issue applies to M4(b), line 257 ('sau rpmreset', after `rpmreset`, with the starter ESC running), and to the M3 line 240 check if it is done with the starter.

`step` sims show no state change at step boundaries, so the short-STALE allowance in A2 is harmless.
- VERIFIER fix guidance (follow this where it differs from the reviewer): - Do one `rpmreset` and `rpmdetail on` before the starter is commanded.
- At each step boundary, read the totals with a plain `rpmdetail` and use the differences between successive readings.
- Apply the same change to M4(b) and M3.

## hw-docs-5  [CONFIRMED, severity low]  False claim that every RPM value in run 2 lies on the 40 ms grid; 'the log contains no evidence of EMI' is overstated
- File/lines: PROJECT_CURRENT/Docs/BringUp_Logs/README.md 20-23
- Reviewer evidence: RPM_TEST_STARTER_log_20260719_run2.txt lines 74, 80, 84 and 88 show RPM=106952, 365854, 260870 and 240964 (periods 0.16-0.56 ms), all at PWM 1250-1300 µs with the ESC driving the starter, flagged NOISE=NOISY. None of these is a multiple of 40 ms.
- Failure scenario: A reader takes the README as proof that the starter or ESC causes no glitches, skips the M0.4/M4(b) interference checks, and the sub-millisecond double pulses reappear as false over-speed (E06) at runtime.
- Reviewer suggested fix: Reword: the stable values (1500/750/… RPM) are 40 ms-grid artefacts; in addition the log has 4 spikes of 107k-366k RPM, only while the ESC runs: short double pulses whose origin (noise, or P1's missing hysteresis) is not yet known.
- VERIFIER reasoning: `BringUp_Logs/README.md` lines 20–22 claim that every RPM value in run 2 maps to a period that is an integer multiple of 40.0 ms. The same claim is in `RPM_FRONTEND_REWORK.md` §1 item 3 (lines 24–25).

`RPM_TEST_STARTER_log_20260719_run2.txt` has five values that do not fit:
- line 74: RPM = 106952
- line 80: RPM = 365854
- line 84: RPM = 260870
- line 85: RPM = 1507
- line 88: RPM = 240964

All occur with the ESC at 1250–1300 µs (sub-millisecond edge pairs). The coast-down (lines 93–104) is clean.

So README line 22, 'Log không chứa bằng chứng về EMI' (the log contains no evidence of EMI), is overstated, and the RPM doc contradicts its own §11. The binding finding, that the 1500 pinning is a quantisation artefact, still stands.
- VERIFIER fix guidance (follow this where it differs from the reviewer): Rewrite both places as: 'Các giá trị ổn định (1500/750/…) là bội số 40 ms (giới hạn đếm); riêng 5 dòng khi ESC chạy (dòng 74, 80, 84, 85, 88) có chu kỳ < 1 ms — có thể là rung cạnh/nhiễu khi ESC chạy, chưa xác định' (the steady values are 40 ms multiples, a counting limit; but 5 rows with the ESC running have periods under 1 ms, possibly edge chatter or noise while the ESC runs, cause not yet known). Keep 'measure first (M0)'.

## hw-docs-6  [CONFIRMED, severity low]  The ECU222 episode is not described as a starter-only spin with the glow OFF (starter 1260 µs); its duration is given as '~21 s' instead of ~28 s
- File/lines: PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md 28-30, 127
- Reviewer evidence: LogFileFromSD/ECU222.CSV: all 44 empty-EGT rows plus the 2047.8 glitch row have starterUs = 1260, ign = 0, pumpUs = 1000 and valves 0, from 338926 to 366982 ms (a 28.1 s span). EGT is 53.3 °C before and 45.8 °C after. HW_DECISIONS: 'starter-only cool-down spin (starter 1260 µs, igniter OFF, pump off, ~28 s)'. The doc says only '~21 s, starter quay đều khi máy đang nguội, bơm tắt' (starter turning steadily while the engine cools, pump off). The unknown cause is correctly marked.
- Failure scenario: In a document about glow return current, a reader cannot see that the glow was off during the only fault episode. They may attribute it to the glow path and rewire the glow supply, while the real cause (connector, CS/DO, or starter-field noise) stays unfound.
- Reviewer suggested fix: Write 'đợt quay nguội chỉ có starter (1260 µs), glow TẮT, bơm 1000 µs, ~28 s (44 mẫu lỗi)' (starter-only cool-down spin at 1260 µs, glow OFF, pump 1000 µs, ~28 s, 44 invalid samples) in both places.
- VERIFIER reasoning: `EGT_GLOWPLUG_GROUNDING.md` lines 28–30 and 127 describe ECU222 as '~21 s, starter quay đều khi máy đang nguội, bơm tắt' (about 21 s, starter turning steadily while the engine cools, pump off). They omit the igniter/glow being OFF and the 1260 µs starter command.

The raw CSV (rows 716–772) shows:
- starter 1260, ign 0, pump 1000, valves 0;
- span 338926–366982 ms = 28.06 s, in sub-episodes of 13.5 + 6.5 + 0.5 s;
- '~21 s' is the summed invalid time.

HW_DECISIONS (binding) says 'starter-only cool-down spin (starter 1260 µs, igniter OFF, pump off, ~28 s)'. Glow OFF is the fact that rules out the glow-return explanation.
- VERIFIER fix guidance (follow this where it differs from the reviewer): Use the binding wording in both places: 'một lần quay nguội chỉ có starter (starter 1260 µs, glow TẮT, bơm tắt, ~28 s; tổng thời gian lỗi ~21 s)' (one cool-down spin with only the starter: starter 1260 µs, glow OFF, pump off, ~28 s; total invalid time ~21 s); cause unknown.
- LEAD DECISION (binding): Binding wording for the ECU222 episode: one starter-only cool-down spin (starter 1260 us, glow OFF, pump off), about 28 s span with about 21 s of invalid readings in total, cause unknown (the old firmware did not log the MAX31855 fault bits). The glow-plug return current therefore cannot explain that episode - say so explicitly.

## hw-docs-7  [CONFIRMED, severity low]  The esccal fallback advice (detach the pump fuel line) leaves kerosene being pumped at full throttle or dead-headed
- File/lines: PROJECT_CURRENT/Docs/STARTER_MOTOR_IMPLEMENTATION_GUIDE.md 254
- Reviewer evidence: Lines 251-253: esccal holds 2000 µs on both the pump and starter ESCs for up to 5 s, with the valves held closed. Line 254: if the ESC is already armed, 'tháo ống dầu bơm khỏi động cơ' (detach the pump's fuel line from the engine) and do not say which joint.
- Failure scenario: The owner runs esccal with the pump ESC armed after opening the line between the pump and the valves. The pump sprays kerosene at full speed for up to 5 s onto a bench with a glow plug, ESCs and LiPo packs. If the line is opened downstream of the valves instead, the pump dead-heads against the closed valves.
- Reviewer suggested fix: Unplug the pump motor from its ESC (or the pump battery), or take the suction line out of the tank and lead the outlet into a container. Repeat that esccal must never start with an armed ESC.
- VERIFIER reasoning: `STARTER_MOTOR_IMPLEMENTATION_GUIDE.md` line 254 gives the esccal fallback 'tháo ống dầu bơm khỏi động cơ' (detach the pump fuel line from the engine). The valves are held closed during calibration:
- Detaching downstream of the valves dead-heads the pump at full throttle.
- Detaching upstream lets the pump spray fuel at full throttle.

Why low: this only matters when the primary warning (never run esccal with an armed ESC) is ignored.
- VERIFIER fix guidance (follow this where it differs from the reviewer): Replace with: 'rút dây motor bơm khỏi ESC bơm (hoặc nhấc ống hút ra khỏi bình và dẫn ống ra vào bình hứng)' (unplug the pump motor from the pump ESC, or lift the suction line out of the tank and lead the outlet into a catch container). Repeat that esccal is started only with the ESC batteries unplugged. Test: dry run with the pump motor unplugged.

## hw-docs-8  [PARTIAL, severity low]  Bench steps miss power-off and ground-reference instructions (dummy-bridge swap, 78L05 supply, second-ESP32 generator, live ohm test)
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 165-168, 253-255 (also EGT_GLOWPLUG_GROUNDING.md 91-94)
- Reviewer evidence: M0.5(a) removes the KMZ10A from U17, and M1-M4 are rework; none says to power down. M0.5(b) feeds +5 V from a 78L05 'vào J_RPM_OUT1 chân 1' (into connector pin 1) but never names the 78L05 GND tie point and never says to restore the cut pin 1. M4 injects from a second ESP32 through 1 µF + 47 kΩ into U13 with no instruction to tie that board's GND to the sensor-board GND (U15 TP_GND). EGT T2 measures ohms with all batteries connected and does not first check DC volts.
- Failure scenario: The owner hot-swaps the sensor while powered, or runs the M4 sweep with the generator floating. A floating generator gives no defined return path, or one through the laptop USB ground, so results are ambiguous and the 'Đạt' (pass) judgement is meaningless. A live ohm reading in T2 can falsely pass or fail. Direct damage risk is small because every source is current-limited or 5 V.
- Reviewer suggested fix: Add: power off the ECU and unplug the ESC battery before swapping parts or soldering. Tie the 78L05 and generator GND to U15 TP_GND. Restore cable pin 1 after M0.5(b). In T2, measure DC volts first (must be ≈ 0 V), then ohms.
- VERIFIER reasoning: Real omissions:
- no power-off before swapping the KMZ10A or soldering (M0.5(a), M1–M4);
- no common GND for the 78L05 supply or the generator board;
- no instruction to restore cable pin 1;
- no volts check before the ohms reading in T2.

Overstated: every source is 5 V or current-limited, so damage risk is negligible. A generator without a common GND gives no or a wrong signal, which fails the step; it is not a false pass.
- VERIFIER fix guidance (follow this where it differs from the reviewer): Add:
- 'tắt nguồn ECU, rút pin ESC trước khi rút/cắm KMZ10A hoặc hàn' (power off the ECU and unplug the ESC battery before removing or inserting the KMZ10A or soldering);
- 'GND 78L05/board phát nối U15' (78L05 / generator board GND to U15);
- 'nối lại chân 1' (reconnect pin 1);
- in T2, 'đo V DC trước (≈ 0 V) rồi mới đo Ω' (measure DC volts first, ≈ 0 V, then ohms).

## hw-docs-9  [PARTIAL, severity low]  The list of second engine-body-to-GND paths omits the RPM sensor board (its GND is ECU GND and it is mounted on the engine)
- File/lines: PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md 23-24, 40, 94
- Reviewer evidence: The RPM sensor board ground is ECU GND (XH-4 pins 2 and 4), and the board sits 3-4 cm from the compressor nut. The examples (shared battery, metal mount to battery negative, shield, scope clip) and the T2 diagnosis 'thường gặp nhất: âm pin glow chung' (most common: shared glow battery negative) do not mention it. How the board is mounted is undocumented, hence low confidence. The SD logs otherwise support the doc's inference: 11 822 rows with ign = 1, 14 invalid; no EGT step at 67 glow on/off transitions without fuel (median 0 °C, maximum 9 °C).
- Failure scenario: A grounded-junction probe plus an RPM board fixed to the body with metal screws gives a body-to-GND path, so SHORT_GND faults or offsets appear. The T2 diagnosis sends the owner only to the glow battery wiring.
- Reviewer suggested fix: Add 'board cảm biến RPM gắn vào thân máy bằng vít/giá kim loại' (RPM sensor board fixed to the body with metal screws or brackets) to the examples in section 2, rule 3 and the T2 '~0 Ω' diagnosis.
- VERIFIER reasoning: Rule 3 (line 40: the engine body must have no other DC path to ECU GND) and the T2 ohms test already detect an RPM-board bracket path, whatever its origin. Only the diagnosis hint names the glow battery alone. The board's mounting is undocumented, so this is a clarity improvement rather than a defect.
- VERIFIER fix guidance (follow this where it differs from the reviewer): Add 'board cảm biến RPM bắt vào thân máy bằng vít/giá kim loại (GND board = GND ECU qua cáp)' (RPM sensor board fixed to the body with metal screws or brackets; board GND = ECU GND through the cable) to the examples in lines 23–24 and to the T2 '~0 Ω' diagnosis.

## hw-docs-M1  [found by the verifier, severity medium]  M0.4(c) pass criterion 'no edges at U2, SIG=NONE' is applied before the rework and leads to a wrong 'electronics cannot fix it' diagnosis
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 153-162
- Evidence: M0.4 runs before M1–M4. It requires 'ở (c) không có cạnh nào tại U2, SIG=NONE' (in (c), no edges at U2 and SIG=NONE) with the starter running from its ESC.

Before the rework, the gain after the INA is 21.7–386× (HW_DECISIONS; doc §1), the comparator hysteresis is about 70 mV, and U1 already clips. A starter field of only A_nut/100 at U3 (5–15 mVpp) therefore gives 0.1–5.8 Vpp at U1 and produces edges.

The fail branch then states 'sửa mạch điện tử không loại được … Không thuộc phạm vi các bước M1–M4' (the electronics cannot remove it; outside the scope of M1–M4). That stops the procedure and pushes the owner to mechanical or optical rework.

After M2 and M3, the doc's own amplitude rule (A_nut ≥ 10·A_st) limits the starter contribution at U1 to 0.16 Vpp or less (±0.08 V). That is inside the ±0.155–0.17 V switching points, so the rework itself removes the problem.
- Suggested fix: Judge M0.4 only on the U3 amplitude ratios (A_nut ≥ 10·A_st and ≥ 2p·A_st). Record U2/SIG in (c) for information only. Move the 'starter alone gives no edges, SIG=NONE' check to after M3 (and again in M4(b)). Keep the mechanical fail branch only for a failed U3 ratio.

## hw-docs-M2  [found by the verifier, severity low]  Telemetry legend says RPM is 'held' during STALE; it actually drops at once to a third of the last value or less
- File/lines: PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md 88, 91
- Evidence: Lines 88 and 91 say 'giữ giá trị cũ tối đa ~300 ms khi STALE' (holds the old value for up to ~300 ms during STALE) and 'đang giữ' (holding).

In `RpmV2.h`, STALE is entered only when sinceLast > 3·period (line 345), and the value is min(lastValid, 60e6/(sinceLast·ppr)) (lines 348–349).

`stale.cpp` with an abrupt dropout:
- at 3000 RPM: OK 3000 → STALE 504 / 274 / 188 → NONE;
- at 30000 RPM: STALE 583 / 296 / 198 → NONE.

An operator reading telemetry would see an apparent collapse to a few hundred RPM.
- Suggested fix: Change both places to: 'STALE: mất xung > 3 chu kỳ; RPM hiển thị giảm theo thời gian từ xung cuối (≤ 1/3 giá trị cũ), ~0,3–0,4 s rồi NONE' (STALE: pulses missing for more than 3 periods; displayed RPM falls with the time since the last pulse, to a third of the old value or less, for ~0.3–0.4 s, then NONE).

## hw-docs-M3  [found by the verifier, severity low]  EGT log statistics marked [ĐO] (measured) hold only for the newer-firmware logs
- File/lines: PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md 28-30
- Evidence: The doc says 'EGT hợp lệ ≈ 99,9 %; 0 dòng lỗi khi bơm chạy' (EGT valid ≈ 99.9 %; 0 invalid rows with the pump running), marked as measured.

This is true for the 71 newer logs: 45,395 rows, 50 invalid, 0 with the pump on.

The 200 older logs contain 66 invalid rows. Four are isolated rows with the pump on:
- ECU045 at 718361 ms, with ign = 1;
- ECU046 at 512770 and 711441 ms;
- ECU048 at 364162 ms.

HW_DECISIONS carries the same unqualified sentence.
- Suggested fix: Add the scope: '(71 log của firmware mới; log cũ có 4 dòng lỗi lẻ khi bơm chạy)' (71 newer-firmware logs; the older logs have 4 isolated invalid rows with the pump running). Ask the lead to apply the same qualifier in HW_DECISIONS.
- LEAD DECISION (binding): Accept. Scope every log statistic: 71 newer-firmware logs (45,395 DATA rows, 50 invalid, 0 with the pump running); the 200 older logs hold 66 invalid rows of which 4 are isolated rows with the pump running (ECU045, ECU046 x2, ECU048).

## hw-docs-M4  [found by the verifier, severity low]  LEDC test sketch now targets the ECU starter output (GPIO25) and holds the starter at target forever with no stop path
- File/lines: PROJECT_CURRENT/Docs/STARTER_MOTOR_IMPLEMENTATION_GUIDE.md 349, 387-391, 406-423
- Evidence: The diff changed `MOTOR_PIN` from 27 to 25. The guide now labels it 'ESC starter trên board ECU (U4 chân 3)' (the starter ESC on the ECU board, U4 pin 3).

`loop()` ramps to `targetPWM` (up to 1450 µs) and then runs `delay(1000000); // Dừng forever` (stop forever). It re-enters the same branch every ~16 min, so the starter stays at the target indefinitely: no serial stop, no timeout, no return to 1000 µs.

The test steps (lines 406–423) do not require the starter to be decoupled or the fuel and glow to be disconnected. The only way to stop the starter is to pull power.
- Suggested fix: After the target is reached, hold for a bounded time (e.g. 10 s), then write 1000 µs and stop. Add a serial 's' command that immediately writes 1000 µs. Add a test precondition: engine dry, glow battery unplugged, starter run time limited. Test: the starter returns to 1000 µs on the timeout and on 's'.
- LEAD DECISION (binding): Accept. The example sketch must be safe when copied as-is: bounded run time, return to 1000 us, an immediate stop command, and the preconditions (engine dry, glow battery unplugged). Keep raw LEDC (no Servo library).

## hw-docs-M5  [found by the verifier, severity low]  'One of two things is true' inference omits a sheath not bonded to the engine body, and T1/T2 cannot detect that case
- File/lines: PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md 31-32, 86-94
- Evidence: The doc concludes that the high valid rate means either the junction is insulated or the glow supply is floating.

A third explanation fits the same data: a grounded-junction probe whose sheath is not in DC contact with the body (insulating compression gland, PTFE tape, oxide on the thread).

T1 measures thermocouple wire to sheath, and T2 measures body to ECU GND. Neither measures sheath to body. A later change (e.g. a new gland) could then silently create the body–T− path.

The same dichotomy is in HW_DECISIONS.
- Suggested fix: Add the third case. Add a T1b step: probe fitted, measure ohms from the sheath to the engine body. If this is open, record it and repeat T1b after any probe re-mounting.
- LEAD DECISION (binding): Accept: add the third case (grounded junction whose sheath is not in DC contact with the engine body) and the T1b measurement (sheath to engine body), to be repeated after any re-mounting of the probe.
