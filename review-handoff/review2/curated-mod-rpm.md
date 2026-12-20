# Curated findings for the RPM module (RpmV2.h + tests/host/rpm) - VERIFIED by an independent verifier. Handle EVERY item.
Full reports with all experiments: fix/review2/mod-rpm.md (reviewer) and fix/review2/mod-rpm.verify.md (verifier; experiments
v1-v13, fx.cpp and mutants under fix/review2/work/mod-rpm-verify/, reviewer experiments under fix/review2/work/mod-rpm/).
READ BOTH REPORTS COMPLETELY before changing anything; reuse their experiment programs as the starting point of your tests.
Where reviewer and verifier disagree, the verifier wins; where the LEAD POLICY below speaks, it wins over both.

## LEAD POLICY (binding) - how ambiguous signals must be handled
Context: owner hardware is a hand-soldered analog front end with little hysteresis (comparator chatter is likely), ppr = 1 today,
a steady 2.5-3.3 kHz tone is present in 15 of 71 recorded sessions. Principle: the DISPLAYED value must be honest (never VALID
when the pulse train is ambiguous), the OVER-SPEED protection must be conservative (act on the highest speed the edges can
support), and a phantom signal must not unlock anything. A false fuel cut is acceptable; a missed over-speed is not; but the
engine must remain startable and runnable on a clean signal and on the common "chatter at one crossing" signal up to the point
where the conservative candidate reaches the limit.
P1. TWO CANDIDATES FROM THE SAME EDGES. Every evaluation must know two pulse trains built from the same recorded edges:
    (a) the train at the CONFIGURED (clamped) floor and (b) the train at the RELATIVE floor (today period/5). They agree on a
    clean signal -> VALID as today. When they differ, classify the pulses that only (a) contains:
    - CHATTER signature: the extra runs hug an accepted run (within about 15-20 % of the period of one of its edges; never near
      mid-period). Measurement = train (b); state VALID; noiseClass at least WARN; E06/E07/qualification use that value.
    - SECOND-PULSE signature (extra pulses near mid-period, about 30-70 %, consistently) or ANYTHING UNCLEAR -> AMBIGUOUS:
      do NOT report VALID. Keep the public state inside the existing enum for telemetry (report LOST_NOISY, so SIG=LOST and
      RPM=0), expose a separate flag/accessor (e.g. ambiguous()) and make the noise text "AMBIG". An ambiguous train does not
      satisfy the A5 rotation test, does not qualify the engine for E07 and does not suppress W07.
    Prove by experiment (5,000..250,000 RPM, ppr 1 and 2, jitter, random loop timing) that (1) an asymmetric ppr-2 train with
    pulse B at 40-60 % of the period is NEVER classified as chatter whatever the width of B (down to the configured floor),
    (2) 1-3 bounce runs within 10 % of the period of either edge of a real pulse are not classified AMBIG, (3) a ppr-1 signal
    with a 2-theta hump is AMBIG. If the discriminator cannot be made robust, fall back to "every difference = AMBIGUOUS" and say
    so in your result (consequence to document: with comparator chatter there is then no RPM reading and E06 acts at about half
    the limit).
    RECOMMENDED ARCHITECTURE (decide by experiment; you may keep another one if you can show it is equivalent or better): the
    ISR debounces at the configured floor ONLY and records the accepted EDGES (timestamp + level) in the ring (size it so that
    the evaluation windows are still covered at the highest legal pulse rate with 2x chatter); the relative floor is applied on
    the loop side by re-running the same run-length debouncer over the recorded edges. Both candidates then come from identical
    data, and the feedback path "ISR floor depends on the measured period", which produced mod-rpm-1 and mod-rpm-2, disappears.
    The ISR must stay integer-only, loop-free and at most as expensive as today (state its worst-case cost).
P2. OVER-SPEED ON THE HIGHER CANDIDATE: with fuel on, E06 (window path: 2 consecutive evaluations; fast path as today) is
    evaluated on the HIGHER self-consistent candidate whenever the train is AMBIGUOUS, or the state is not VALID but the
    configured-floor train is self-consistent. With a clean VALID signal, or with the chatter signature, nothing changes (E06 on
    the measured value). The trip report keeps its format (RPM = the candidate that tripped). Known and accepted consequence:
    an AMBIGUOUS train trips E06 when the TRUE speed reaches about half the limit (state it in the header comment and in your
    notes for the documentation; the hardware fix is a clean single pulse per revolution).
P3. DUTY / "pulses vanish while edges continue" (mod-rpm-2): raising the relative floor must never make the measurement
    disappear or alternate VALID/STALE: when the relative-floor train collapses towards zero pulses while edges continue, the
    configured-floor train is the measurement for that episode. A STALE or LOST that is caused by rejected pulses while edges
    continue must not reset the over-speed window counter or the qualification run. On a QUALIFIED engine with fuel on whose last
    VALID was >= 0.85 x limit, losing the valid measurement while edges continue (edge rate not collapsing) must trip E07 after
    2 consecutive non-VALID evaluations (no later than about 400 ms after the last VALID; never on a single missed evaluation)
    instead of after 1500 ms. It is reported as E07 (RPM lost), not as E06: the reason must stay truthful. When the edges stop
    as well (cable break), the normal 1500 ms rule applies.
P4. PHANTOM / TONE (mod-rpm-3): every VALID episode carries a "trusted" attribute. Trusted = the episode was acquired at low speed
    (choose and justify a ceiling, e.g. below 25,000 RPM) or continues a trusted episode within the re-lock rules of P5, and its
    evolution is physically plausible (bounded dRPM/dt - choose from the engine class: 150,000 RPM turbine, be generous). Rest
    check: with fuel off AND starter off (new input to update(): a driveOn/starterOn flag from the firmware) a real rotor decays;
    a VALID that shows no decay for about 2 s under those conditions becomes untrusted. An UNTRUSTED VALID: still displayed
    (state VALID, so SIG=OK) but noiseClass must not say CLEAN (use "UNTRUSTED"), it does NOT satisfy the A5 rotation test
    (expose rotationProven() or similar for the integrator), does NOT qualify the engine for E07, does NOT suppress W07. E06 still
    counts EVERY VALID (trusted or not) with fuel on. Provide a rate-limited warning event for the integrator (at most once per
    30 s with fuel off, once per 5 s with fuel on) - text token RPM_UNTRUSTED. Document the accepted hazards: after a reboot at
    speed the re-acquired value is untrusted for that run (E07 unarmed, W07 shown, A5 needs the starter); a tone below the trust
    ceiling stays trusted.
P5. PULSE LOSS (mod-rpm-5): allow a re-lock from STALE/LOST within 1-2 s of the last VALID, anchored on the last period (window
    median within +-15 % of it, >= 80 % of the intervals explained as k = 1..4, >= 50 % singles). It must never accept a 0.5x
    train (every 2nd pulse missing is a single-period train at half speed: with fuel on that must NOT silently become VALID at half
    speed - treat as ambiguous per P1/P2), a tone, a harmonic or sparse noise.
P6. INTERRUPT STORM (verifier M3): add a loop-side edge-rate guard through two hook macros the integrator defines
    (RPMV2_IRQ_DISABLE()/RPMV2_IRQ_ENABLE(), no-ops by default): above 60,000 edges/s (measured per evaluation window) mask the
    interrupt until the next window and report LOST_NOISY. Must never engage on a clean signal up to 250,000 RPM at ppr 2.
P7. ppr guidance (verifier M2): state in the header comment and in your notes: ppr 1 errs on over-read (false E06 = fail-safe),
    ppr 2 errs on under-read; choose ppr 2 only when a scope shows two near-equal pulses per revolution at several speeds.
P8. Tests (mod-rpm-4, verifier M1): encode THIS policy as FAIL-able tests (the fx S1-S6 scenarios, tones below and above the
    limit at rest and under a real signal, duty 10/22/90 % over-speed ramps, asymmetric ppr-2 ramps, random and periodic pulse
    loss, noisy loss of a qualified engine -> E07, wrap straddling of every timer, E06 with fuel off on both paths, fast-path
    arming at 0.86 x limit, interrupted qualification, the storm guard). Add a small mutation script under tests/host/rpm (not run
    by run.sh by default) and report which of the reviewers' surviving mutants are now killed. run.sh must stay < 120 s.
P9. The module must stay header-only, pure C++, ISR integer-only and loop-free, wrap-safe; keep the public API stable where you
    can and list EVERY API change (new inputs, accessors, hooks) at the end of your notes as an updated integration recipe that
    replaces the one in P1.md (also fix the three recipe contradictions of mod-rpm-6: CSV rpm/fRpm empty unless VALID or STALE;
    RPM_FILTER in CONFIG_DATA = the EFFECTIVE (clamped) value; newly latched module trips are logged once even when a trip is
    already latched, without re-running the trip side effects).
If, after experiments, a policy item turns out to be unachievable or to make a clean signal unusable, do not silently drop it:
implement the closest safe behaviour and report exactly what differs and why (deviations).


## mod-rpm-1  [CONFIRMED, severity high]  ppr 2 with unequal pulse widths: self-made 0.5x VALID lock; over-speed never trips, no W07, engine qualified
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h 221-225 (floorFor), 239 (isrFloorUs_=floorUs_), 327-331 (tracking), 355, 358 (E06 window), 288-302 (fast path)
- Reviewer evidence: Confidence: high for the mechanism; medium for how often the field signal looks like this.

Experiment e9d.cpp:
- Setup: ppr 2, two pulses per rev 180 deg apart; pulse A is 50 % of the half period, pulse B is wB of it. Filter 20 us, limit 152k, fuel on. 60k for 2 s, then a 30k RPM/s ramp to 200k.
- wB 0.25 and 0.21: E06 at 5.09 s (true 152.7k), correct.
- wB <= 0.19 (B = 95 us at 60k): t=0.2 VALID 60000, floor 100; from t=0.3 VALID 30000, floor 200, for 599 of 599 rows. Quality 100, SIG OK, qualified, W07 0, E06 NONE although the true speed reaches 200k.

Trace:
- Acquisition with the configured floor gives the correct 60000.
- floorFor() then sets the ISR floor to period_/5 = 100 us, which is longer than pulse B (95 us), so every B pulse becomes a short run (:100-107).
- The intervals become full revs, the median is T, and explain() fits all of them as k=1, so the module reports 60e6/(T*2) = 30000 as VALID.
- period_ = T raises the floor to 200 us, while pulse A (250 us) still passes, so the lock sustains itself.
- The ramp then reads 100k at a true 200k. The window path never sees rpm_ > limit, and the fast path is never armed (rpm_ < 0.85 x limit).

Related results:
- e9_harm.cpp (analog sin 2th + a1 sin th + offset, comparator): 0.5x on 599/599 rows for 6 of the tested (a1, offset) mixes, E06 NONE in all.
- e7_reacq.cpp: with unequal widths, E06 NONE in 9/9 cases even when the over-speed is already present at re-acquisition. One correct VALID evaluation is followed by the raised floor.
- e8t.cpp (ppr 1, one synchronous extra pulse per rev at 0.525 T): VALID 2x alternating with LOST, so every VALID reading is wrong.

This is not among the author's DEVIATIONS or OPEN items. It is inherited from the reference design (relMinWidth 0.20). No PASS/FAIL test uses unequal widths.
- Failure scenario: A KMZ10A AMR sensor responds at 2 theta, so ppr 2 is configured, but the magnet or rotor asymmetry adds a 1 theta component and makes alternate pulses narrower than 20 % of the half period. At idle the module reports half the true speed as VALID, quality 100, SIG OK. The engine is qualified and no warning is shown. On a run-away or a mis-set pump the true speed passes the limit (for example 152k) while the ECU reads about 76k-100k, so E06 never fires and fuel stays on until mechanical failure.
- Reviewer suggested fix: - Do not let the dynamic floor exceed the run widths that formed the acquired train: track the shortest active and inactive runs per window in the ISR and use min(period_/5, 0.7 x minRun). Alternatively, drop the relative floor and rely on the clamped configured floor.
- Reject a VALID result that differs from the previous VALID by about 2x or 0.5x, or by more than the turbine's maximum dRPM/dt, without first passing through re-acquisition at the configured floor.
- With fuel on and the last VALID >= 0.85 x limit, treat a sudden halving or 'pulses vanish while edges continue' (shortRuns about equal to pulses) as a possible over-speed (E06).
- Add e9d and e8t as FAIL-able host tests.
- VERIFIER reasoning: I reproduced this with my own harness (v1.cpp): ppr 2, pulse A 25 % of the revolution, pulse B a fraction wB of the half period, 60k then a ramp to 200k, limit 152k, fuel on.
- wB <= 0.20 (filter 20 or 40, both edge settings): VALID 80/80 with 60-79 rows at exactly 0.5x, E06 NONE, qualified, W07 0. RNOISE is CLEAN because shortRuns (1000/s) equals pulses (1000/s).
- The trace matches the code: floorFor() at :221-225 is pushed at :239, the ISR classes B runs as short (:100-107), tracking (:328-331) explains the full-revolution intervals as k=1, and period_=T raises the floor to 0.2T, which A still passes.
- New evidence (v1b.cpp, A=0.165T, B=0.072T): no stable lock but a cycle of correct VALID, 0.5x VALID and STALE. The module reports correct VALID values above the limit (152,964 and 161,943) with fuel on and still never trips E06: the 0.5x evaluation resets osWin_, and the fast path gets one check before the raised floor halves the train.
- Field plausibility (v13.cpp): an analog 1-theta + 2-theta mix with a2 0.30-0.60 at ppr 2 reads 0.5x on 89-90 of 90 rows with E06 NONE. At a2 0.52-0.60 the comparator really produces two pulses per revolution, so ppr 2 is a defensible owner choice. logs.md:115 shows a 2:1 ambiguity in the field data.
- VERIFIER fix guidance: Do NOT simply drop or cap the relative floor. fx.cpp shows that removing it (V_D3) fixes this case but makes ppr-1 chatter on the falling crossing, narrow 2nd-harmonic pulses and narrow synchronous extra pulses a permanent 2x VALID (38/38 or 28/28 rows wrong), and the author's suite stays green.

Capping the floor at 0.7 x min run has the same effect, because the chatter segment is the minimum run. Rejecting a 0.5x jump locks in the wrong 2x value in the chatter case, where the first (acquisition) value is the wrong one.

Recommended: treat a floor-induced pulse-rate change while edges/s stay constant as an explicit event.
- Rate drops to about 1/2: ambiguous. Do not report VALID (no A5, no qualification). With fuel on, evaluate E06 on the HIGHER candidate (a parallel configured-floor estimate). Report a distinct SIG/RNOISE value.
- Rate drops to about 0: revert the floor (the duty case).

Document now: with a mixed AMR signal, ppr 1 errs on over-read (false E06) and ppr 2 on under-read. Choose ppr 2 only when a scope shows two near-equal pulses per revolution at several speeds.

Tests that must FAIL today and pass after the fix: v1, v1b, v13 (ppr 2 never under-reads). The fix must also not create a silent 2x in fx S4-S6, and must keep R09, V2, A15 and the K cases.

## mod-rpm-2  [PARTIAL, severity medium]  Duty outside ~20..80 % (or a narrow run below the floor near the limit) causes VALID/STALE oscillation that disables the E06 window path and E07, so the over-speed is missed or cut 1-1.8 s late
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h 100-107 (short run), 223 (period_/5), 332-337 (acquisition), 343-350 (STALE), 358 (E06 window needs 2 VALID evaluations), 361-365 (qualification needs 2 s continuous VALID); P1.md:136 (OPEN 4)
- Reviewer evidence: Confidence: high for the module; medium for how likely such a duty is in the field.

e1_duty.cpp (exact square wave, CHANGE-ISR model):
- 42k or 150k at duty 5..18 % or 82..95 %: VALID 100/200 and STALE 100/200 evaluations, alternating every 100 ms, never qualified.
- Ramp 100k to 200k at 25k RPM/s, limit 152k, filter 40, fuel on:
  - duty 10 %: E06 NONE, E07 none, qual N;
  - duty 90 %: same;
  - duty 22-25 %: E06 30 ms after the crossing (correct).
- e1w.cpp at 10 %/90 % for 8 s: E06 NONE, E07 none, only W07 once per 5 s.
- Requested filter 250 (clamped to 97 us at limit 160k):
  - duty 22 %: E06 NONE, E07 at 4.40 s (crossing 3.40 s);
  - duty 25 %: E06 NONE, E07 at 5.20 s;
  - duty >= 27 %: E06 about 40 ms after the crossing.

Trace:
- While VALID the floor is period_/5, so a run shorter than 20 % of the period is 'short' and no pulse qualifies.
- With no qualifying pulses the next evaluation goes STALE, the floor returns to minUs_, the module re-acquires and goes VALID, and the cycle repeats.
- The window path needs 2 consecutive VALID evaluations and qualification needs 2 s of continuous VALID, so both are structurally impossible. Only the 30 ms fast-path window after each VALID evaluation remains.
- That last path disappears once the narrow run is also below the absolute floor: 0.1 x 395 us < 40 us at 152k. The clamp rule assumes a 30 % run at 1.15 x limit, so 22-25 % duty fails with the clamped filter.

P1 OPEN 4 says 'duty >= ~25 %'. That is one-sided (the 90 % case is not mentioned), it is insufficient with the clamped filter, and it does not say that over-speed protection is lost. hw-rpm-2 says the high time shrinks with frequency when VTH is offset, so the duty drifts toward the bad region exactly at high RPM.
- Failure scenario: The comparator threshold is offset, so the pulse duty falls from about 30 % at idle to below 20 % near 150k (or rises above 80 % with the other polarity). On a run-away, the ECU shows SIG alternating OK/STALE and one W07 every 5 s, but neither E06 nor E07 ever trips, and fuel stays on through the over-speed. With the filter set high (clamped to 97 us) and 22-25 % duty, fuel is cut by E07 only 1.0-1.8 s after the limit, 25-45k RPM over it at 25k RPM/s.
- Reviewer suggested fix: - Same root-cause fix as mod-rpm-1: base the relative floor on the observed minimum active and inactive runs, never on a fixed 20 % of the period, or remove it.
- Count a VALID/STALE alternation (more than N state changes per second with fuel on) as loss for E07. Keep qualification across one-evaluation STALE gaps.
- Let the E06 window path accept VALID-STALE-VALID sequences: STALE caused by 'pulses rejected as short while edges continue' must not reset osWin_.
- Restate OPEN 4 as '20..80 % at every speed, including the clamped filter' and add duty 10 %/22 %/90 % over-speed ramps as FAIL-able tests.
- VERIFIER reasoning: Confirmed (v2.cpp):
- Steady 42k/150k at duty 5-19 % or 81-95 % gives VALID 15 / STALE 15 of 30 and never qualifies; 21-79 % gives 30/30 VALID.
- An exact square wave at duty 10 % / 90 % with filter 40 ramped to 200k gives E06 NONE and no E07.
- With the clamped 97 us filter, duty 22 % / 25 % gives E06 NONE and E07 +1000 / +1800 ms after the crossing.

Refuted or overstated:
- Duty 10-18 % with the narrow run still above the configured floor at the crossing: E06 still trips through the fast path at +30..+197 ms. Each VALID evaluation arms three fast checks that use intervals stamped before the floor push.
- The reviewer's failure scenario (duty about 30 % at idle drifting below 20 % near 150k, 'neither E06 nor E07 ever trips') is wrong about E07 (v2c.cpp). The engine qualifies at idle and qualified_ stays latched while fuel is on.
  - E06 trips for duty 0.18-0.12 at the limit at 25k RPM/s.
  - E06 is missed only for duty <= 0.10 (filter 40), or 0.12 at 60k RPM/s. Then E07 trips 1.2-2.0 s after the crossing, at a true 182-220k.
- The hw-rpm-2 model (v2b.cpp, high time 0.425T - delta) gives the same picture.
- 'Neither trips' needs duty < 20 % already at idle; the field data show 42.5-44 % duty at low speed.

What is attributable to the floor itself: fx S2 (duty 30 % -> 12 % at 152k, 60k RPM/s) gives E06 NONE with the floor and E06 YES without it. The real but narrower hazard is that E06 becomes an E07 that is 1-2 s late (20-45 % over the limit).
- VERIFIER fix guidance: Apply the floor handling from mod-rpm-1: when raising the floor makes the pulse rate collapse to about 0 while edges continue, revert to the configured floor for the episode. That removes the alternation without creating 2x locks.

In addition:
- A STALE caused by 'pulses rejected while edges continue' must not reset osWin_ or qualRun_.
- With fuel on and last VALID >= 0.85 x limit, 'pulses vanish while edges continue' should trip E06 (or E07 at once) instead of waiting 1.5 s.
- Restate OPEN 4 as 'both runs >= 20 % of the period at every speed, and above the clamped floor at 1.15 x limit'.

Hazards: an EMI or sensor dropout near full power becomes a fuel cut. That is fail-safe per SPEC 0.10, but the trip reason must be explicit.

Test that chatter at high RPM below the limit does not trip, and that the duty 10 % / 22 % / 90 % ramps and the v2c drift profiles trip E06 within 2 evaluations.

## mod-rpm-3  [CONFIRMED, severity high]  Steady 2.5-3.3 kHz tone: phantom VALID below the limit at ppr 1 (default 160k) and at ppr 2 satisfies A5 'rotation' at rest, suppresses W07 and arms E07; a dominant tone hides a real over-speed; OPEN 1 'ppr 1 is fail-safe' is wrong
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h 332-337 (acquisition accepts any periodic train), 361-365 (qualification), 372-374 (W07 suppressed while VALID); P1.md:129-131 (OPEN 1), P1.md:225 (A5 rotation rule)
- Reviewer evidence: e2_tone.cpp (rotor at rest, 50 % square tone with 0.2 % jitter, fuel on from 1 s, 8 s):
- ppr 1, limit 160k (firmware default):
  - 2500 Hz reads VALID 150.0k, 2580 Hz 154.8k, 2650 Hz 159.0k, with SIG OK and quality 100 (RNOISE CLEAN).
  - The A5 rotation rule (VALID && rpm > 1000) is true in 55/55 samples.
  - With fuel on: no E06, E07 qualification at 3.00 s, W07 0.
- ppr 1, limit 160k, tones of 2700/2980/3300 Hz (162k/179k/198k): E06 20 ms after fuel on.
- ppr 1, limit 152k: every tone >= 2.53 kHz gives E06 at the pump prime, so the engine cannot be started.
- ppr 2: every tone reads VALID 75-99k, rotation true, qualified, W07 0, never E06.

The field clusters ECU252 (154.8-157.8k) and ECU257 (159.0-160.9k) fall exactly below the default limit, so OPEN 1's 'ppr 1 -> E06 trip = fail-safe' is false.

e3_tone_run.cpp (tone plus real shaft sine, author's analog model), over-speed ramp 100k to 200k, limit 160k:
- tone amplitude 0.3: trip at a true 163.0k;
- amplitude 1.0: trip at 171.8k;
- amplitude 1.5: E06 NONE up to 200k, with 109 VALID rows at about 150k.

The recipe's A5 rule implements SPEC A5 literally, so following it turns the tone into an interlock bypass.
- Failure scenario: Operator view (ppr 1, default limit 160k, tone at about 2.6 kHz):
- With the rotor at rest the dashboard shows RPM about 155k, SIG OK, RNOISE CLEAN. The A5 'NO_ROTATION' refusal never fires, so ignition plus pump into a stationary engine is accepted.
- During a real run the phantom keeps the engine 'qualified' and suppresses W07 ('RPM unverified'). If the real signal is weak, E07 never fires because the tone stays VALID.
- If the tone dominates the comparator, the reading sits at about 150k while the true speed runs past the limit, so E06 is hidden.

At limit 152k or with a tone above the limit, every fuel-on trips E06 during the prime: the engine cannot be started, and the reason is not obvious.
- Reviewer suggested fix: 1. Keep E06 counting every VALID value with fuel on (fail-safe).
2. Add a 'trusted' attribute to each VALID episode: trusted if it was acquired below a trust ceiling (for example 60k at the configured ppr; every observed tone is >= 75k at ppr 2 and >= 150k at ppr 1, and a real spool-up passes idle at 42k), or re-acquired within about 3 s of a trusted episode at a value reachable at the turbine's maximum dRPM/dt.
3. An untrusted VALID:
   - does not satisfy A5 rotation, so the rule becomes startUs > ESC_SAFE_US || (VALID && trusted && rpm > 1000);
   - does not count for E07 qualification;
   - does not suppress W07;
   - is reported as RNOISE=TONE, never CLEAN.
4. At rest (fuel off, starter off), an untrusted VALID above the ceiling for >= 1 s sends EV:W08|RPM_TONE|RPM=n (rate-limited), with a dashboard notice that fuel-on will trip E06 when the tone is above the limit.
5. A dominant tone while running cannot be separated by timing. It needs hardware fixes M0-M3. Optionally, flag a VALID value that stays constant within +-1 % for 5 s while the pump command changes by more than 10 %.
6. Correct OPEN 1 and the recipe's A5 rule.
- VERIFIER reasoning: My v3.cpp (rotor at rest, square tone with 0.2 % jitter, duty 0.5 and 0.3, fuel on from 4 s):
- ppr 1, limit 160k, tones 2500 / 2580 / 2650 Hz: SIG OK, 149,992 / 154,839 / 158,975 RPM, RNOISE CLEAN, A5 rotation true in 59/59 samples. With fuel on: no E06, qualified, W07 0.
- 2700 Hz and above at limit 160k, and 2580 Hz and above at limit 152k: E06 20 ms after fuel on.
- ppr 2: every tone reads VALID 75-99k, rotation true, qualified, never E06.

v3b.cpp (analog shaft plus a 2500 Hz tone, ramp to 200k, limit 160k):
- tone amplitude 0.3 / 0.6 / 1.0: trip at a true 162k / 165k / 171k;
- tone amplitude >= 1.5: E06 NONE, with 11-56 VALID rows at the tone value.

So OPEN 1 ('ppr 1 is fail-safe') is false, and the recipe's A5 rule (P1.md:225) is bypassed at rest.

Nuance: logs.md:115 says the rest oscillation is suppressed by a strong real signal. The at-rest consequences are therefore the likely ones; masking a running over-speed is less likely. High stands because a safety interlock is defeated and an all-green phantom appears in about 21 % of recorded sessions.
- VERIFIER fix guidance: Keep E06 counting every VALID with fuel on. Add a 'trusted' attribute to each VALID episode, as the reviewer proposes.

Also add a physical rest check: with fuel and starter off a turbine cannot hold speed. A VALID that does not decay within about 2 s and was not preceded by a low-RPM phase is a phantom.

An untrusted VALID:
- does not satisfy A5;
- does not qualify for E07;
- does not suppress W07;
- is never reported as CLEAN.
Add a rate-limited at-rest warning, and correct OPEN 1 and the recipe's A5 rule.

Hazards to document and test:
- After a brown-out reboot at speed (BOD now enabled), the re-acquired value is untrusted. E07 stays unarmed for that run (W07 only), and A5 refuses a hot relight without the starter.
- A tone below the trust ceiling (< 1 kHz at ppr 1) remains trusted.
- A real coast-down relight must stay trusted.

A dominant tone during a run needs the hardware fixes M0-M3.

## mod-rpm-4  [CONFIRMED, severity medium]  Unit tests miss safety-relevant mutations (12 harmful mutants survive) and have no FAIL-able case for the three high findings
- File/lines: tests/host/rpm/rpm_tests.cpp whole file (R01-R12, V1-V3, A01-A16, K01/K02 INFO)
- Reviewer evidence: Mutation run of 33 mutants (mut/make_mutants.py, run_mutants.sh, results.txt; 7.5 min). Each mutant was compiled against rpm_tests.cpp and concurrency_test.cpp.

Survived with all tests passing:
- F3: fast path without the fuelOn gate.
- W2: window path without the fuelOn gate (E06 with fuel off).
- F4: fast-path arming at 97 % of the limit instead of 85 %.
- G1: acquisition accepts 7 of 8 singles.
- G3: tracking accepts 60 % explained instead of 80 %.
- G4: no freshness check sinceLast <= 3m.
- Q2: qualification start never reset (not continuous).
- S2: STALE value not capped by 60e6/(age x ppr).
- T3, T4, T5: W07, loss and qualification ms timers written non-wrap-safe (now >= since + X).
- T6: ISR run-length compare not wrap-safe.
- X3: reset() keeps the trip latches (benign).

Weakly covered: D1-D3 (debouncer stamp position, inactive-run requirement, coalescing) fail only R09. F1, G2, G5, Q6, T2 and W1 are each caught by a single test.

My e11_wrap.cpp catches T3 (W07 every evaluation across the millis wrap) and T4 (E07 at 4.50 s instead of 6.00 s). The author's A04a crosses both wraps, but no ms timer straddles them.

No PASS/FAIL test uses unequal widths at ppr 2, duty < 20 % or > 80 %, or a tone below the limit. K02 is INFO only and uses a 2.7 kHz tone, which is above the limit.
- Failure scenario: A later edit can remove the fuelOn gate from E06 (false trips during a dry start or a pump-off spin), raise the fast-path arming threshold (later over-speed trips), break the millis-wrap timers (false E07 1.5 s early, or W07 spam after 49.7 days of uptime), or relax tracking. The suite stays green. The over-speed-hiding failures mod-rpm-1/-2/-3 are also invisible to it.
- Reviewer suggested fix: Add FAIL-able tests for:
- an over-speed signal with fuel off (no trip) and with fuel on, on both paths separately;
- a step to 0.86 x limit and then above it (fast path armed);
- 7-good-plus-1-bad acquisition windows;
- tracking with 70 % explained intervals;
- a sudden stop while tracking (VALID to STALE within 3 periods);
- an interrupted qualification run;
- the STALE cap;
- W07, E07 and qualification timers straddling the millis wrap, and an ISR run straddling the micros wrap;
- unequal widths at ppr 2, duty 10 %/22 %/90 % over-speed ramps, and a tone below the limit.

Keep the mutation script in tests/host/rpm so the suite can be re-checked.
- VERIFIER reasoning: I regenerated the reviewer's 12 claimed survivors (F3, W2, F4, G1, G3, G4, Q2, S2, T3, T4, T5, T6) and ran them against the author's rpm_tests.cpp and concurrency_test.cpp. All pass with no failure.

My v8 wrap scenarios (clocks started just before the wrap) show that three of them change behaviour across the millis wrap:
- T3: W07 every evaluation for 1.9 s;
- T4: E07 at 4.50 s instead of 6.00 s;
- T5: qualified 0.1 s after the first VALID.

Nuances: T6 is practically benign (one misclassified glitch per 71.6 min). T3-T5 need 49.7 days of uptime. F3/W2 are the most relevant: E06 latched with fuel off makes the engine unstartable with a tone above the limit.

My own mutants add further survivors:
- V_Q1: E07 ignores LOST_NOISY. Harmful: v10 shows a qualified engine with a noisy sensor failure gets E07 at 5.7 s with the original and never with the mutant.
- V_D3 / V_D4: relative floor removed or set to period/10; no test fails.
- V_G4 (lower median), V_G3 (k up to 8), V_G2 (freshness 6m), V_S1 (STALE tracks).
- V_T2: the fuel3s timer is not wrap-safe.
So the suite also cannot detect a regression introduced by a fix for mod-rpm-1/2.
- VERIFIER fix guidance: Add FAIL-able tests for:
- E06 with fuel off (no trip) on both paths separately;
- fast-path arming at 0.86 x limit;
- 7-of-8 acquisition rejected;
- tracking at 70 % explained;
- sudden stop going VALID to STALE;
- an interrupted qualification;
- the STALE cap;
- millis-wrap straddling of the W07, E07, qualification and fuel3s timers;
- E07 on a noisy loss of a qualified engine;
- the floor scenarios fx S1-S6 (ppr 2 must never under-read, ppr 1 chatter must not become a silent 2x VALID);
- tones below the limit;
- duty 10 % / 22 % / 90 % over-speed ramps.

Decide the policy for the ambiguous cases first, so the tests encode the intended behaviour and not today's. Keep a mutation script in tests/host/rpm.

## mod-rpm-5  [CONFIRMED, severity medium]  Random pulse loss of 35 % or more on a qualified engine gives a false E07 fuel cut although every interval is explainable
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h 259-268 (upper median b[n/2]), 328-329 (freshness), 332-337 (strict re-acquisition from STALE), 343-350, 366-369 (E07)
- Reviewer evidence: e13_loss.cpp (fuel on, qualified at 2.1 s, random loss probability p from 4 s):
- 60k: p 0.30 gives VALID 399/549 and no E07; p 0.35 gives E07 at 8.50 s; p 0.40 at 7.20 s; p 0.50 at 5.70 s.
- 100k: p 0.30 gives no E07; p 0.35 gives E07 at 9.60 s; p 0.40 at 6.40 s.
- No wrong VALID value was reported in any run.

Trace:
- One evaluation that sees more than 3 periods since the last pulse moves the state to STALE (:343-350).
- From STALE only the strict acquisition is allowed: the newest 8 intervals must all be singles, which has probability (1-p)^8, about 3 % per evaluation at p = 0.35.
- The module therefore stays LOST for more than 1.5 s, and E07 fires (:366-369).

A deterministic 1-in-3 loss is LOST even while tracking, because median() returns the upper median (2T), so the T intervals are unexplained.
- Failure scenario: A weak or partly misaligned sensor (or the AMR signal near its amplitude limit) drops a third of the pulses at high RPM on a healthy running engine. After about 2-5 s the ECU raises E07 and cuts fuel in flight or on the bench. This is a false trip (fail-safe direction), but it happens at the most stressful point of a run.
- Reviewer suggested fix: - Allow tracking-style re-acquisition from a recent STALE: within STALE_HOLD, if >= 80 % of intervals are 1..4 multiples of the last period_ and the derived value is within +-15 % of lastValid, go back to VALID.
- Use the lower median, or a mode or minimum-cluster estimate, so that a majority of 2T intervals does not hide the true T.
- Emit W07 (degraded) before E07 when edges are still arriving and the intervals are explainable.
- VERIFIER reasoning: My v5.cpp (fuel on, qualified at 2.1 s, random per-pulse loss from 4 s, 3 seeds): no wrong VALID in any run.
- 42k: E07 in 1 of 3 seeds at p 0.20 and 0.25, 2 of 3 at p 0.30, 3 of 3 at p >= 0.35.
- 60k: no E07 up to p 0.30; E07 in every seed at p >= 0.35.
- 100k: E07 in 1 of 3 at p 0.25, 2 of 3 at p 0.30, all at p >= 0.35.
So the threshold is even lower than the reviewer's 35 % at some speeds.

v11: a deterministic loss of every 3rd pulse after lock goes LOST at once (the upper median is 2T) and gives E07 after 1.7 s.

The mechanism is confirmed in the code: one evaluation with sinceLast > 3m forces STALE, and the strict 8-singles acquisition from STALE/LOST (:332-337) succeeds with probability (1-p)^8 per evaluation.

The lower median (V_G4) fixes the deterministic 1-in-3 case but not random loss: E07 still trips at p = 0.35. This is a false fuel cut in the fail-safe direction, but it happens on a running engine.
- VERIFIER fix guidance: Allow a re-lock from STALE/LOST within about 1-2 s of the last VALID, anchored on the last period_: window median within +-15 % of period_, >= 80 % of intervals explained as k = 1..4, and >= 50 % singles.

Hazards:
- It must never re-accept a 0.5x train: every 2nd pulse missing reads exactly half and is a single-period train.
- It must not re-lock onto a tone, a harmonic or sparse noise.

Test with v5/e13, v11, A15, V2 and K02. Optionally emit W07 ('degraded') before E07 while edges arrive and intervals are explainable. The lower median alone is not sufficient.

## mod-rpm-6  [CONFIRMED, severity low]  Integration recipe contradicts the contract: CSV rpm/fRpm not empty when not VALID/STALE, RPM_FILTER meaning undecided, concurrent E06/E07 never logged
- File/lines: SCR/fix/notes/P1.md 217, 219 (!tripCode gate), 224 (SD CSV same three values), 237-238 (CONFIG_DATA RPM_FILTER undecided)
- Reviewer evidence: 1. P1.md:224 says 'SD CSV columns rpm,fRpm,rRpm = the same three values', so rpm()=0 and rpmSmoothed()=0 in LOST/NONE are written as 0. SPEC 1.4 requires rpm/fRpm to be empty when not VALID/STALE.
2. P1.md:237-238 says 'RPM_FILTER=requestedMinPulseUs() (or minPulseUs() if the dashboard should show the effective value - document which)'. SPEC 1.3 defines a single RPM_FILTER key, and with the clamp (limit 160k: request 250, effective 97 us) the two choices differ.
3. P1.md:217/219 trip only 'if (rpmV2.overspeedTrip() && !tripCode)'. When another trip has already latched, the E06/E07 line is never printed or logged, although SPEC 1.3 says each trip is logged. The outputs are already off, so there is no safety impact.
- Failure scenario: - A post-trip SD log shows 0 RPM where the signal was actually unmeasured, which misleads the E07 or over-speed investigation.
- The dashboard shows a filter of 250 us while 97 us is in force (or the reverse) after the clamp.
- An over-speed that coincides with an EGT trip leaves no E06 record.
- Reviewer suggested fix: - Write empty rpm/fRpm fields unless state is VALID or STALE.
- Decide RPM_FILTER in the SPEC: the effective value, plus a clamped flag or a separate requested value.
- Edge-detect the module latches and log every newly latched E06/E07 once, even when tripCode is already set; tripEngine stays first-wins.
- VERIFIER reasoning: All three items are verbatim in P1.md:
- :224 says 'SD CSV columns rpm,fRpm,rRpm = the same three values', so LOST/NONE writes 0 although SPEC 1.4 requires empty fields;
- :237-238 leaves RPM_FILTER as requested or effective ('document which');
- :217/:219 gate on '&& !tripCode', so a concurrent module trip is never printed or logged, and the ack at :222 then calls clearTrips(), which erases it.
None of them affects the outputs.
- VERIFIER fix guidance: - Write empty rpm/fRpm fields unless the state is VALID or STALE.
- Define RPM_FILTER in SPEC 1.3 as the effective value, plus a clamped flag (or a separate requested key).
- Edge-detect the module latches and log each newly latched E06/E07 once, even when tripCode is already set. tripEngine stays first-wins and must not be re-run (that would re-trigger emergencyStop side effects).

## mod-rpm-M1  [found by the verifier, severity medium]  More mutants survive: E07 ignoring LOST_NOISY, and removal of the dynamic ISR floor, so a fix for mod-rpm-1/2 could add a silent 2x over-read and still pass CI
- File/lines: tests/host/rpm/rpm_tests.cpp whole file (E07 tests A06a-g; no floor/chatter scenario with PASS/FAIL)
- Evidence: My mutation run (mut/results.txt in work/mod-rpm-verify) compiled each mutant against rpm_tests.cpp and concurrency_test.cpp. Mutants that pass all tests:
- V_Q1: E07 only on NO_SIGNAL, LOST_NOISY ignored;
- V_D3: floorFor() never raises the floor;
- V_D4: floor period/10;
- V_G4: lower median;
- V_T2: fuel3s timer not wrap-safe.

Why V_Q1 matters (v10.cpp): a qualified engine whose sensor turns into 500-20,000 random edges/s gives E07 at 5.7-5.8 s with the original and never with V_Q1.

Why V_D3 matters (fx.cpp): it makes several ppr-1 cases a permanent 2x VALID (SIG OK), where the original corrects them after one evaluation:
- chatter on the falling crossing at 5k and 42k: 38/38 rows wrong;
- a narrow 2nd-harmonic pulse (a2 0.55 at 42k): 28/28 wrong;
- one narrow synchronous extra pulse per revolution at 0.525 T: 28/28 wrong.
- Suggested fix: Add PASS/FAIL tests:
- a noisy loss of a qualified engine gives E07;
- fx S4-S6 (ppr-1 chatter, narrow harmonic and synchronous pulses must not become a silent 2x VALID);
- fx S1-S3 (ppr-2 asymmetric and duty extremes must not under-read or disable E06).
The floor can then only be changed knowingly.

## mod-rpm-M2  [found by the verifier, severity low]  ppr 1 with a 2-theta component >= ~0.64 locks at 2x VALID (false E06 at half the limit); the safe ppr choice for a mixed AMR signal is not documented
- File/lines: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h 221-225, 332-337 (acquisition accepts 2 equally spaced pulses per revolution)
- Evidence: v13.cpp: analog v = sin th + a2 sin 2th through a comparator, ramp 42k -> 200k, limit 152k, fuel on.
- ppr 1, a2 0.64 / 0.70 / 1.0 / 2.0: 55-90 of 90 rows at 2x VALID, E06 at a true 77k (false trip).
- ppr 2, same signals: correct, E06 at 153k.
- ppr 2, a2 0.30-0.60: 0.5x on 89-90 rows, E06 NONE (mod-rpm-1).
logs.md:115 documents a 2:1 ambiguity in the field data, and HW_DECISIONS asks the owner to measure the cycles per revolution. Neither P1 nor the docs say which way each ppr setting fails.
- Suggested fix: - Document that ppr 1 errs on the over-read side (fail-safe) and ppr 2 on the under-read side. Choose ppr 2 only when a scope shows two near-equal pulses per revolution at several speeds.
- In the module, treat a train whose pulse widths alternate strongly as ambiguous (see mod-rpm-1).
- Add v13 as a test.

## mod-rpm-M3  [found by the verifier, severity low]  CHANGE doubles the GPIO interrupt rate. In the recorded 80 kHz rest-oscillation bursts that is about 161k interrupts/s, estimated at 50-80 % of core 1 where loop() runs (PLAUSIBLE, not measured)
- File/lines: SCR/fix/notes/P1.md 211-215 (recipe step 2: attachInterrupt ... CHANGE, 'ALWAYS CHANGE')
- Evidence: Field load:
- review/logs.md:96/169 records up to 8,066 rising edges per 100 ms (80 kHz) at rest in ECU249/251/267-271, already with RISING interrupts.
- Recipe step 2 switches to CHANGE (both edges), so about 161k interrupts/s.

Dispatch path in my target ELF (RecipeCheck, core 3.3.11):
- _xt_lowint1 @0x400839b8;
- gpio_intr_service @0x40081380 and gpio_isr_loop @0x40081290 (IRAM);
- __onPinInterrupt @0x400efdf8 (FLASH);
- rpmIsr (about 40-70 executed instructions);
- esp_timer_get_time;
- xPortEnterCriticalTimeout and vPortExitCritical.
That is several hundred instructions plus APB register reads, estimated at 3-5 us per interrupt.

The ISR is allocated on core 1, the same core as the loop. Not measured on silicon.
- Suggested fix: - Measure the ISR cost on target (CCOUNT or a GPIO toggle).
- Add a loop-side edge-rate guard: above, for example, 60k edges/s, disable the GPIO interrupt for the rest of the 100 ms window and report LOST_NOISY.
- The threshold must stay well above the plausible maximum of 26.7k edges/s (400k RPM at ppr 2), so a real over-speed is never masked. Test that the guard never engages on a clean signal at 250k RPM, ppr 2.
