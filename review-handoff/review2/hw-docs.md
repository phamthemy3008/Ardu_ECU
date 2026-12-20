# Adversarial review, dimension hw-docs (round 2)

Scope: new `PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md`, new `PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md`,
the `git diff HEAD` of `PROJECT_CURRENT/Docs/BringUp_Logs/README.md`, `JETENGINE_ECU_DESIGN_REFERENCE.md`,
`STARTER_MOTOR_IMPLEMENTATION_GUIDE.md`. The repository was read only; nothing in it was modified.
Work files: `SCR/fix/review2/work/hw-docs/` (an identical copy of RpmV2.h, checked with
`diff -q`; rpmsim.cpp, acq.cpp, hpf.py, hpf2.py).

## Planned checks

1. Check every designator, pin and value against `hw/ECU_V2_20261204.net` and `hw/bom_values_V2.txt`. This covers RP1/RP2/RP3
   pins, C19, R33/R34/R36/R37/R38, U13/U14/U15/U16/U21 testpoints, D1, R2/R10, IGN_CTRL/R26/R28/GPIO32, TMP cable and
   R11–R14, U9/R20/R22/GPIO26, U4/R21/GPIO25, and the XH-4 RPM cable pinout.
2. Recompute the numbers:
   - INA gain and overall gain, C15 and W2 high-pass corners, R32/C2.
   - Old and new hysteresis and switching points, including VREF loading and the R10 pull-up path.
   - M4 poles and attenuation at 2.53 kHz and 3.33 kHz.
   - GPIO33 RC with 1 nF and 100 nF.
   - LM358 swing after W1, LM358 GBW and slew rate, INA826 bandwidth.
   - The R37 table and the clamp table.
   - Thermocouple µV/°C and the T2 example.
   - LEDC duty values.
3. Check the measure-first procedure: order, probe points, pass/fail numbers, damage risks, and gain calibration under
   the real high-pass filters.
4. Check consistency across the five docs and HW_DECISIONS, and look for estimates presented as [ĐO] (measured).
5. Check consistency with RpmV2.h (acquisition, tracking, STALE/LOST/NONE, RRPM, clamp, edges/pulses) and EgtGuard.h,
   and with the SPEC refusals (ENGINE_LIVE). Method: run the real RpmV2.h in a host simulation.
6. Check the EGT grounding reasoning against MAX31855 behaviour and the SD logs. This includes the ECU222 episode and
   EGT behaviour at glow on/off.
7. Check public-repo hygiene (host names, credentials, personal data) and the clarity of the Vietnamese.

## Findings

### hw-docs-1 (medium, confidence high on the arithmetic, medium on the field impact): gain is calibrated at hand speed, where C15 (and later W2) attenuate the signal

`RPM_FRONTEND_REWORK.md`, lines 145–147 (M0.3), 191–205 (M2), 207–211 (W2), 233–238 (M3), 271–285 (R37 table) and 346.

What the doc says:
- M2 sets U1 = 1.5–1.8 Vpp "quay tay/khí" (by hand or air), with the DSO at 200 ms/div. M0.3 describes hand rotation as
  "~1 vòng/s" (about 1 rev/s, so the signal is about 1 Hz).
- The R37 table (section 6) uses in-band gain only: `U1 = A_nut × 2 × (51k+RP1)/R37`.

Why this is wrong at hand speed:
- The input high-pass is C15 10 µF into R37‖R35 (1 MΩ), so its corner moves with R37. The doc itself notes τ ≈ 1 s
  "với R37 lớn" (line 199).
- Output of `python3 -I hpf.py`:
  ```
  R37   fc(Hz)  |H|@0.5Hz |H|@1Hz |H|@2Hz |H|@20Hz   -> U1 in band if set to 1.6 Vpp at 1 Hz
   4.7k  3.40    0.145    0.282   0.507   0.986      5.67 Vpp
  10.0k  1.61    0.297    0.528   0.779   0.997      3.03 Vpp
  22.0k  0.74    0.560    0.804   0.938   0.999      1.99 Vpp
  47.0k  0.35    0.816    0.943   0.985   1.000      1.70 Vpp
  100.0k 0.18    0.944    0.985   0.996   1.000      1.62 Vpp
  ```
- For the likely small-magnet cases (A_nut 0.05–0.2 Vpp, so R37 4.7–22k), calibrating at ~1 Hz gives 2–5.7 Vpp in band.
  The LM358 headroom is only +1.0–1.3 V above VREF (line 201), so U1 clips at engine speed. That recreates P1, which
  the doc and README now call a defect.
- With R37 = 4.7k, RP1 at maximum gives only ~0.9 Vpp at 1 Hz. The M2 fail branch ("RP1 tối đa vẫn < 1,5 Vpp → giảm
  R37", i.e. RP1 at maximum still below 1.5 Vpp, so lower R37) then pushes the gain even higher.

The same problem after W2(a):
- W2(a) adds a second high-pass (4.7 µF with R34 10k, 3.39 Hz). The text "giống C15" (same as C15) is only true for the
  old R37 = 4.7k.
- In M3 step 3 ("Quay tay/khí", by hand or air), a correctly set U1 of 1.6 Vpp in band shrinks at 1 Hz to the values
  below (`python3 -I hpf2.py`):
  ```
  R37 4.7k: 0.13 Vpp | 10k: 0.24 | 22k: 0.36 | 47k: 0.43 | 100k: 0.45   (0.5 Hz: 0.03–0.22 Vpp)
  ```
- The M3 hysteresis is 0.31–0.33 V (line 230). The comparator therefore misses pulses, or toggles only marginally.
- The doc's diagnosis for this case is "thiếu xung → biên độ U1 quá nhỏ" (missing pulses, so U1 amplitude too small,
  line 238). That invites more gain, which again means clipping at speed.

Gaps in the M2 fail branch:
- There is no case for "U1 flat-topped while RP1 is already 0". That case needs a larger R37.
- The likely trigger: M0.3 reads A_nut with the DSO in AC coupling at ~1 Hz. The DSO152 AC-coupling corner is unknown
  (this sub-point is low confidence), so A_nut can be under-read, R37 then comes out too small, and that case appears.

Fix:
- Set and verify gain (M2, the section 10 table at line 346, M3 step 3) at a steady air-driven speed of at least
  ~20 Hz (≥ 1 200 RPM), where |H| ≥ 0.98. Alternatively, divide the hand-speed reading by |H(f)| for the fitted R37.
- Read A_nut with DC coupling (using the position offset) or at ≥ 10 Hz.
- Correct the W2 corner text.
- Add the fail branch "flat tops with RP1 = 0 → raise R37 one step".

### hw-docs-2 (low, confidence high): the section 4 acquisition numbers are wrong, and a clean slow signal shows SIG=LOST

`RPM_FRONTEND_REWORK.md`, lines 91 and 117–124; it also affects M3 step 4 at line 235.

What the doc says (line 122): "chắc chắn từ ~1 200 RPM … có thể từ ~1 050 RPM" (certain from ~1 200 RPM, possible from
~1 050 RPM). Line 91 explains `LOST` as noise ("nhiễu").

What the real RpmV2.h does (`acq.cpp`, run against an identical copy of RpmV2.h; clean square wave, 20 phases each,
8 s):
```
ppr1 RISING 0.5: 1060..1120 rpm: OK in 0/20, LOST shown in 20/20; 1140..1180: 20/20; 1200: 11/20 (9 stuck LOST); >=1220: 20/20
ppr2 FALLING .44: 1060..1120 pulse-rate: 0/20 (LOST); 1140: 10/20; 1200: 9/20; >=1220: 20/20
```

Why:
- A pulse becomes visible to `collect()` only when its active run ends (the ISR pushes it then).
- Acquisition needs `ACQ_N` intervals whose ends lie within 400 ms of `nowUs`, evaluated every 100 ms. That means about
  7 periods, plus the duty fraction, plus the evaluation delay, must fit in 400 ms. This gives ≈ 1 130 RPM, not 1 050.

Why a clean signal shows LOST:
- `edgesPs_` is computed per 100 ms window. At 33–37 edges/s it reads 30 or 40.
- `state_ = (edgesPs_ >= 40u) ? LOST_NOISY : NO_SIGNAL`, so a clean signal at ~1 000–1 130 RPM shows SIG=LOST in most
  frames.
- The doc tells the owner to read LOST as noise.

The exact-1 200 RPM lock-out (period 50 ms, phase-locked to the 100 ms evaluation) appears only with zero jitter, so it
has little practical weight.

Fix:
- State "acquires from ≈ 1 150 RPM (ppr 1)".
- Say that LOST can appear with a clean signal between ~1 000 and ~1 150 RPM.
- In M3 step 4, ask for ≥ 1 400 RPM.

### hw-docs-3 (low, confidence high): acceptance A3 expects STALE → NONE, but the firmware goes OK → NONE

`RPM_FRONTEND_REWORK.md`, line 310 (also line 123).

`rpmsim.cpp` output (real RpmV2.h):
```
coast-down linear 3000->0 over 20 s : t=19.100 true=435  state NONE   (previous state OK)
coast-down exponential tau 3 s      : t=7.500  true=430  state NONE   (previous state OK)
```

Why:
- STALE needs `sinceLast > 3 × period_` (line 345). During a smooth coast-down this never happens, because the pulses
  keep arriving.
- Tracking is lost instead when 3 intervals no longer fit into the 400 ms span (≈ 430–450 RPM). With edges/s below 40,
  the state becomes NO_SIGNAL directly.

Effect: a tester following A3 literally sees the "wrong" sequence and may fail a correct build.

Fix: change A3 to "then `NONE` (a brief `STALE` is also acceptable)".

### hw-docs-4 (low, confidence high): A2 asks for `rpmreset` before each starter step, but it is refused while the starter runs

`RPM_FRONTEND_REWORK.md`, line 309.

- The doc says "tổng cạnh / tổng xung hợp lệ (đếm từ `rpmreset` trước mỗi bước)" (total edges / total valid pulses,
  counted from an `rpmreset` before each step), while the starter steps 1100 → 1400 µs.
- SPEC §2.1: `engineLive() = … || startUs > ESC_SAFE_US || …`. The ENGINE_LIVE refusal list includes `rpmreset` (SPEC
  line 73). The doc says so itself at line 103.
- So the instruction cannot be executed.

Fix: issue `rpmreset` once before A2, then record the edge and pulse totals at each step boundary and use the
differences.

### hw-docs-5 (low, confidence high): the README claim "Mọi giá trị RPM trong run 2 … bội số nguyên của 40,0 ms" is false

`PROJECT_CURRENT/Docs/BringUp_Logs/README.md`, lines 20–23.

The README claims every RPM value in run 2 corresponds to an integer multiple of a 40.0 ms period.
`RPM_TEST_STARTER_log_20260719_run2.txt` contradicts this:
```
74: PWM=1250us | RPM=106952 ... NOISE=NOISY
80: PWM=1270us | RPM=365854 ... NOISE=NOISY
84: PWM=1290us | RPM=260870 ... NOISE=NOISY
88: PWM=1300us | RPM=240964 ... NOISE=NOISY
```
- These are periods of 0.16–0.56 ms, and they occur only while the ESC was driving the starter.
- So "Log không chứa bằng chứng về EMI" (the log contains no evidence of EMI) is overstated. The log does contain
  sub-millisecond double pulses during starter operation. They are consistent with noise or with P1's missing
  hysteresis; the log alone cannot separate the two.
- The README's main conclusion (the 1500 pin is a 40 ms counting artefact, so measure first) still holds.

Fix: "Mọi giá trị RPM ổn định …; ngoài ra có 4 gai 107k–366k RPM chỉ khi ESC chạy — xung đôi ngắn, nguồn gốc chưa rõ"
(all stable RPM values …; additionally 4 spikes of 107k–366k RPM, only while the ESC runs: short double pulses, origin
unknown).

### hw-docs-6 (low, confidence high): the ECU222 episode is not described as a starter-only spin with the glow OFF

`EGT_GLOWPLUG_GROUNDING.md`, lines 28–30 and 127.

- The doc says "~21 s, starter quay đều khi máy đang nguội, bơm tắt" (~21 s, starter turning steadily while the engine
  cools, pump off).
- It does not state that the igniter/glow was OFF or that the starter was at 1260 µs.
- In a document about glow return current, that omission is the key fact: it is what rules the glow path out for this
  episode.
- The raw CSV (`LogFileFromSD/ECU222.CSV`): all 44 empty-EGT rows plus the 2047.8 glitch row have starterUs = 1260,
  ign = 0, pumpUs = 1000, valves 0. They run from 338 926 to 366 982 ms, a 28.1 s span. The EGT is 53.3 °C before and
  45.8 °C after.
- HW_DECISIONS says "~28 s"; "~21 s" matches neither the span nor the 44 × 0.5 s ≈ 22 s of invalid samples.
- The cause is correctly marked [CHƯA BIẾT] (unknown).

Fix: "đợt quay nguội chỉ có starter (1260 µs), glow TẮT, bơm 1000 µs, kéo dài ~28 s (44 mẫu lỗi)" (starter-only
cool-down spin at 1260 µs, glow OFF, pump 1000 µs, ~28 s long, 44 invalid samples).

### hw-docs-7 (low, confidence medium): the esccal fallback advice "tháo ống dầu bơm khỏi động cơ" leaves fuel being pumped at full throttle

`STARTER_MOTOR_IMPLEMENTATION_GUIDE.md`, line 254.

- `esccal start` drives BOTH ESCs to 2000 µs for up to 5 s, with the valves held closed (line 251–253).
- For the case where the ESC is already armed, the guide says to detach the pump's fuel line from the engine
  ("tháo ống dầu bơm khỏi động cơ").
- If the line is opened between the pump and the valves, the pump sprays kerosene at full speed for up to 5 s onto a
  bench that holds a glow plug, ESCs and LiPo packs.
- If it is opened downstream of the valves, the pump dead-heads against the closed valves.
- Neither outcome is safe, and the instruction does not say which joint to open.

Fix: unplug the pump motor from its ESC (or the pump's battery), or take the pump's suction line out of the tank and
lead the outlet into a container. Also repeat that `esccal` must never be started with an armed ESC.

### hw-docs-8 (low, confidence medium): procedure steps miss power-off and ground-reference instructions

`RPM_FRONTEND_REWORK.md`, lines 165–168 (M0.5) and 253–255 (M4); `EGT_GLOWPLUG_GROUNDING.md`, lines 91–94 (T2).

- M0.5(a) swaps the KMZ10A for a dummy bridge, and M1–M4 are solder rework. None of these steps says to power down
  first.
- M0.5(b) cuts cable pin 1 and feeds the board from a 9 V battery through a 78L05. It names only the +5 V entry: the
  78L05 GND tie point (the sensor-board GND, U15) is not named, and there is no instruction to restore pin 1 afterwards.
- M4 injects a square wave from a second ESP32 through 1 µF + 47 kΩ into U13. It never says to connect that board's GND
  to the sensor-board GND. Without a common ground the injection has no defined return path; it may still appear to
  work through the laptop USB grounds, so the result is ambiguous.
- EGT T2 measures ohms "mọi pin và dây cắm đúng như khi chạy" (with every battery and lead connected as when running),
  without first checking that there is no DC voltage between the engine body and ECU GND. An ohmmeter reading across a
  live loop is meaningless.

The damage risk is small, because every source involved is current-limited or 5 V. The main issue is ambiguity for a
hand-soldered, one-person bench.

Fix:
- Add "tắt nguồn ECU và rút pin ESC trước khi rút/cắm KMZ10A hoặc hàn" (power off the ECU and unplug the ESC battery
  before removing or inserting the KMZ10A or soldering).
- Add "GND của nguồn 78L05 / board phát xung nối U15 TP_GND" (78L05 supply GND / generator board GND to U15 TP_GND).
- Add "nối lại chân 1 sau khi đo" (reconnect pin 1 after the measurement).
- In T2, add "đo V DC trước, phải ≈ 0 V, rồi mới đo Ω" (measure DC volts first, it must be ≈ 0 V, then measure ohms).

### hw-docs-9 (low, confidence low): the list of second body-to-GND paths omits the RPM sensor board

`EGT_GLOWPLUG_GROUNDING.md`, lines 23–24, 40 and 94.

- The examples of a second DC path between the engine body and ECU GND do not include the RPM sensor board.
- That board's GND is ECU GND (cable pins 2 and 4), and it is mounted on the engine 3–4 cm from the compressor nut.
- A metal bracket, standoff or screw touching its ground plane creates exactly the body–GND path that gives SHORT_GND
  with a grounded-junction probe.
- T2 would detect it, but the diagnosis text points only at a shared glow battery.
- Confidence is low because the board's mounting is not documented.

For the record, the logs support the doc's main inference:
- 11 822 rows with ign = 1, of which only 14 have invalid EGT.
- 31 glow-on and 36 glow-off transitions without fuel show no EGT step: median 0 °C, maximum 9 °C, against a baseline
  p95 of 1.2 °C per sample.

Fix: add "board cảm biến RPM gắn lên thân máy bằng vít/giá kim loại" (RPM sensor board fixed to the body with metal
screws or brackets) to the examples and to the T2 "~0 Ω" diagnosis.

## Checked with no finding

Designators and pins (netlist and BOM), all correct:
- RP1 pins 1–2; RP2 pins 3–2; RP3 wiper pin 2; C19 between U20 pins 4 and 1.
- R38+RP1 across U18 pins 2–1; R33+RP2 across U18 pins 6–7; R34 lift side at U18.1.
- U13/U14/U15/U16/U21 testpoints; D1 footprint behind R2; R10/R2 nets.
- IGN_CTRL/R26/R28/GPIO32; TMP XH-6 pinout, R11–R14, GPIO18/5/19.
- U9/R20/R22/GPIO26 (pump ESC); U4/R21/GPIO25 (starter); RPM XH-4 pinout.

Numbers, all reproduced:
- G = 19.3; overall gain 419–7439; C15 3.40 Hz at R37 4.7k; R32/C2 3386 Hz; old hysteresis ~70 mV.
- M3: VTH = 0.9706 × VREF, switching points +0.157…+0.171 / −0.151…−0.161 V, hysteresis 312–328 mV, VREF loading
  17.2 mV.
- M4 poles; attenuation ≥ 0.73 at 2.53 kHz and ≥ 0.61 at 3.33 kHz; C19 corner 114 kHz → 17–24 kHz.
- R37 table rows; RP1 formula.
- GPIO33 RC: 1.0 / 3.2 µs with 2.2k + 1 nF; 100 nF → ~1.5 ms → 17.3k RPM.
- LM358: headroom +1.0–1.3 V, after W1 drop 0.13–0.20 V; slew needed 0.019 V/µs vs 0.3 V/µs; BW ≥ 44 kHz at the
  highest stage gain.
- INA826 BW ≫ 3.3 kHz; W1 corner 27 Hz.
- Clamp table 102/51/97/48 µs, which matches `cap = 18e6/(1.15·lim·p)`.
- Edges/pulses = 2.00 at 42k and 152k RPM (sim); RRPM = edges/s × 30/ppr.
- Thermocouple 24.4 °C/mV; T2 example 12 µA × 3 Ω ≈ 0.9 °C.
- LEDC duty 3276 / 6553 at 16 bit / 50 Hz.

Consistency:
- EGT section 6 matches EgtGuard.h and SPEC: frame rejection rules, fault types, CJ jump 4 °C, median-of-3, 600 ms
  restart with 2 frames ≤ 100 °C, E03 after 1 s, EGT_INVALID refusals, cooling-blow rules.
- The MAX31855 statements are right: T− is referenced to GND, a second path gives SCG or an offset, and a MAX31856
  does not help.
- Design-reference hardware corrections are right: MAX31855 U6 with 100 Ω series resistors, and the pump as an ESC on
  U9/GPIO26.
- The starter guide's pins, LEDC code and brownout note are consistent with SPEC and HW_DECISIONS.
- Public-repo hygiene: no host names, credentials, e-mails or internal paths in the five docs.

## Commands

```
cd SCR/fix/review2/work/hw-docs
diff -q /home/user/Ardu_ECU/PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h RpmV2.h   # identical
g++ -std=gnu++17 -O2 -w -o rpmsim rpmsim.cpp && ./rpmsim    # acquisition, coast-down, edges/pulses
g++ -std=gnu++17 -O2 -w -o acq acq.cpp && ./acq             # acquisition threshold vs phase, LOST share
python3 -I hpf.py ; python3 -I hpf2.py                       # C15 / W2 high-pass attenuation
python3 -I (inline) over LogFileFromSD/*.CSV                 # ECU222 rows; EGT validity and steps at glow on/off
grep -n RPM= BringUp_Logs/RPM_TEST_STARTER_log_20260719_run2.txt
```

## Coverage

Checked:
- All five docs in scope against the netlist, the BOM, RpmV2.h, EgtGuard.h, SPEC and HW_DECISIONS.
- All formulas recomputed.
- RpmV2 behaviour simulated with the real header.
- SD logs and bring-up logs re-read for every [ĐO] claim used.

Not checked:
- Datasheet-level parameters that need the physical parts: the DSO152 AC-coupling corner, LMV393 sink capability at
  1.5 mA (taken from the datasheet as the doc does), the ZJTM-04A output stage, and the MAX31855 module's 10 nF
  capacitor.
- The rewritten design-reference flow-sensor note: it assumes a true open-collector output; this is plausible but
  cannot be proven from the repo, so it is not reported.
- The bench procedure was not executed on hardware.
- ECU_ManualV1.ino and index.html were out of scope.
