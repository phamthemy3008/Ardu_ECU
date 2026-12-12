# Hardware decisions reconciled by the lead reviewer (after the adversarial verification)

Sources: `review/hw-rpm.md` + `review/hw-rpm.verify.md`, `review/hw-system.md` + `.verify.md`, `review/logs.md`,
`hw/bom_values_V2.txt`, `hw/ECU_V2_20261204.net`, owner facts (`review/owner_facts.md`).
Where `hw/lead_notes_rpm_frontend.md` disagrees with this file, THIS FILE WINS (the verifier refuted parts of the lead
notes: claim C obsolete, D overstated, E wrong — stage-A DC noise gain is 1.05–1.15, not 33 —, H wrong: the capacitor
values proposed there would leave only 0.10–0.36 of the signal at 3.33 kHz and R36 47–68k with VTH = VREF gives a
too-large asymmetric hysteresis).

## RPM front end (KMZ10A → INA826 G=19.3 → LM358 ×2 → LMV393 → open-drain to GPIO33)
Facts: hand-soldered board; KMZ10A about 3–4 cm from the compressor-nut magnet, NO metal wall in between (so no
eddy-current attenuation, amplitude should be roughly constant with RPM); 1 electrical cycle per revolution expected
(2 cycles/rev would need kA/m fields — unlikely at this distance, but MEASURE it); the brushless starter (3 wires,
sensorless, 4–5 cm from the sensor) is a possible interference source (rotor magnets turning with the shaft, phase
currents, ESC PWM edges) — an N× RPM lock via the starter field is a WORST CASE, not the expected behaviour (an earlier
"BLDC interference" reading of the 19/07 log was a 40 ms quantisation artefact). Total gain after the INA is
21.7–386 (overall 419–7439×): the chain clips and works as a zero-cross detector with only 69 mV comparator hysteresis;
R32/C2 (3.39 kHz) sits AFTER the clipping stage; VTH comes from RP3 on +5 V (not ratiometric to VREF); a 2.5–3.3 kHz
"tone" is present in 15 of 71 logged sessions (source unknown: self-oscillation or supply ripple). The DSO "5 kHz sine"
reading in the logs is an auto-measure artefact; INA_OUT 1.21 Vpp / Vrms 0.45 is consistent with a ~33 Hz sine but
unconfirmed. D1 (3.3 V zener at GPIO33) loads the 10k pull-up: the pin sat at 1.84–1.99 V at rest. The bring-up README
tells the owner to re-fit a "TVS 3.3V" — wrong for a zener — and blames "EMI" for the 1500 RPM pin reading.

Rework plan, strictly measure-first:
- M0 (measure before changing anything): remove D1; at rest record noise/tone at U1 and U2 outputs; spin the rotor
  with the starter UNPOWERED (air/hand) and record A_nut = INA_OUT amplitude and the number of electrical cycles per
  revolution; with the starter rotor turning alone (decoupled) record its contribution; tone tests: replace the sensor
  by a dummy bridge (4 × 1.2 kΩ) and power the sensor board from a separate clean supply to see whether the tone is
  self-oscillation or supply-borne; finally crank coupled and compare with an independent optical/acoustic tach.
- M1 (ECU side, no risk): R10 pull-up 10k → 2.2k; 1 nF from GPIO33 to GND placed BEHIND the series resistor R2 (not the
  100 nF the guide suggests: 100 nF with 2.2k–10k kills pulses above a few kRPM); D1 never a zener — either leave it
  empty or fit a low-leakage ESD diode (VRWM ≥ 3.6–5 V, IR ≤ 1 µA) or a BAT54S to 3V3/GND.
- M2 (gain): choose R37 from the measured amplitude, R37 ≈ 102 kΩ × A_nut[Vpp] (1.2 Vpp → 100–120k, 0.5 → 47–51k,
  0.2 → 22k, 0.1 → 10k); RP2 at minimum; raise RP1 first; target ≈ 1.5–1.8 Vpp UNCLIPPED at U1 output.
- M3 (hysteresis and threshold): R36 470k → 100k and derive VTH from VREF: 10k from VREF to U19 pin 2 + 330k from
  pin 2 to GND (keep C16) → VTH = 0.969 × VREF, switching points VREF −0.163 V / +0.155 V. This only works together
  with W2 and after checking that U1 rests at VREF ± 50 mV.
- M4 (bandwidth before the comparator): 100 pF across R38+RP1, 220 pF across R33+RP2, C19 = 4.7–6.8 nF (bridge source
  resistance 1.2 kΩ counted), keep C2.
- W1 (supply): 22 Ω + 220 µF at the sensor board +5 V entry (note: costs LM358 headroom — check the swing).
- W2 (offset): AC-couple stage B (4.7 µF in series with R34) or replace the LM358 by an RRIO op-amp (MCP6002/TLV9002).
- Firmware settings afterwards: ppr = measured cycles per revolution; falling edge; minimum pulse width ≤ 150–250 µs
  and never above 30 % of the period at the over-speed limit (the new firmware clamps this automatically).

## EGT (MAX31855) and the glow plug
Facts: 2-wire type-K probe believed to be a grounded-junction type; single-pole glow plug switched by a 5 V relay
module, return current through the engine body; which battery feeds the glow plug is unknown. SD logs show EGT valid
≈ 99.9 % of rows; 44 of 46 invalid rows are one episode (ECU222): a starter-only cool-down spin (starter 1260 µs,
igniter OFF, pump off, ~28 s) — CORRECTED by the lead 2026-12-06 after re-reading the raw CSV (an earlier wording said
"igniter and starter both on"; that was wrong). So the glow-plug return-current explanation does NOT apply to that
episode; its cause is unknown (the old firmware did not log the MAX31855 fault bits). One episode in many starter runs:
"the starter causes EGT faults" is NOT statistically supported either; 0 invalid rows with the pump on. Glitch values such
as 2047.75 °C are first-valid-after-fault samples.
Guidance:
- Test: multimeter between either thermocouple wire and the probe sheath. < a few Ω → grounded junction; open →
  insulated junction (then none of the grounding restrictions apply).
- With a grounded junction the MAX31855 needs the engine body to FLOAT relative to ECU GND (T− must not be at GND; a
  body-to-GND connection gives SCG faults or wrong readings, and glow return current in the body shifts the reading).
  So the glow supply negative must not be the ECU/ESC negative — or use an insulated (ungrounded, thin-sheath) probe,
  or an isolated thermocouple front end. A MAX31856 does not remove this constraint.
- The valid-rate in the logs means that today either the junction is insulated or the glow supply is floating; the
  owner must confirm which before relying on EGT protection during ignition.
- Firmware now validates every MAX31855 frame, filters isolated glitches and shuts fuel off when EGT stays invalid.

## Other board-level notes
- RPM ISR/flash-write interaction: NVS/SD config writes are refused or deferred while the engine is live.
- Software resets do not reset LEDC/GPIO: firmware now forces outputs safe first thing in setup() and from the panic
  hook; a hardware pull-down on valve/igniter driver inputs and on the ESC signal lines remains recommended.
- Brown-out detector is enabled again: a supply that sags when the starter kicks in will now show as `RST=BROWNOUT`
  instead of running the CPU out of spec — fix the supply (bulk capacitance / separate BEC for the ECU).

## Corrections after the hw-docs review (2026-12-06)
- EGT log statistics scope: "valid ~99.9 %, 0 invalid rows with the pump on" holds for the 71 newer-firmware logs (45,395 DATA rows,
  50 invalid). The 200 older logs hold 66 invalid rows, 4 of them isolated rows with the pump running (ECU045, ECU046 x2, ECU048).
- The "either the junction is insulated or the glow supply floats" inference has a THIRD case: a grounded junction whose sheath is not
  in DC contact with the engine body (insulating gland, PTFE tape, oxide). Add test T1b: sheath to engine body, repeat after re-mounting.
- RPM gain must be set IN BAND (>= 10-20 Hz), not at hand speed: C15 attenuates to 0.28-0.99 at ~1 Hz depending on R37.
- M0.4(c) (starter alone -> no edges) can only be judged AFTER the rework; before it judge on the U3 amplitude ratios only.
