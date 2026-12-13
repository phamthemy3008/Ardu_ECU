# Curated findings for the EGT module (EgtGuard.h + tests/host/egt) and its integration recipe.
STATUS: reported by an adversarial reviewer with experiments, but NOT independently verified (the verifier run was cut off).
So: REPRODUCE EACH ITEM FIRST with the reviewer's experiment (fix/review2/work/mod-egt/) or your own; fix what is real, reject
with proof what is not. Full reviewer report: fix/review2/mod-egt.md - read it completely.

## LEAD DECISIONS (binding)
D1. esccal vs trips (mod-egt-7 and the OPEN item in F4.md): for the trip evaluators E03, E06 (both paths), E07 and the W07 warning,
    "fuel on" means fuelOn() && !escCalActive (during ESC calibration the valves are forced closed and calibration is refused while
    the engine is live). E02 stays active during esccal. Implement this once as a helper in the firmware and use it everywhere.
D2. Flapping sensor (mod-egt-1): E03 must not be defeated by short valid windows. Principle: with fuel on, an EGT that is invalid
    for more than about half of the time over any span of about 3 s must trip E03, and a continuous invalid period of 1000 ms must
    still trip as specified; isolated invalid frames as found in the recorded logs must never trip (the replay of all logs must
    stay at 0 false E02/E03 - the 2 legitimate E03 in ECU019 remain). Choose the mechanism (e.g. a leaky accumulator) by experiment
    and state its exact parameters.
D3. Alternating readings (mod-egt-2): the over-temperature decision must not be defeated by every 2nd sample reading low. Use
    "2 of the last 3 accepted samples over the limit" (or an equivalent you can justify) for the absolute limit; decide by the
    log replay and the noise tests whether the projection limit can use the same rule without false trips.
D4. Restart / staleness (mod-egt-3, -4): after a gap the first output must not inject an unfiltered frame into the gradient or
    count alone towards E02; "ok" must mean that the newest ACCEPTED frame is younger than 600 ms (state the worst-case age of the
    displayed value); a gradient that cannot be computed must be visible to the caller (so PEGT is not silently "0 = fine").
D5. Cold-junction check at cold ambient (mod-egt-6) and the IRAM_ATTR fallback (mod-egt-9): fix both; never define a generic macro
    name such as IRAM_ATTR in the header (use a module-specific one), so the placement of other ISRs cannot be affected.
D6. Trip report must show the sample that caused the trip (mod-egt-8).
D7. Tests (mod-egt-5): add a pin-level test for egtReadRaw and FAIL-able tests for every item above; report surviving mutants.


## mod-egt-1  [UNVERIFIED, reviewer severity medium, confidence medium]  Fault bursts with short valid windows defeat E03 and blind PEGT; over-temperature found 0.7-2.9 s late (regression)
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h 112-122, 143-153, 217-223
- Reviewer evidence: Test: work/mod-egt/exp/exp_e03flicker.cpp, which models the literal recipe loop. After priming, every N reads = 2 good frames + (N-2) SHORT_GND frames, ramp from 300 C, defaults 800/740.
- N=8 (a pair every 960 ms), 50/100/300 C/s: E02 at +720/+1320/+1718 ms after the true EGT crosses 800 C, overshoot +36/+132/+500 C. E03 fires in 0 of 192 cases. The EGT is shown valid about 60% of the time.
- N=10: +1200 to +2198 ms. N=13: +1920 to +2918 ms (+500 C is the ramp cap).
- The old firmware rule on the same frames (exp_e03flicker_old.out) trips at -2640 to -52 ms, i.e. before 800.
Mechanism:
- Each pair is a restart and yields one sample (DEVIATION 5).
- With the previous sample at least 960 ms old, the gradient never has 3 samples within 1 s, so it is 0 and PEGT equals the current value.
- E02 needs 2 hot samples about 1 s apart.
- The continuous 1000 ms E03 timer is reset by every pair.
I found this pattern only once in the logs (1 short valid window in 53,129 rows). Intermittent short-to-ground or open faults are the field fault class that P2 lists as an OPEN issue.
- Failure scenario: In flight, a loose or vibrating thermocouple connector gives 2 good reads about once a second and faults otherwise. The engine starts over-heating at 300 C/s. Fuel is cut about 1.7 to 2.9 s after the EGT passes 800 C, when the true EGT is about 1300 C. E03 never fires. The old firmware would have cut fuel before 800 C.
- Reviewer suggested fix: Make E03 tolerant of intermittent faults. Two options I tested:
- Leaky E03 (work/mod-egt/EgtGuard.leaky.h): invalid time adds, valid time drains at half rate, trips at 1000 ms. E03 fires in 8 of 9 cases. My replay gives 0 false E03. 4 E03 checks in test_trips.cpp need updating.
- Count "gradient unknown" as invalid for E03 (work/mod-egt/EgtGuard.gradok.h). Fires in 9 of 9 cases, before 800. My replay gives 0 E02 and 0 false E03. Only test_trips.cpp:239 needs updating.
An untested alternative is to also feed the older of the 2 agreeing restart frames into the gradient history.

## mod-egt-2  [UNVERIFIED, reviewer severity medium, confidence medium]  Every 2nd read plausibly low disables E02 while the EGT is shown valid (regression)
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h 99-109, 157
- Reviewer evidence: Test: work/mod-egt/exp/exp_hide2.cpp (output exp_hide2_orig.out). 4 s of clean frames, then every 2nd read = true EGT - X.
- Projection check off, true EGT 780 C then rising at 2/5/20 C/s:
  - X=250: never trips in 240 of 240 cases. The true EGT reaches 1000 C and the shown EGT stays valid.
  - X=150: trips at +75.2/+30.3/+7.7 s.
  - X=60: trips at +30.3/+12.3/+3.1 s.
  - Old rule: +0.24 to 0.36 s.
- Defaults 800/740, true EGT rising from 720 C: +4.7 to +122 s after the true EGT crosses 740. At 2 C/s the true EGT is about 985 C at the trip. Old rule: -1.8 to -10.8 s.
Mechanism: the median of [L,H,L] is L and of [H,L,H] is H. Accepted samples therefore alternate hot and cold, and `run = hot ? run+1 : 0` never reaches 2.
P2 OPEN 1 lists "50 % alternating glitches" only as a median limit causing nuisance trips. It does not cover this unsafe direction.
Random 30-50% low reads also get worse: +1.6 to 4.0 s, against +0.7 to 1.5 s for the old rule.
The mechanism is certain. I know of no physical cause for strict alternation, so the real-world likelihood is low.
- Failure scenario: A marginal DO line (P2 notes DO has no pull-up) or interference corrupts every other conversion to a plausible lower value. The engine over-heats to 1000 C or more while the dashboard shows a valid EGT, and E02 never fires.
- Reviewer suggested fix: Trip E02 when 2 of the last 3 accepted samples are hot, keeping the 2-consecutive rule as a subset. A 3-bit history is enough. Tested in work/mod-egt/EgtGuard.2of3.h:
- All alternating cases trip at +600 to 720 ms with the projection check off, and before 740 with the defaults.
- All 22 repo tests pass, and my replay gives 0 E02.
Also correct the OPEN 1 wording.

## mod-egt-3  [UNVERIFIED, reviewer severity low, confidence high]  The restart path passes one unfiltered frame into the value and the gradient: false E02 and gradient sign flips
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h 143-153, 157-160, 217-230
- Reviewer evidence: Output: work/mod-egt/exp/exp_restart_glitch.out.
- Steady 600 C, fuel on, a 5-frame FAULT burst, then good frames 600, 660, 600, 600... The gradient goes +65.8 (projection 857 > 740), then +26.3, then -250 C/s (projection -150), then -150 and -100.
- Smallest single-read glitch that gives a false E02 when it is the 2nd frame after a burst: +69 C at 650 C, +31 C at 700 C. In steady state, no glitch under 100 C trips.
- 2-read glitches with no gap give a false E02 from +74 C at 300 C down to +7 C at 700 C. P2 OPEN 1 says "+130 C at a cold engine", which understates this.
DEVIATIONS 5 and 8 are each accepted, but their combination was not analysed.
- Failure scenario: One noisy frame arrives straight after a short fault burst while running near 650-700 C. This gives a nuisance E02 shutdown, which means a flame-out in flight. Or the -250 C/s gradient masks the projection check for about 3 samples and shows a nonsense dEGT.
- Reviewer suggested fix: Treat the first sample after a restart as provisional: keep it out of the gradient until a 3rd frame confirms it, or use the median with the newest pre-gap value. Update OPEN 1 with the measured thresholds.

## mod-egt-4  [UNVERIFIED, reviewer severity low, confidence high]  Sparse good frames: EGT shown valid on data up to 1.2 s old, gradient silently 0
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h 166, 223
- Reviewer evidence: Output: work/mod-egt/exp/exp_sparse.out, with 1 good frame in 5 (600 ms apart).
- The EGT is valid all the time, but the shown median reflects frames up to 1195 ms old.
- The gradient is always 0, and the dashboard shows dEGT=0.0.
- E02 trips at +880 ms / +88 C at 100 C/s and +1213 ms / +364 C at 300 C/s. E03 never fires.
- With 1 good frame in 4, the maximum age is 955 ms and the gradient is correct.
This is not a regression (the old firmware never trips here) and it conforms to the SPEC definition of valid.
The gradok variant fires E03 in all 1-in-5 cases, with 0 false E03 in the replay.
- Failure scenario: With 80% of frames faulty, the operator sees a valid EGT and a flat 0.0 C/s trend while the engine heats at 300 C/s. Fuel is cut 1.2 s late, at a true EGT of about 1160 C.
- Reviewer suggested fix: Report the gradient as unknown (NaN or a flag) instead of 0.0, and count it toward E03 (gradok variant). Alternatively, require at least 3 good frames in the last 1 s for the EGT to count as valid while fuel is on.

## mod-egt-5  [UNVERIFIED, reviewer severity low, confidence high]  egtReadRaw has no test; 9 of 40 mutants survive
- File/lines: tests/host/egt/test_trips.cpp whole suite (EgtGuard.h:80-96, 99-109, 217-230 untested)
- Reviewer evidence: Output: work/mod-egt/mut/mutate.out, 31 of 40 killed.
Survivors:
- M26-M29 in egtReadRaw: sampling after the falling edge, 31 clocks, CS low before the clock idles, no CS-to-clock delay.
- M12b: least-squares slope replaced by a 2-point slope.
- M14b: projection-check gate raised from c>100 to c>300.
- M16b: run counter reset when fuel is off, which contradicts DEVIATION 3.
- M30: E03 fired latch removed.
- M25: equivalent.
My fake-chip test work/mod-egt/exp/test_readraw.cpp passes on the original (0 wrong of 20,000, 0 timing violations) and kills M26-M29.
- Failure scenario: A later edit swaps the clock edge or drops a clock in egtReadRaw. Every host test still passes, but the firmware reads shifted frames. These pass all structural checks at a cold-junction temperature of 8 C or below (see mod-egt-6).
- Reviewer suggested fix: Add:
- a bit-level egtReadRaw test (adapt exp/test_readraw.cpp);
- a noisy-ramp test that separates least squares from a 2-point slope;
- a projection-check test at a value of 150-300 C;
- a "fuel off then on while hot" E02 test (DEVIATION 3).

## mod-egt-6  [UNVERIFIED, reviewer severity low, confidence high]  The cold-junction check is blind at cold ambient (CJ <= 4-8 C); the comment's claim is false there
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h 20-21, 196-208
- Reviewer evidence: Output: work/mod-egt/exp/exp_slip.out. Sweep over every TC from 20 to 1300 C, all 32 slip positions, and an extra or missed clock edge.
- A 1-bit slip changes CJ by CJ (x2) or CJ/2 (/2). That stays within the 4 C tolerance when CJ <= 4 C (extra edge) or <= 8 C (missed edge).
- In that range every decodable slipped word is accepted as GOOD, with TC errors of -1020 to +672 C (extra edge) or -648 to +255 C (missed edge).
- At CJ >= 10 C, no TC-corrupting slip passes.
This is the 2-consecutive-shifted-frame case DEVIATION 1 was added for.
Lock-out happens if the reference is more than 4 C stale and a corrupted frame arrives at least every 3rd good frame. It is permanent but fail-safe (E03).
- Failure scenario: Winter flying with the board at about 5 C. Two consecutive frames are clock-shifted (for example from interference on SCK). They pass the median and the CJ check, and give a false E02, or hide a hot reading for 2 samples.
- Reviewer suggested fix: Use a tolerance that scales with the reference, e.g. |cj - ref| > min(4, 0.25*|ref| + 0.5). Near 0 C, combine this with a physical bound on the TC rate whenever CJ changes. Correct the comment and DEVIATION 1 to state the blind range.

## mod-egt-7  [UNVERIFIED, reviewer severity low, confidence medium]  Following the recipe, E03 aborts ESC calibration when no thermocouple is fitted
- File/lines: SCR/fix/notes/P2.md recipe step 5 (e03(nowMs, fuelOn()))
- Reviewer evidence: In my private snapshot of the in-progress firmware:
- fuelOn() = pumpUs > SAFE || pumpTargetUs > SAFE || valve1Cmd || valve2Cmd.
- escCalBegin() sets pumpUs = ESC_MAX_US, so fuelOn() is true during calibration.
With the EGT invalid (thermocouple unplugged on the bench), the recipe's every-loop e03(nowMs, fuelOn()) fires 1 s into the calibration. tripEngine(3) then runs emergencyStop with a latched trip, and the calibration is aborted.
- Failure scenario: On the bench, the owner runs ESC calibration without the thermocouple connected. The calibration aborts with ERR:E03 every time.
- Reviewer suggested fix: Decide explicitly whether fuel can flow during calibration. If the ESC is powered, the pump runs at full throttle, so E03 is correct and should be documented. If valves are closed by design, gate E03 on a "fuel can flow" predicate. Either way, state the choice in the recipe.

## mod-egt-8  [UNVERIFIED, reviewer severity low, confidence high]  Recipe order: the E02 trip report shows the previous pass's EGT
- File/lines: SCR/fix/notes/P2.md recipe step 5 (tripEngine(2) before the egt.* refresh)
- Reviewer evidence: In step 5, tripEngine(2) runs inside the read block, before egt.ok, egt.c and the other egt.* values are assigned.
In the in-progress firmware, tripEngine() (around line 1679) calls emergencyStop() and sendWebStatus(), which read egt.*.
Result: the event and WEB_DATA lines show the previous pass's EGT (for example "ERR" right after a restart), while ERR:E02 carries the hot value.
The purge decision stays correct: an E02 needs the previous sample to be hot too, so the old egt.c is above 80 or egt.ok is false.
- Failure scenario: After an E02 shutdown, the post-flight log shows EGT=ERR or a cooler value next to ERR:E02 with PEGT 760. That misleads the diagnosis.
- Reviewer suggested fix: Assign egt.* in the read block before handling EV_E02, and keep the per-loop refresh.

## mod-egt-9  [UNVERIFIED, reviewer severity low, confidence low]  Unused empty IRAM_ATTR fallback could strip IRAM placement from other ISRs
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h 31-33
- Reviewer evidence: EgtGuard.h defines an empty IRAM_ATTR when none exists and never uses it. If the header is included before Arduino.h or esp_attr.h in some translation unit, RpmV2.h's onEdge ISR would silently lose IRAM placement. This cannot happen from the .ino, because Arduino.h comes first.
- Failure scenario: A future .cpp that includes EgtGuard.h first moves the RPM ISR into flash. It can then crash on a cache miss during a flash write, such as an SD or OTA write.
- Reviewer suggested fix: Remove the fallback, or wrap it in #ifndef ARDUINO for host builds only.
