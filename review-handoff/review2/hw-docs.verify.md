# Independent verification of the hw-docs review (round 2)

Scope: the uncommitted hardware documentation in `PROJECT_CURRENT/Docs/`:
- new: `RPM_FRONTEND_REWORK.md`, `EGT_GLOWPLUG_GROUNDING.md`;
- corrected (git diff HEAD): `BringUp_Logs/README.md`, `JETENGINE_ECU_DESIGN_REFERENCE.md`,
  `STARTER_MOTOR_IMPLEMENTATION_GUIDE.md`.

Reference sources: `HW_DECISIONS.md` (binding), the netlist `hw/ECU_V2_20261204.net` and the BOM, `RpmV2.h`,
`EgtGuard.h`, `SPEC.md`, the bring-up logs and the SD logs.

The repository was not modified. All experiments are in
`SCR/fix/review2/work/hw-docs-verify/`:
- `RpmV2.h` (an unmodified copy of the firmware header);
- `acq2.cpp`, `trk.cpp`, `coast.cpp`, `step.cpp`, `stale.cpp`;
- `hpf.py`.

Build: `g++ -std=gnu++17 -O2 -w X.cpp -o X`. Python runs with `python3 -I`.

The simulations drive `RpmV2::onEdge()` and `update()` with realistic loop timing. Each loop takes a random
0.2–2.5 ms, and every 50th loop stalls for 6 ms.

The reviewer's own `acq.cpp` called `update()` exactly on millisecond boundaries. That makes every 100 ms window hold
exactly 40 edges, so every frame reads LOST. The random timing used here avoids that artefact.

## Verdicts

| id | verdict | severity |
|---|---|---|
| hw-docs-1 | CONFIRMED | medium |
| hw-docs-2 | CONFIRMED | low |
| hw-docs-3 | CONFIRMED | low |
| hw-docs-4 | CONFIRMED | low |
| hw-docs-5 | CONFIRMED | low |
| hw-docs-6 | CONFIRMED | low |
| hw-docs-7 | CONFIRMED | low |
| hw-docs-8 | PARTIAL | low |
| hw-docs-9 | PARTIAL | low |

### hw-docs-1 — CONFIRMED, medium

Gain is set at hand speed, where C15 attenuates the signal; W2(a) makes it worse.

The text:
- `RPM_FRONTEND_REWORK.md` M0.3 (lines 145–147) spins the shaft at "khoảng 1 vòng/s" (about 1 rev/s).
- M2 (lines 197–198 and 202) raises RP1 "khi quay tay/khí" (while turned by hand or air) until U1 = 1.5–1.8 Vpp.
- §10 line 346 checks U1 the same way.

The high-pass corner of C15 is 1/(2π · 10 µF · (R37‖1M)). Output of `hpf.py`:

| R37 | fc | \|H(1 Hz)\| | U1 in band when U1 is set to 1.6 Vpp at 1 Hz | U1 at 1 Hz after W2(a), for 1.6 Vpp in band |
|---|---|---|---|---|
| 4.7k | 3.40 Hz | 0.282 | 5.67 Vpp | 0.13 Vpp |
| 10k | 1.61 Hz | 0.528 | 3.03 Vpp | 0.24 Vpp |
| 22k | 0.74 Hz | 0.804 | 1.99 Vpp | 0.36 Vpp |
| 47k | 0.35 Hz | 0.943 | 1.70 Vpp | 0.43 Vpp |
| 100k | 0.18 Hz | 0.985 | 1.62 Vpp | 0.45 Vpp |

The largest unclipped LM358 swing is 2.0–2.6 Vpp (1.85–2.45 Vpp with W1). So for a weak magnet (R37 ≤ 10–22k),
setting the gain at 1 rev/s clips again at engine speed, which defeats M2 and M3.

Getting 1.6 Vpp at 1 Hz with R37 = 4.7k would need RP1 = 238k, which is above the pot's range. The fail branch on
line 205 ("giảm R37 một nấc", lower R37 one step) then raises the gain further.

After W2(a) (a 3.39 Hz corner in series with C15), U1 at 1 Hz is only 0.13–0.45 Vpp for ANY R37, and 0.03–0.22 Vpp at
0.5 Hz. So the §10 check "U1 quay tay/khí: sin 1,5–1,8 Vpp" and the M3 hand-spin check fail even when the build is
right.

The W2(a) text "3,4 Hz, giống C15" (3.4 Hz, same as C15; line 211) is true only for R37 = 4.7k.

Mitigation: the owner's earlier air spins ran at about 33 Hz, where |H| ≥ 0.99. This is why the severity is medium,
not higher. The doc, however, literally prescribes about 1 rev/s.

### hw-docs-2 — CONFIRMED, low

The acquisition floor in §4 (lines 121–123) is wrong.

`acq2`, 20 seeds × 10 s per speed, ppr 1, duty 0.5:
- 920–1120 RPM: never acquired. In 6–59 of 340 frames the state is `LOST` (more than 40 edges/s in a 100 ms window);
  the rest are `NONE`.
- 1140–1400 RPM: acquired in 20/20 runs. At 1180–1200 RPM, 11–31 of 340 frames still drop to LOST/NONE.

The reason: a pulse is pushed at the end of its active run. Acquisition therefore needs about (7 + duty) · P ≤ 400 ms,
which gives P ≤ 53 ms, i.e. at least about 1130–1140 RPM.

So:
- "có thể từ ~1 050 RPM" (possible from ~1,050 RPM) cannot happen.
- "chắc chắn từ ~1 200" (certain from ~1,200) is marginal.
- The `SIG` legend on line 91 labels LOST as "(nhiễu)" (noise), but a perfectly clean signal just below the floor
  shows LOST.

### hw-docs-3 — CONFIRMED, low

`coast` (exponential decay from 3000 RPM, τ = 1 / 2 / 4 s) goes `OK → NONE` at 391 / 437 / 474 RPM, with zero STALE
evaluations. STALE needs a gap longer than 3 × period, and a smooth coast-down never produces one.

A3 (line 310) expects "STALE → NONE" and "300–450 RPM". The doc's own §4 already says that below the range the state
goes to NONE.

### hw-docs-4 — CONFIRMED, low

A2 (line 309) says "đếm từ `rpmreset` trước mỗi bước" (counted from an `rpmreset` before each step). The starter steps
run at 1100–1400 µs, which is above `ESC_SAFE_US`, so the engine is live. SPEC line 73 refuses `rpmreset` and
`rpmdetail on` while `ENGINE_LIVE`. A plain `rpmdetail` is still allowed (SPEC line 199).

The same pattern appears in two more places:
- M4(b) (line 257) says "sau `rpmreset`" (after `rpmreset`) while the starter ESC runs.
- M3 (line 240) does the same if the check is done with the starter.

`step 1500 1800 0.3` and `step 3000 6000 0.2` show no state change at a step boundary, so the "short STALE at step
change" allowance in A2 is harmless.

### hw-docs-5 — CONFIRMED, low

`BringUp_Logs/README.md` lines 20–22 and `RPM_FRONTEND_REWORK.md` §1 item 3 (lines 24–25) say: "Mọi giá trị RPM trong
run 2 ứng với chu kỳ là bội số nguyên của 40,0 ms" (every RPM value in run 2 corresponds to a period that is an integer
multiple of 40.0 ms).

`RPM_TEST_STARTER_log_20260719_run2.txt` contradicts this:
- line 74: RPM=106952
- line 80: RPM=365854
- line 84: RPM=260870
- line 85: RPM=1507
- line 88: RPM=240964

All five occur with the ESC running (1250–1300 µs). They correspond to periods of 0.16–0.56 ms (sub-millisecond edge
pairs). The coast-down (lines 93–104) is clean.

Consequences:
- README line 22, "Log không chứa bằng chứng về EMI" (the log contains no evidence of EMI), is overstated.
- The RPM doc contradicts its own §11.

The binding HW_DECISIONS statement, that the 1500 RPM pinning is a 40 ms quantisation artefact, remains correct.

### hw-docs-6 — CONFIRMED, low

`EGT_GLOWPLUG_GROUNDING.md` lines 28–30 and 127 describe the ECU222 episode as "~21 s, starter quay đều khi máy đang
nguội, bơm tắt" (about 21 s, starter turning steadily while the engine cools, pump off).

They omit two things: the igniter or glow being OFF, and the starter command of 1260 µs. "~21 s" is the summed invalid
time.

The raw CSV, `LogFileFromSD/ECU222.CSV` rows 716–772:
- starter 1260, ign 0, pump 1000, valves 0;
- span 338926–366982 ms = 28.06 s;
- sub-episodes of 13.5 + 6.5 + 0.5 s;
- 44 empty EGT rows, plus the 2047.8 and 177.0 glitch rows.

HW_DECISIONS (binding) says: "starter-only cool-down spin (starter 1260 µs, igniter OFF, pump off, ~28 s)". The glow
OFF fact matters, because it is the evidence that rules out the glow-return explanation.

### hw-docs-7 — CONFIRMED, low

The esccal fallback in `STARTER_MOTOR_IMPLEMENTATION_GUIDE.md` line 254 says "tháo ống dầu bơm khỏi động cơ" (detach
the pump fuel line from the engine). The valves are held closed during calibration, so:
- opening the line downstream of the valves dead-heads the pump at full throttle;
- opening it upstream lets the pump spray fuel at full throttle.

Both outcomes are bad, and the text does not say which joint to open.

### hw-docs-8 — PARTIAL, low

The omissions are real:
- No power-off before swapping the KMZ10A or soldering (M0.5(a), M1–M4).
- No common GND for the 78L05 supply or the generator board.
- No instruction to restore cable pin 1.
- No volts check before the ohms reading in T2.

Overstated:
- The damage risk is negligible: every source is 5 V or current-limited.
- A generator without a common GND gives no signal, or one that is clearly wrong. That fails the step; it does not
  produce a false pass.

### hw-docs-9 — PARTIAL, low

Rule 3 (line 40, "thân động cơ không được có đường DC nào khác về GND", the engine body must have no other DC path to
GND) and the T2 ohms test already catch an RPM-board bracket path whatever its origin. Only the diagnosis hint is
narrower than it could be. Adding the sensor board as a named example is useful but not a defect.

## Missed findings

### M-A (medium) — the M0.4(c) pass criterion is evaluated before the rework and cannot be met

`RPM_FRONTEND_REWORK.md` lines 153–162.

M0.4 runs before M1–M4. It requires "ở (c) không có cạnh nào tại U2, `SIG=NONE`" (in (c), no edges at U2 and
`SIG=NONE`) with the starter running from its ESC.

Before the rework, the gain after the INA is 21.7–386× (HW_DECISIONS; doc §1). The comparator hysteresis is only about
70 mV, and U1 already clips at 0.08–3.82 V. So a starter field of only A_nut/100 at U3 (for example 5–15 mVpp) gives
0.1–5.8 Vpp at U1 and produces edges.

On that result the fail branch declares "sửa mạch điện tử không loại được … Không thuộc phạm vi các bước M1–M4" (the
electronics cannot remove it; outside the scope of M1–M4). That is a wrong diagnosis. It stops the procedure and
pushes the owner into mechanical changes: moving the sensor, a different magnet, an optical pickup.

After M2 and M3 the picture is different. The amplitude criterion A_nut ≥ 10 · A_st makes the starter contribution at
U1 at most 0.16 Vpp (±0.08 V), which is inside the ±0.155–0.17 V switching points.

### M-B (low) — the STALE value is not "held"

Line 88 says "giữ giá trị cũ tối đa ~300 ms khi STALE" (holds the old value for up to ~300 ms during STALE). Line 91
calls STALE "đang giữ" (holding).

In `RpmV2.h`:
- STALE is entered only when `sinceLast > 3 · period` (line 345).
- The reported value is `min(lastValid, 60e6 / (sinceLast · ppr))` (lines 348–349). That is at most lastValid / 3
  immediately, and it keeps falling.

`stale 3000`, an abrupt dropout at 3000 RPM:

```
t=3.000 OK    RPM=3000
t=3.100 STALE RPM=504
t=3.200 STALE RPM=274
t=3.300 STALE RPM=188
t=3.400 NONE  RPM=0
```

`stale 30000` gives 583 / 296 / 198, then NONE.

Someone reading telemetry during a dropout sees an apparent collapse to a few hundred RPM, not a held value.

### M-C (low) — the EGT log statistics are labelled [ĐO] (measured) without their scope

`EGT_GLOWPLUG_GROUNDING.md` lines 28–30: "EGT hợp lệ ≈ 99,9 %; 0 dòng lỗi khi bơm chạy" (EGT valid ≈ 99.9 %; 0 invalid
rows with the pump running).

This holds only for the 71 newer-firmware logs: 45,395 rows, 50 invalid, 0 of them with the pump on.

The 200 older logs contain 66 invalid rows. Four of them are isolated rows with the pump on:
- ECU045 at 718361 ms, with ign = 1;
- ECU046 at 512770 ms and at 711441 ms;
- ECU048 at 364162 ms.

HW_DECISIONS carries the same unqualified sentence, so the fix belongs in both places.

### M-D (low) — the starter-guide LEDC sketch now drives the real starter output and never stops it

`STARTER_MOTOR_IMPLEMENTATION_GUIDE.md` lines 349, 387–391 and 406–423.

The diff changed `MOTOR_PIN` from 27 to 25. The guide now says this is "ESC starter trên board ECU (U4 chân 3)" (the
starter ESC on the ECU board, U4 pin 3).

The sketch ramps to `targetPWM` (up to 1450 µs) and then calls `delay(1000000)` ("Dừng forever", stop forever) inside
`loop()`. Between the 16-minute delays it re-enters the same branch and keeps writing the target. The starter therefore
stays at the target indefinitely: there is no serial stop, no timeout, and no return to 1000 µs.

The test steps (406–423) do not require the starter to be decoupled, or the fuel and glow to be disconnected. The only
way to stop it is to unplug power.

### M-E (low) — the "one of two things is true" inference omits a third case

`EGT_GLOWPLUG_GROUNDING.md` lines 31–32 (the same wording is in HW_DECISIONS).

A high valid rate with a grounded-junction probe has a third explanation: the probe sheath is not in DC contact with
the engine body. Examples are an insulating compression gland, PTFE tape, or oxide on the thread.

T1 as written (probe to sheath) cannot tell this case apart. T2 measures body to GND, not sheath to body.

### Nits (not in the structured list)

- **M4(a), lines 253–255.** A square wave with Vpp = A_nut has a fundamental 4/π (about 1.27×) larger than a sine of the
  same Vpp. Above about 1 kHz the filters remove the harmonics, so the measured margin is optimistic by about 27 %.
  At the 0.61 worst case that is 1.17 Vpp against 0.9 Vpp, still about 3.6× the hysteresis, so it does not change the
  pass/fail result.
- **M0.3 measured with the DSO on AC.** At 1 Hz a scope AC-coupling corner can attenuate the reading. Prefer DC
  coupling with an offset (folded into the hw-docs-1 fix).
- **The starter-guide LEDC sketch** works only on core ≥ 3 (`ledcAttach`). It is labelled as such. The repo pattern
  (`escAttach` / `escWriteUs`, gated by `ESP_ARDUINO_VERSION_MAJOR`) would also cover core 2.

## Checked and found correct

- **Designators and pins** against the netlist and BOM: RP1 pins 1–2, RP2 pins 3–2, RP3 wiper, R34 lift side at U18.1,
  R36 / R38 / R33, C19 between U20 pins 4 and 1, C2, U19 pins 2 and 3, U13 / U12 / U3 / U1 / U2 / U14 / U16 / U21,
  cable XH-4 1 = 5V / 2 = GND / 3 = RPM_OUT / 4 = GND, R10 at U5.1, R2 to GPIO33 at U5.8, D1, starter U4 pin 3 =
  GPIO25, pump U9 pin 3 = GPIO26 via R20 220 Ω. The repo netlist `ECU_JET_20260723.net` differs only in RC vs U8 / U11.
- **Numbers recomputed:**
  - INA gain 19.3.
  - M3: VTH = 0.9706 · VREF; switching points +0.157…0.171 / −0.151…0.161 V; hysteresis 312–328 mV; VREF loading
    17 mV.
  - M4: pole frequencies; attenuation ≥ 0.73 at 2.53 kHz and ≥ 0.61 at 3.33 kHz.
  - W1: corner 27 Hz; drop 0.13–0.20 V.
  - W2: 3.39 Hz.
  - Clamp caps 102 / 51 / 97 / 48 µs.
  - 100 nF / 11 kΩ: about 1.5 ms to VIH.
  - T− error: 1 mV ≈ 24 °C; 12 µA × 3 Ω → about 0.9 °C.
  - LEDC duty: 1000 µs → 3276, 2000 µs → 6553.
- **EGT §6** matches `EgtGuard.h`: frame checks, median of 3, 600 ms restart with 2 frames ≤ 100 °C, CJ jump > 4 °C,
  E02 / E03.
- **The MAX31855 T−-to-GND statement** is consistent with the datasheet excerpt.
- **Public-repo hygiene:** no host names, credentials or personal data in the five docs. A grep found only `.net` file
  names.
- **Vietnamese:** clear and consistent. Every English gloss is marked.

## Commands used

```
cd SCR/fix/review2/work/hw-docs-verify/
g++ -std=gnu++17 -O2 -w acq2.cpp -o acq2 && ./acq2
./coast 1 1; ./coast 2 1; ./coast 4 1
./stale 3000; ./stale 30000
./step 1500 1800 0.3; ./step 3000 6000 0.2
python3 -I hpf.py
awk 'NR>=70&&NR<=104' PROJECT_CURRENT/Docs/BringUp_Logs/RPM_TEST_STARTER_log_20260719_run2.txt
awk -F, (ECU222.CSV rows 716-772; all LogFileFromSD/*.CSV invalid-EGT scan with pump/ign columns)
git diff HEAD -- PROJECT_CURRENT/Docs
```
