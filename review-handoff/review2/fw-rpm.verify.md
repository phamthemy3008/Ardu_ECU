# fw-rpm - independent verification of the reviewer's findings (final round)

Verifier work dir: SCR/fix/review2/work/fw-rpm-verify (VD below)
- VD/rpm: my own experiment programs v1..v9d.cpp. They use copies of the repository harness tests/host/rpm/{edges.h,sim.h}; the only change is that the RpmV2.h path is injected with -DRPMV2_PATH. The outputs are *.out next to them.
- VD/mut: mutant trees (mk.py, mk2.py, runm.sh) and the results res1.txt, res2.txt, res3.txt.

Repository state: the tree is clean (`git status` is empty) and RpmV2.h is unchanged since 16:45. The reviewer's core 3.3.11 ELF (20:26) is newer than both firmware sources, so it was reused.

`tests/host/rpm/run.sh` on the final tree: ALL RPM HOST TESTS PASSED (25.8 s).

## Verdicts

| id | verdict | severity (reviewer -> mine) |
|---|---|---|
| fw-rpm-1 | CONFIRMED, and understated (see MISS-1) | high -> high |
| fw-rpm-2 | CONFIRMED (mechanism and regression); the consequence differs for falling-edge chatter (E06, not E07) | medium -> low |
| fw-rpm-3 | CONFIRMED | low -> low |
| fw-rpm-4 | CONFIRMED (Y02, Y24, Y25 survive; Y25 and Y02 harm reproduced) | medium -> medium |
| fw-rpm-5 | CONFIRMED | low -> low |
| fw-rpm-6 | CONFIRMED, with a hard proof (A02 failed under load and produced a false "KILLED"); list incomplete | low -> low |

### fw-rpm-1 - CONFIRMED, high

**Code reading.** explain() :433-447 accepts a single period only within ±15 % of m, and fitAcq :451-461 needs all 8 intervals to be singles.
- Intervals that alternate s·T / (1-s)·T with s < 0.46 fail (0.45/0.55 = 0.82).
- cand stays 0 (:632-636), so `ambig = SH_AMBIG && cand > 0` is false (:637).
- The state becomes LOST_NOISY and e06v_ stays 0 (:691-697). The fast path is never armed (:709), and the engine is never VALID, so never qualified (:714-718).

**v1** (edges.h; A at 0 and B at s, both of width w; ramp 60k -> 220k; limit 152k; fuel on; loop jitter):
- **ppr 2, floor 20 or 40:**
  - s = 0.50: E06 at a true 152.7k.
  - s = 0.47 / 0.46: E06 at 156.6k.
  - s = 0.455 / 0.45 / 0.44 / 0.40 / 0.35: `VALID 0 AMBIG 0 NOISY 89 e06v>0 0 /89 E06 -1.00 E07 -1.00 W07 2`.
- **ppr 1:** the same picture for s = 0.455 to 0.40 (and 0.35 at floor 20).
- **ppr 2, s = 0.30, w = 0.22, floor 20:** the train is AMBIG on 89 of 89 rows, but E06 never trips. The only self-consistent candidate is the merged one-pulse-per-revolution train, which reads 0.5x (see MISS-1).

**v1b** (analog AMR model `b1 sin th + b2 sin(2 th + phi)` through the comparator; realistic start with the starter to 20k, fuel from 2 s, idle at 42k, ramp to 220k):
- ppr 2, b1 0.52, phi 60 / 90 / 120 (spacing 0.456 / 0.439 / 0.426) and b1 0.35, phi 120: NOISY on 119 of 119 rows, E06 never, E07 never, W07 twice.
- ppr 1, b1 = b2 = 1, phi 30 (spacing 0.446): NOISY until the short pulse falls below the floor at 168k, then VALID. E06 fires only at a true 169.5k, which is 0.93 s and +11.5 % past the limit.

**Tests.** P02a counts only CHATTER and VALID rows below 0.75x; P02c counts VALID and AMBIG rows. Neither checks E06 (policy_tests.cpp:139-146 and :186-195). Confirmed.

**Operator view.** The operator sees SIG=LOST, RPM=0, RNOISE=NOISY and an EV:W07 every 5 s. The W07 text on the dashboard ("đang cấp nhiên liệu > 3 s mà chưa có RPM hợp lệ", index.html:2535) does not say that over-speed protection is off.

**Severity: high.** The edges contain the rotation and the lead policy says a missed over-speed is not acceptable. A hand-mounted two-magnet or two-notch target that is about 10° off 180° produces exactly this class. MISS-1 shows the same root cause also gives an AMBIG state and a half-speed VALID.

**Fix guidance.**
1. Add a pair candidate on train (a) when the state is not VALID. Use it when the even and odd intervals alternate and at least 8 consecutive pair sums d[i]+d[i+1] are self-consistent within ±15 %: `v = 2·60e6 / (pairSum·ppr)`. That is the true speed at ppr 2 and 2x at ppr 1 (accepted item 1).
   - Use it for E06 (window path; the fast path on pair medians) and as the step reference refV_.
   - Report RNOISE=AMBIG and never VALID.
2. Hazards to test:
   - At ppr 1 this turns today's "NOISY, no E06" into "E06 at about half the limit" for every alternating train, including falling-edge chatter (fw-rpm-2). Those are additional false trips, accepted by item 1, but they must be documented.
   - Random noise or a tone mixed into the signal must not form a pair candidate. Require the alternation (even/odd medians differ) and the 8 consecutive consistent pairs.
   - Do not use the raw pulse rate (the reviewer's "last resort"). Noise pulses inflate it, so it would false-trip E06 on EMI with fuel on.
3. Regression set:
   - P01-P03, fx S1-S6, the tone tests and the duty tests stay green.
   - The v1, v5 and v7 families (ppr 1/2, spacing 0.30-0.455, narrow B, analog b1 0.35-1.2 × phi 0-150) must trip E06 at ≤ 1.05 × limit at ppr 2, or ≤ 0.55 × limit at ppr 1, and must never show VALID below 0.75 × truth.
   - Clean signals (duty 10-90 %, jitter) must not change.
4. Docs and dashboard: say that NOISY or AMBIG with fuel on can mean "no over-speed protection".

### fw-rpm-2 - CONFIRMED (mechanism and regression), severity lowered to low

**Mechanism (code reading).** A bounce that reaches classify() has both of its segments at or above the configured floor (onEdge :138), so its far end is at least 2 × floor from the edge. The hug window is 15 % of T (:555) and the ppr-1 near window is 12 % (:554, :561). At floor 40 these windows are unreachable above about 112k (rising edge) or above about 90k (mid-period falling edge at ppr 1).

**v2** (ppr 1, floor 40, limit 160k, qualified at 4.52 s, one bounce with active a = inactive g on EVERY revolution from 8.5 s, duty 0.4):

| bounce | speed | result |
|---|---|---|
| rising, a = 42 (16.8 % of T) | 120k | AMBIG 33 of 33, E07 at 10.04 s (1.5 s rule) |
| rising, a = 42 | 150k | AMBIG, fast E07 at 8.63 s |
| rising, a = 42 / 50 | 80k (11.2 / 13.3 %) | CHATTER, VALID 33 of 33 |
| falling, a = 42 | 100k (14 %) | **E06 at 8.56 s** (0.06 s after the bounce starts) and E07 |
| falling, a = 50 | 80k | E06 at 10.14 s |

- The reviewer's table lists E07 for the falling-edge cases. With duty 0.4 the extra pulse sits at 0.4·T + a, so train (a) is self-consistent at 2x. The result is a false **E06** as soon as the true speed exceeds limit/2; E07 follows only with other duties.
- Under accepted item 1 (an AMBIG ppr-1 two-pulse train trips at about half the limit), the falling-edge case is within policy. The rising-edge case is a genuine runnability loss.

**Why low, not medium.**
- Noise-driven comparator chatter lasts about noise/slope, which scales with 1/f. As a fraction of T it is constant, and its segments shrink below the 40 µs ISR floor as the speed rises.
- A chatter that is CHATTER-classified at idle therefore stays fine at speed. Chatter that is ≥ 16 % of T at 120k would already be AMBIG at idle and the engine would never have run normally.
- The failure needs a fixed-frequency interferer of at least ~25-50 % of the sensor amplitude (the reviewer's x5 needed 50-70 % ESC ripple). Common chatter stays runnable, the consequence is fail-safe, and the regression against the pre-F3A header is real.

**Fix guidance.**
- At ppr 1 only, use `near = max(12 %·T, 2·minUs_ + 10 µs)`, capped at about 20 % of T (not 25 %). Keep the 30-70 % mid-period exclusion and leave ppr 2 unchanged (Y25 harm, see fw-rpm-4).
- Hazards: P02c (the 2θ hump at ppr 1 must stay AMBIG) and P02d (a mid-period extra pulse on 1/3 of the revolutions stays AMBIG) can turn VALID. Re-run P01-P03 and fx S4-S6.
- Add the reviewer's FAIL-able bounce test, plus a falling-edge variant at duty 0.4.

### fw-rpm-3 - CONFIRMED, low

**v3** (ppr 1 and 2, floor 40, limit 160k, qualified, 100k, then a dropout D, then a steady r2):

| D | r2 | result |
|---|---|---|
| 0.15 or 0.30 s | 60k or 45k | never VALID again (AMBIG 72-73 of 72-73 rows to the end); fuel on: E07 at 9.74 / 9.84 s; fuel off: display stuck at LOST/AMBIG |
| 0.4 or 0.5 s | 60k or 45k | VALID only after +1.5 / +1.6 s; with fuel E07 at 9.84 s (one RELOCK_MS of AMBIG) |
| any | 35k (ratio 0.35) | VALID after +0.10 s |

- The mechanism matches :640-645 and :699-704.
- Physically the required speed drop is at least 37.5 % within 0.15-0.5 s, i.e. 75k-250k RPM/s at 100k. That is implausible for a turbine at power; at low speed after an aborted start it is possible.
- The outcome is fail-safe.

**Fix guidance.** Be careful: the chain exists to keep a persistent half-rate train (H7, every 2nd pulse lost) AMBIG with E06 on 2x.
- The reviewer's "end the chain when passing through STALE" makes a "dropout, then a return with every 2nd pulse missing at the same speed" read 0.5x VALID (untrusted, E06 on 0.5x), which is worse than today.
- Recommendation: document it and leave the code. If it is changed, extend the chain across a STALE gap only when the implied deceleration exceeds DRPM_MAX.
- Tests: H7; dropout 0.3 s followed by a half-rate return at the same speed (must stay AMBIG with E06 on 2x); dropout 0.3 s followed by a real 0.6x speed (VALID within RELOCK_MS + 0.2 s).

### fw-rpm-4 - CONFIRMED, medium

Mutants run against the repository suite in VD/mut (policy_tests and rpm_tests, 4 in parallel):

| mutant | result |
|---|---|
| Y02 | survives |
| Y25 | survives |
| Y24 | "killed" only by A02 (max update() 3547.7 µs under load). This is a false kill; see fw-rpm-6. |
| Y20 (my own: hug 20 %, within policy) | survives |
| MID (my own: mid-period exclusion 30-70 % -> 35-65 %) | survives (boundary not pinned) |
| N12 (my own: ppr-1 near window 12 % -> 20 %) | killed by P02c |
| PAIR0 (my own: no higher-candidate E06) | killed by P01a, P02c, P02d, P03a-c, P08a |
| V_Q1, V_D3, V_D4 (M1) | killed (P06b/c P07a; P01d P02b P02d P03a; P01d P02b P03a) |

**Y25 harm** (v4, ppr 2, A of width 0.2/0.3, narrow B at 76-84 % of the revolution, ramp 60k -> 200k, limit 152k):
- Original: AMBIG on 58-65 rows. E06 never trips here either (MISS-1).
- Y25: `VALID 65/65 under-read 65 CHATTER 58-65`, E06 never. This is a silent 0.5x VALID with SIG=OK, so the harm is real.
- Note: in the ORIGINAL code, B at 86 % (14 % before A) is already a CHATTER 0.5x VALID. That is by design (inside the 15 % window); P7 tells the owner not to choose ppr 2 for such a signal.

**Y02 harm** (v3 with the Y02 header): D = 0.5 and 1.0 s followed by a return at 60k or 45k gives AMBIG to the end, and E07 with fuel. The original re-acquires after +1.0-1.5 s.

**Fix guidance.** Use the reviewer's test list, plus a test that pins the 30-70 % mid boundary (kills MID). A Y20-style 20 % hug is inside policy and may survive. Keep run.sh under 120 s. Tests only, so no runtime hazard.

### fw-rpm-5 - CONFIRMED, low

v6 (sim.h analog, fc 100 kHz, σ 0.3, ppr 1, floor 40): idle VALID 100, 120 and 120 of 150 rows (seeds 1-3); σ 0.2 gives 150 of 150. There is no trip, no wrong VALID, and qualification comes at 4.3-4.4 s. I took the old-header baseline from the reviewer's x1_old.out. No code change.

### fw-rpm-6 - CONFIRMED, low (lead question d), list incomplete

- **Hard proof.** In my mutant runs (4 test processes on 4 CPUs) the unmutated part of rpm_tests reported `A02 FAIL ... max update() 3547.7 us (host)` (VD/mut/Y24/tests/host/rpm/r.out:23). The bound is 2 ms of CLOCK_THREAD_CPUTIME_ID.
  - The same pattern inside mutate.sh (jobs = cpu_count, a failure counts as KILLED) reports surviving mutants as KILLED. Y24 is one.
  - Treat a kill that rests only on A02 as INCONCLUSIVE and re-run those mutants serially.
- The server item is confirmed: check_run1.txt:231 `FAIL ... 413 immediately: got [413 24.413131]`.
- **Missing from the reviewer's list (harness s19-s29):**
  - s19_flasher.js:220-226: `cancel ... < 6 s`, measured with Date.now() after sleep(2500).
  - s19:198-203: `dt <= 60 s` for "no bootloader".
  - s19:128: sleep(2600) before reading "stale telemetry" (it depends on the staleness threshold).
  - s20:30/45, s21:22-47, s22:11-30, s23:18-61, s24:166-194 (sleep 2900), s25:18-24: sleep-then-read patterns.
- policy_tests and rpm_tests run their own thread pools (hardware_concurrency), so A02 is measured while sibling test threads run, even in a plain run.sh.
- The replacements proposed by the reviewer are sound. In addition, use waitForFunction for the s19-s25 sleeps and assert the order of events instead of their duration.

## Curated items - my verdicts with proof

| id | verdict | proof |
|---|---|---|
| mod-rpm-1 | PARTLY | Fixed: the symmetric narrow-B 0.5x lock. v5 pB 0.46-0.52 gives E06 at 153-157k; P01/P03 pass. Not fixed: for unequal spacing, ppr 2 never trips and AMBIG uses the 0.5x candidate. A 0.5x VALID (SIG=OK, UNTRUSTED) re-appears for analog AMR signals (v7, MISS-1); fw-rpm-1 covers the no-reading case. |
| mod-rpm-2 | FIXED (residual = accepted item 4) | v8, qualified engine, ramp 100k -> 200k at 25k RPM/s, limit 152k: duty 22/25 % at floor 40 gives E06 +31 ms after the crossing; duty 10/90 % gives fast E07 +150 ms (pulses vanish at 0.987 × limit). With the requested filter 250 (effective 102 µs), duty 22 % gives E07 1.9 s after the last pulse (the pulses vanish at 129k = 0.85 × limit; the cut comes at a true 176k = 1.16 × limit). That is exactly accepted item 4. |
| mod-rpm-3 | FIXED | P04/K02 pass in run.sh, and N30/N31/N32 are in mutate.sh. The reviewer's x3 tone runs are consistent with the code: trust :656, rotationProven :200, W07 :730. |
| mod-rpm-4 | PARTLY | See fw-rpm-4: Y02, Y25 and MID survive, and the A02 flake falsifies mutate.sh results. |
| mod-rpm-5 | PARTLY | Steady speed is fixed: v9, 42k/60k/100k, p 0.20-0.45, 4 seeds, no E07 and no wrong VALID. Loss during a normal acceleration still false-trips E07 (MISS-2). |
| mod-rpm-6 | FIXED | ECU_ManualV1.ino:1234-1237 (CSV rpm/fRpm empty unless VALID/STALE); :1825 (RPM_FILTER = minPulseUs()); :1441-1452 (EV:TRIP2 once per code per latch episode, no side effects). |
| M1 | FIXED | V_Q1, V_D3 and V_D4 are killed in my own run (VD/mut/res3.txt). |
| M2 | FIXED | widthsAlternate (:485-497) makes the ppr-1 2θ hump AMBIG (P02c passes; N12 is killed by P02c). The phase-shifted variant belongs to fw-rpm-1: v1b ppr 1, phi 30 gives a late E06 (+11.5 %). |
| M3 | FIXED | Storm guard :333-340 and :597; P09a/b pass. The ELF check of the ISR is below. |

**Integration spot checks (reviewer's ELF, core 3.3.11, newer than the sources).**
- Placement: rpmIsr is at 0x400813c0 (IRAM) and onEdge is inlined. GPIO_IN1_REG is read (l32r 0x3ff44040, memw) before `call8 esp_timer_get_time` at 0x40083a74 (IRAM). xPortEnterCriticalTimeout (0x4008e654) and vPortExitCritical (0x4008e760) are in IRAM; rpmV2 (0x3ffc47b4) and rpmMux (0x3ffbdd34) are in DRAM. The ISR has no division and no float.
- Dispatch: gpio_isr_loop is in IRAM and calls __onPinInterrupt in flash (0x401927b4). That is consistent with gpio_install_isr_service(0): a non-IRAM interrupt is masked while the cache is off.
- Sequencing:
  - rpmApplyConfig() runs before attachInterrupt, which uses CHANGE.
  - ppr, edge and filter changes are refused while live; `set maxrpm` live only re-clamps the floor.
  - rpmService() runs twice per pass, uses tripFuelOn() (A12) and edge-detects the trips.
- Old pipeline: only the ALEARN=0/0 compatibility key and a no-op `set rpmcal` remain.

## MISSED by the reviewer

### MISS-1 (HIGH) - at ppr 2 the unequal-spacing class also gives RNOISE=AMBIG with E06 on the 0.5x candidate (never trips), then a 0.5x VALID with SIG=OK
RpmV2.h :632-637, :644, :691-702 (E06 value and chain reference), classify :538-562.

- **Mechanism.** When the gap before B (or B itself) is shorter than the relative floor, train (b) merges A and B into one pulse per revolution. That train is self-consistent at **0.5x** (ppr 2), while train (a) alternates and is not self-consistent.
  - The evaluation is AMBIG with `cand = eb = 0.5x`, so E06 is evaluated at half the speed: it trips at 2 × limit, i.e. never.
  - The AMBIG chain stores refV_ = 0.5x.
  - When the short gap or the narrow B later drops below the ISR floor as the speed rises, train (a) also becomes one pulse per revolution. The step check sees a ratio of 1 instead of the 0.5 halving it is designed to catch, so the module goes VALID at 0.5x: SIG=OK, RNOISE=UNTRUSTED, E06 counts that value, and W08 fires every 5 s.
- **v5** (synthetic, ppr 2, wA 0.25, narrow B 0.05/0.08 of the revolution, ramp 60k -> 220k, limit 152k, fuel on):
  - pB 0.35 / 0.40 / 0.44 / 0.56 / 0.60 / 0.65: E06 on < 0.75 × truth on 75 of 75 rows, E06 never. At floor 40, VALID 0.5x on 38-53 rows once B < 40 µs.
  - pB 0.46-0.52: E06 at a true 153-157k (correct).
  - pB 0.40-0.60 is the very band P1 calls "a real second pulse". P02a passes only because it uses steady speeds with every run above the floor and does not look at E06.
- **v7 / v7t** (owner's AMR analog model, ppr 2, `b1 sin th + sin(2 th + phi)`, realistic start, fuel on):
  - b1 0.8-1.2 with phi 30-150 (two pulses per revolution of near-equal width 0.22-0.38, spacing 0.33-0.45): VALID 0.5x on 5-53 of 90 rows, E06 never, never qualified, W07 twice and W08 once or twice.
  - Timeline for b1 1.0, phi 60: RNOISE=AMBIG with e06v about 0.48 × truth from 0.6 s to 6.3 s. From 6.6 s it shows `SIG OK RNOISE UNTRUSTED RPM 43580` at a true 90k, and at a true 216k it shows `RPM 106984`. W07 2, W08 1, E06 never.
- **Why high.**
  - The dashboard text for AMBIG ("chưa dùng được") and accepted item 1 present AMBIG as "conservatively protected" (E06 at half the limit). At ppr 2 it is the opposite.
  - The run then ends with a plausible-looking half value with SIG=OK. That is the mod-rpm-1 failure class, now only flagged UNTRUSTED.
  - P7 ("two near-equal pulses per revolution") does not exclude this signal: the widths are near-equal; only the spacing is not.
- **Fix.** Same as fw-rpm-1: the pair-sum candidate must become both the E06 value and the step reference while the state is AMBIG or NOISY. The later merge is then a 0.5 step: AMBIG, mul 2, E06 on the true value.
  - Add FAIL-able tests: the v5 grid (pB 0.35-0.65, narrow B, floor 20/40) and the v7 grid at ppr 2 must trip E06 at ≤ 1.05 × limit, and no row may be VALID below 0.75 × truth.
  - Hazards as for fw-rpm-1.

### MISS-2 (MEDIUM) - mod-rpm-5 residual: random pulse loss DURING an acceleration still gives a false E07 on a healthy qualified engine
RpmV2.h :474-482 (fitAnchor anchored on the unscaled last period), :606, :622-628, :719-722.

- **Mechanism.**
  - One evaluation with ≥ 3 consecutive lost pulses (about 2.7 % per evaluation at p = 0.3) moves VALID to STALE.
  - From then on only fitAnchor on the old period_ or the strict fitAcq can re-lock.
  - While the speed changes by e, a k-period interval is off by k·e, so the k = 2 and k = 3 intervals (about 30 % of all intervals at p = 0.3) leave the ±15 % band once e > 5-7.5 % (200-300 ms at 25k RPM/s). The explained fraction then falls below 80 %.
  - fitAcq needs 8 consecutive singles (0.7^8 ≈ 6 %). The state stays LOST_NOISY for more than 1.5 s, and E07 fires.
- **Evidence.**
  - v9, steady speed: 0 false E07 in 48 runs. That part is fixed.
  - v9d (24 seeds each, qualified, loss from 4.7 s, acceleration 42k -> 120k):

    | rate | p | false E07 |
    |---|---|---|
    | 25k RPM/s | 0.30 | 4 of 24 |
    | 25k RPM/s | 0.25 | 2 of 24 |
    | 25k RPM/s | 0.20 | 2 of 24 |
    | 20k RPM/s | 0.30 | 1 of 24 |
    | 10k / 15k RPM/s | 0.30 | 0 of 24 |
    | any | 0 / 0.10 / 0.15 | 0 of 24 |

  - v9b (4 seeds): 15k RPM/s at p 0.30 gives 1 of 4; 40k RPM/s at p 0.35 gives 2 of 4; 58k RPM/s at p 0.30 gives 2 of 4.
  - v9c timeline: VALID up to 5.2 s, STALE at 5.3 s, then LOST_NOISY "NOISY" while every interval is a 1-3 multiple of the true period, and E07 follows.
- **Consequence.** A false fuel cut during a throttle-up on a running engine with a weak sensor. It is fail-safe, but it is the exact failure mod-rpm-5 asked to remove.
- **Fix guidance.** In the STALE -> re-lock path, accept fitTrack (window median) when 60e6/(m·ppr) lies within the plausible-step envelope of the last VALID (DRPM_MAX·dt + 3 %) and at least 50 % of the intervals are singles of m. Alternatively, rescale the anchor period inside that envelope.
  - Hazard: a 0.5x train (every 2nd pulse lost) is 100 % singles of 2T. It must still be stopped by the step check (0.4-0.625 × refV_), so keep the step check after the re-lock.
  - Tests: H7, A15, V2, K02, P06 and the v9d grid (0 false E07 in 24 seeds at ±25k RPM/s, p ≤ 0.35).

### MISS-3 (LOW, folded into fw-rpm-2 above) - ppr-1 falling-edge chatter at duty about 0.35-0.45 gives a false E06 (not E07) as soon as the true speed exceeds limit/2
This is within accepted item 1, but the reviewer's table states E07.

### MISS-4 (LOW, folded into fw-rpm-4/6) - unpinned boundaries and a false-KILL mechanism
The mid-period exclusion boundary (MID mutant) is not pinned. The A02 flake converts survivors into KILLED in mutate.sh, as proven for Y24 in my run.

### Checked, nothing new
- Ring sizing: 256 records cover about 15 ms at 250k / ppr 2, or about 7.7 ms with 2x chatter. That is ≥ 64 periods, more than NMAX 48. A loop stall longer than that drops only the oldest records, with no hole inside the mirror (takeSnapshot :323-325; buildTrains :346-351 guards prevLen).
- ISR run-length logic: pulse flag only after an inactive run, coalesced edges, RUN_LEN saturation at low speed.
- Wrap handling: ageUs treats a "negative" age as 0, which is harmless because validFrom_ expires after 2 s.
- The storm guard disables E06 while stormed, but a qualified engine still gets the fast E07 (by design, M3).
- Accepted item 4 was reproduced: the cut comes 1.9 s after the last pulse.

Not done (budget): whole-firmware sim scenarios for MISS-1 and MISS-2 (the integration path E06/E07 -> tripEngine was checked by code reading and the reviewer's sim runs); the old-header comparison for fw-rpm-1 (irrelevant to the verdict); silicon timing (accepted item 7).
