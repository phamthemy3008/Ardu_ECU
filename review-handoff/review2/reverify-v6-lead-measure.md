# Independent verification: v6-lead-measure (over-speed measurements at ppr 1, port of the original RPM algorithm)

State checked: branch tip feb4640. The RPM header of the tip is code-identical to the header the lead's tool was built
against (`lead_noise/RpmV2.h`; comment-stripped diff empty). The repository was not modified.
Work directory: `fix/review2/work/reverify-v6-lead-measure/` (all programs, configs and raw outputs named below).

STATUS: complete.

Summary of verdicts: V6-4 PARTLY_FIXED (every number reproduces exactly; one set-up artifact changes the "dense
noise" conclusion; the round-6 "exact reproduction" was a re-run, not an independent check). V6-5 PARTLY_FIXED (the
port is faithful and its three statements hold; the CONCLUSION (e) is wrong as worded - the band in which the
original firmware cuts and the new module does not is much wider than "60k, +20k RPM/s, 30..75 %", and the "dense
noise: new better" row is an artifact). V6-8 PARTLY_FIXED (statements 1, 3, 4 hold; 2 needs "within 2 s"; the
operator rule 5 is too slow when the noise starts together with the acceleration). V6-9: no new case beyond the
documented regular-loss under-read.

## Builds and own tools

- `bin/estn`: `g++ -std=gnu++17 -O2 -pthread -DRPMV2_PATH="<RpmV2_tip.h>" -I fix/work-r5-rpm/exp estn.cpp`
  (`RpmV2_tip.h` = `git show feb4640:PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h`).
- `bin/estold`: `g++ -std=gnu++17 -O2 estold.cpp` (unchanged copy of the lead's source).
- Own variants (the generator moved into `gen.h`, shared by both algorithms; with no environment knob set they give
  byte-identical output to estn / estold - checked on 5 argument sets x 8 offsets, 0 diff lines):
  `estn2` / `estold2` (knobs: `NWUS` fixed noise pulse width in us, `NWF` / `NWF3` noise width fraction, `MWF` main
  pulse width, `BURST=len_ms,period_ms` noise bursts, `TAIL` run length after reaching 1.1 x L, `FILT` old filter),
  `estn3` (as estn2 plus per-run indication times: first evaluation with SIG other than OK, W07 times),
  `estold3` (old port with `NOGUARD`, `LOOPJ` loop-period knobs), `estold4` (old port with the starter commanded to
  1300 us until `STOFF` / `tA + STOFFREL`, adaptive map with no trusted bin), `v9` / `v9b` (free hunt, edges.h shaft
  trains with regular loss patterns and a second pulse for ppr 2), `emacap*.cpp` (float bound of the old trigger EMA).
- `cmpgrid.py <config>`: paired old/new comparison, 16 runs per line (idle 0.20 / 0.25 x L, 8 offsets, the SAME train
  for both algorithms); "cut" for the new module = early E06, E06 after the crossing or E07; for the old one = early
  or late E06 (the original has no other RPM trip). Columns: no cut, worst first-cut latency, runs where only the old
  cuts, runs where both cut but the new one more than 0.5 s later.
- `ind.py`: indications (SIG / W07) in the runs whose first cut is later than 0.5 s or absent.
- Load: everything with `nice -n 10`, at most 2 jobs.

## V6-4 - the lead's tool and summary sections 1..8

### (a) reading of estn.cpp

- Train: main pulse 10 % of the period, gaussian jitter 0.1 % of the period; modes as in the comment and summary
  (pair = regular extra pulse at 68 % phase, 12 % wide; modes 1/2 one random-phase extra pulse 8 % wide in every
  period / with probability `share`; mode 3 three random-phase extra pulses 4 % wide; 10 + x = continuing).
- "late" = first E06 at or after `tLim` (the TRUE speed crossing L) minus `tLim`; "early" = an E06 in [t0, tLim)
  (cleared so the run continues); "none" = no E06 until the end of the run = 2 s after the true speed reaches
  1.1 x L, i.e. 2.12..2.5 s after the crossing depending on L and rate. As described.
- configure(ppr 1, 40 us, L) = the firmware defaults (RPM_FILTER_DEF_US = 40); loop 1..2 ms, evaluation every 100 ms;
  fuel from 0.5 s. Qualification needs >= 30,000 RPM VALID + trusted for 2 s, so idle 12k..25k is never qualified.
- Reference time of the latency: the generator's true speed (`rp`) crossing L; the extra pulses do not change `rp`.
  Correct.
- ARTIFACT THAT CHANGES A CONCLUSION: the noise pulses have a width that is a fixed FRACTION OF THE PERIOD (mode 3:
  4 %, modes 1/2: 8 %). The new module rejects pulses narrower than its 40 us minimum width. Mode-3 noise is narrower
  than 40 us above 60,000 RPM - it disappears right at the crossing for L = 60k and before it for L = 100k. Real
  interference does not get narrower when the shaft turns faster. Proof (`cfg_dense.txt`, `grid_dense.out`,
  `grid_width.out`, 16 runs per line):

  | dense continuing noise (3 per period), no loss | old no cut | new no cut |
  |---|---|---|
  | lead's set-up (4 % width), L 60k / 100k, +20k | 16 / 16 | 0 / 0 |
  | width 8 % of the period (> 40 us up to 1.1 x L), L 60k / 100k, +20k / +50k | 16 each | 16 each |
  | fixed width 60 us, L 60k..140k, +20k / +50k | 16 each | 15..16 |
  | fixed width 100 us, same | 16 each | 15..16 |

  So under dense continuing noise BOTH algorithms are blind; the "new module cuts, old does not" result is only the
  noise vanishing below the width floor. Affected: summary 9a/9d mode 13 and 9c ("dense noise"), section 4
  `outthru_m13`, SPEC A24 e ("three random extra pulses per period, continuing: old no E06 in 32 of 32; new none in
  0..1 of 32"), final report section 0 point 2 ("bản mới tốt hơn ... (mất xung, xung đôi, nhiễu dày, ...)") and the
  section 4 A table row "Nhiễu dày kéo dài (3 xung thừa mỗi vòng) | 32/32 | 0-1/32". Mode-1/2 noise (8 %) falls
  below 40 us only above 120,000 RPM: not reached in the lead's grid (L <= 100k, 1.1 x L = 110k: 43.6 us), but it
  makes the new module look perfect at L >= 120k in any extension of the grid (my `grid1.out` L 120k rows; with a
  fixed 60 us width the new module again has no cut in 5..16 of 16 there, `grid_width.out`). Sections 1/2 mode 3
  (noise that ENDS before the acceleration, at idle where 4 % is 96..200 us) are not affected.

### (b) rebuild and re-run

`regen.sh` regenerates every raw file of sections 1..6 with my build: 39 files, 0 differing lines against the lead's
files (after removing the `w07` field the current source prints and the `early/tLim` fields older outputs lack).
`summ.py` / `summ2.py` on the regenerated files reproduce sections 1..6 line by line (only the order of sections 3 and
4 differs). The traces of sections 7 and 8 (`TR=0 TF=2.8`) reproduce identically.

| claim | lead | mine |
|---|---|---|
| continuing noise, not qualified, +50k: worst late at 5 / 10 / 20 % | 68 / 382 / 1327 ms | 68 / 382 / 1327 ms |
| same, none within 2 s at 30 / 50 / 75 / 100 % | 21 / 32 / 32 / 20 of 32 (5 early at 100 %) | 21 / 32 / 32 / 20 (5 early; 23 without E06 after the crossing, 3 of them with an early one) |
| pair 1 s + no loss, +50k: early E06 | 14 of 32 | 14 of 32, all at 0.51..0.52 x L |
| pair 1 s + loss 0 / 10 / 20 / 30 / 40 %: no E06 within 2 s | 0 / 0 / 1 / 8 / 23 | 0 / 0 / 1 / 8 / 23 |
| same, worst | 40 / 267 / 1256 / 2045 ms (40 %: 1833) | identical |
| loss alone, worst at 10 / 20 / 30 / 40 % (96 runs) | 0.04 / 0.10 / 0.18 / 0.69 s, none missing | 43 / 100 / 177 / 691 ms, none missing |
| noise that ended, 40 % loss, rise within 0.1 s | 1 run 1.5 s, none in 2 / 192 | 1493 ms once, none in 2 (both mode 3, q 0.1) |
| +20k after a pair without loss | E06 at about half the limit, 32 / 32 | 32 / 32, all at 0.51..0.52 x L |

Lead's open question "does none within 2 s hide a later E06 or E07": with the run extended to 10 s after reaching
1.1 x L (`TAIL=10`, estn3): continuing noise 30 % - of the 21 runs, 16 get an E06 2.4..8.1 s after the crossing, 5
none within 10 s; 50 % - 32 none within 10 s; 75 % - 8 later (2.6..9.7 s), 24 none; 100 % - 15 later, 6 none.
Pair + 30 % loss - all 8 cut later, 2.8..4.3 s; pair + 40 % loss - 18 of 23 cut at 3.2..10.1 s, 5 none. No E07 in
any of them (not qualified). "None within 2 s" is therefore accurate but must keep the "within 2 s".

### (c) "reproduced exactly"

Not independent. The round-6 notes (`X-r6-fw-rpm.md`): "estn.cpp (lead) rebuilt against the working-tree header:
reproduced summary sections 1,2,5,7 exactly" and "Pair + loss (estn mode 0 ...) reproduced summary sections 1 and 3
exactly" - a re-run of the lead's own source. The test rows use `distRun()` in `policy_tests.cpp`, a line-by-line
port of the same generator (same constants and widths 0.10 / 0.12 / 0.08 / 0.04 of the period, same seeds 3+k /
11+k / 77+k, same harness `edges.h`). That proves reproducibility, not the set-up (the width artifact of (a) is in the
rows too). My re-run is of the same kind; the independent part of this check is the set of variations below.

Verdict V6-4: PARTLY_FIXED.

## V6-5 - the port of the original algorithm (`estold.cpp` against `old_main.ino`)

`SCR/old_main.ino` is identical to `git show origin/main:.../ECU_ManualV1.ino` (cmp).

### (a) line by line; list of deviations

`rpmISR()` (old 468-516), `updateRpm()` (550-746), `rpmAtRestGuardCondition()` (368-375), `classifyRpmNoise()`
(377-395), defaults (59, 107-110, 139, 871-873), `loop()` (1940-2017, `updateRpm()` once per pass) compared with the
port. Identical: every statement of the ISR (raw-edge filter, 48 % dynamic mask capped at 50 ms, 7-sample median,
sums of the median), the snapshot and reset of the ISR counters, windowUs, signalRecent (1 s), rejectPct, rawRawRpm,
rpmWindow, rpmPeriod, avg/jitter, rpmDiffPct, the classification, the outlier guard (20000 / max(30000, 1.8 x f) /
max(50000, min(160000, 1.6 x f)) from the PREVIOUS filtered value), the candidate choice, the slew limiter
(3500 / 12000 per evaluation; 1200 with starter/transition), the alphas, the two-stage EMA, the trigger EMA and its
zeroing, the E06 condition `pump on && rpmFiltered > maxRpmLimit`; all integer widths (uint32_t ISR state, uint64_t
sums, int8_t insertion-sort index) and float/double use; initial values (RpmState(), isrHist zero). Defaults:
rpmMinPulseUs 450, ppr 1, limit set to L (old range 5,000..250,000 accepts 60k / 100k), 100 ms sample, 1 s timeout.
The original has no other RPM trip (E07 does not exist there; line 772 is the EGT trip).

| # | deviation | can it change section 9? |
|---|---|---|
| D1 | interrupt model: rising edges only, 2 us latency, 3 us service, one latched pending interrupt | no (same model as estn; RISING is the old default `rpmEdgeMode`) |
| D2 | ISR time stamp = service time (micros() at ISR entry in the original) | no |
| D3 | the snapshot in updateRpm() is not done under noInterrupts() | no (an edge in that window is only serviced a few us later) |
| D4 | loop period 1..2 ms; the original loop also does serial, WiFi, EGT SPI, SD, status prints | marginal: with 1..10 ms all section-9 counts equal within 1, latencies +20 ms; with 1..30 ms the old is slightly WORSE (e.g. L 100k +50k clean: no cut 3 of 16) (`estold3 LOOPJ=9/29`) |
| D5 | boot time 10 s, starter never on: no "starter transition", map never used | this IS the modelled case; see (b) |
| D6 | rest guard uses pump and starter only (original also ign, valves, rpmCalMode) | no: only active while the pump is off (t < 0.5 s); `NOGUARD=1` gives identical counts |
| D7 | EGT not modelled (activeCombustion = pump on) | no (pump is on) |
| D8 | E06 sets a flag; the run continues (original: emergencyStop()) | no (only the first E06 is used) |
| D9 | `rpmdetail` extra calls, FALLING edge option, ppr 2 not modelled | no (defaults) |

The port is faithful for the modelled case.

### (b) is the modelled case the relevant one

With the starter on, `inStarterTransition` is true at every evaluation: slew limit 1200 RPM per evaluation
(12,000 RPM/s), alphas 0.32 / 0.55 / 0.45, and the adaptive map (RAM only, no trusted bin in a fresh run, so the
theoretic value (startUs - 1000) x 30 is used) replaces a zero candidate with the starter value while fuel is on. For
2 s after the starter goes off the same slew limit and alphas apply. Measured (`estold4`, 16 runs per cell, L 60k /
100k, +20k / +50k, clean and share 30 / 50 / 75 %):
- starter off long before (= the port): as section 9;
- starter off 1 s before the throttle opening: old no cut rises, e.g. L 60k +20k share 50 % 0 -> 10, L 100k +50k
  clean 0 -> 16;
- starter off at the throttle opening: L 60k +20k clean 0 -> 11, share 30 % 0 -> 15;
- starter on throughout: no cut 16 of 16 in every cell.
So the modelled case is the most favourable one for the old algorithm: it is the right case for "where was the old
one better", and in the other cases the old one is worse, never better.

### (c) the three statements

1. "At the default limit 160,000 the old check can never trip" - PROVEN. `rawTriggerTarget <= maxAllowedRpm <=
   160000` and rpmFiltered is either that value or alphaT x target + (1 - alphaT) x rpmFiltered; by induction it
   never exceeds 160000. Float rounding checked exhaustively near the bound (`emacap.cpp`, `emacap_fma.cpp`:
   1.6e8 pairs x 4 alphas, with and without fused multiply-add): never above 160000.0. Holds for every `rpmfilter`.
2. "The 450 us filter rejects every pulse above about 133,000 RPM" - PROVEN. A raw interval below 450 us is rejected
   and still moves `isrLastRawEdgeUs`, so on a clean train above 60e6 / 450 = 133,333 RPM every edge is rejected.
   Trace `TR=0 TF=9.5 estold 140000 0.14 1.0 1.0 20000 0.0 1 4`: the reading peaks at 128,190 (filtered) at 133k
   true, then NOISY, decays to 0 by 13.1 s; no E06 at limit 140k. (From idle 0.25 x 140k the old reading had
   already collapsed during the start ramp - a further weakness of the original, see 3.)
3. "Clean train, limit 60k, +50k from 12..15k: reading collapses to 0, no E06 16 of 16; +20k: about 0.3 s late" -
   PROVEN. Trace `TR=0 TF=4.8 estold 60000 0.25 1.0 1.0 50000 0.0 1 4`: the slew limit (3500 per evaluation) lets
   the filtered value lag (17,960 at 31k true), the guard max(30000, 1.8 x 17960) = 32,328 rejects the 35k candidate,
   the window value is too high as well -> candidate 0 -> the reading decays to 0 (6.6 s) and stays there because
   the guard is computed from the decayed value (20,000 once below 5,000) while the true speed is 66,000. 16 of 16
   without E06. At +20k: 201..300 ms late (L 60k), 206..295 ms (L 100k). Same collapse at L 40k +50k (16 / 16) and
   at L 80k +50k from 16k (8 / 16).

### (d) re-runs

`cmp_old_new.sh 20000` + `50000`, `cmp_old_new2.sh 20000 0` + `4`, `cmp_old_new3.sh` with my builds: identical to
`cmp_old_new.out` (36 lines, compared sorted because the lead's file concatenates both rates), `cmp_old_new2.out`
(20 lines) and `cmp_old_new3.out` (28 lines). 0 differing lines.

| claim (SPEC A24 e / report section 4 A) | lead | mine |
|---|---|---|
| clean, +50k from 12..15k, L 60k: old no cut | 16 of 16 (16 of 32 pooled) | 16 of 16 |
| clean, +20k: old / new late | 300 / 44 ms | 300 / 44 ms (old 201..300) |
| loss 10..40 %, +20k: old worst; none | 353 / 772 / 1913 / - ; 0 / 0 / 14 / 32 | identical |
| same, new | 45 / 76 / 165 / 472 ms, none 0 | identical |
| pair + loss 10..40 %, +20k, new none | 0 / 0 / 1 / 15 | identical |
| dense noise, old / new none | 32 / 0..1 of 32 | 32 / 0..1 with the 4 %-wide noise; 16 / 15..16 of 16 per cell with realistic width (artifact, V6-4 a) |
| per limit, L 60k +20k, share 20/30/50/75 %: old / new no cut | 0/0/0/4 ; 0/10/16/13 | identical |
| L 100k +20k | 2 of 16 at 30 % vs 7 (others 0/16/16 vs 0/16/14) | identical |
| L 100k +50k | old 0/2/16/16, new 0/11/16/16 | identical |

### (e) the conclusion "not worse in any measured case except one band (30..75 %, not qualified, LOW limit 60k,
gentle +20k RPM/s): old cut 16 / 16 / 12 of 16, new none in 10 / 16 / 13 of 16"

The numbers of the band are right; the DESCRIPTION OF THE BAND IS WRONG (too narrow), already on the lead's own
table: at L 100k, share 30 %, the old algorithm has no cut in 2 of 16 and the new one in 7 (+20k) and 11 (+50k) -
i.e. the new module is worse there too, at the higher limit and at the fast acceleration. At share 100 %, L 60k,
+20k the old one cuts in 15 of 16 (early, the noise makes it read high) and the new one in 6. At share 20 % both cut,
but the new one more than 0.5 s later in 8 of 16 (L 60k +20k: worst 1704 ms against 290 ms).

Wider grid (paired, 16 runs per line; `cfg_grid1.txt` -> `grid1.out`, `cfg_filt.txt` -> `grid_filt.out`,
`cfg_width.txt` -> `grid_width.out`, `cfg_burst_loss.txt` -> `grid_burst_loss.out`; command
`python3 -I cmpgrid.py <cfg>`). Cells where the old algorithm cuts and the new one does not in >= 5 of 16, or both
cut but the new one > 0.5 s later in >= 5 of 16 (continuing one-random-pulse noise, not qualified, no loss unless
stated; "o/n" = runs where only the old cuts):

| limit | +10k RPM/s | +20k | +30k | +50k |
|---|---|---|---|---|
| 40k | 30 % 10, 50 % 16, 75 % 10, 100 % 5 | 30 % 11, 50 % 16, 75 % 9, 100 % 7 | 30 % 10, 50 % 11 | - (old collapses) |
| 60k | 30 % 9, 50 % 16, 75 % 11, 100 % 4 (+5 later) | 20 % (8 later), 30 % 10, 50 % 16, 75 % 9, 100 % 9 | 20 % (6 later), 30 % 8, 50 % 14, 75 % 6 | - (old collapses) |
| 80k | 20 % (8 later), 30 % 6, 50 % 16 | 20 % (5 later), 30 % 7, 50 % 16 | 20 % (8 later), 30 % 9, 50 % 14 | 30 % 8, 50 % 6 |
| 100k | 30 % 7 | 30 % 6 | 30 % 8 | 30 % 9 |

Further cases:
- old `rpmfilter` 100 or 250 us instead of 450 (`FILT=`): at L 100k the old algorithm also cuts at 50..100 %
  (+20k: only-old 16 / 13 / 5 at 50 / 75 / 100 %; +50k: 11 / 7 at 30 / 50 %). With 1000 us the old one never cuts.
- noise + random pulse loss together (L 60k, +20k): share 20 % + loss 20 / 30 %: only-old 14 / 12 of 16; share 30 %
  + loss 10..30 %: 15 / 15 / 10; share 50 %: 16 at every loss level. (At L 100k with loss the old one is blind too.)
- fixed 60 us noise width: same picture as the lead's widths for L <= 100k; at L 120k +20k the new module is better.
- noise bursts (20..300 ms of one extra pulse per period every 100..1000 ms) and dense noise with realistic width:
  no cell where the old one is better (new better or both blind).
- limits >= 120k: the old one is blind (the filter and the collapse), the new one is better or equal.

Corrected statement: "Under a continuing sparse random-phase extra pulse while the engine is not qualified, the
original algorithm (in its most favourable case: starter off for > 2 s) cut in many runs where the new module did not
or cut much later: at limits 40k..100k (with the original 450 us filter; also above with a smaller filter), at every
measured acceleration from 10k to 30k RPM/s (and at +50k for limits 80k..100k), from about 30 % of the periods (20 %
when random pulse loss is added, or for latency > 0.5 s) up to 100 %. The new module is better under pulse loss,
after a pair, under bursts and at fast accelerations from low idle; under dense continuing noise both are blind."
The final report's section 0 point 2 ("bản mới tốt hơn ở mọi trường hợp mình đo (mất xung, xung đôi, nhiễu dày,
tăng tốc nhanh), trừ đúng dải này - nhiễu thưa kéo dài khi chưa đạt chuẩn") is close to this except for "nhiễu dày";
section 4 A ("với giới hạn đặt thấp và tăng tốc chậm ... điểm duy nhất") and SPEC A24 e ("LOW limit (60k) and a gentle
acceleration (+20k RPM/s)") are too narrow.

Verdict V6-5: PARTLY_FIXED - the port and statements (a)..(d) hold; the conclusion (e) does not hold as worded.

## V6-8 - the statements

| # | statement | lead | mine | holds? |
|---|---|---|---|---|
| 1 | continuing noise, not qualified: no E06 within 2 s at 30 % / 50 % | 21 / 32 of 32 | 21 / 32 (in a 10 s window: 30 % - 16 cut 2.4..8.1 s late, 5 never; 50 % - 32 never) | yes |
| 2 | pair + loss: E06 up to about 2 s late or absent | 2045 ms; none 1 / 8 / 23 at 20 / 30 / 40 % | same; but "absent" = not within ~2.1 s: at 30 % all 8 cut 2.8..4.3 s late, at 40 % 18 of 23 cut 3.2..10.1 s late, 5 never | with a correction |
| 3 | loss alone: at most about 0.7 s at 40 %, never missing | 691 ms, 0 of 96 missing | wider grid (32 offsets x 2 limits x 2 idles x q 0 / 0.1 / 1.0 = 384 runs): +50k worst 691 ms, +20k 526 ms, 0 missing (30 %: 237 / 204 ms) | yes |
| 4 | W07 in every run of the continuing-noise case | 32 of 32 at every share | 32 of 32 at 20 / 30 / 50 / 75 / 100 %; in the late/absent runs W07 2.3..3.2 s before the crossing (first W07 0.3..0.5 s after the noise starts, when the 3 s fuel timer allows it; then every 5 s) | yes (the lead time is the experiment's 2 s noise-before-throttle) |
| 5 | rule "SIG not OK or W07 with fuel: no throttle; longer than 1-2 s: stop" | - | see below | only when the noise is present before the throttle is opened |

Statement 2, corrected sentence: "after an established pair, random loss of 20..40 % of the pulses can delay E06 by
more than 2 s (up to 10 s measured) or suppress it (5 of 32 at 40 % loss within 10 s)". The final report B
("30 %: ... tệ nhất khoảng 2 s, 8 lần không cắt") and the PR text ("E06 trễ tới khoảng 2 s hoặc không đến (8/32 lần
ở mức mất 30 %)") read as "worst 2 s, 8 never"; in fact those 8 cut 2.8..4.3 s late.

Statement 5 (`estn3` + `ind.py`, runs whose first cut is later than 0.5 s or absent):
- Lead's schedule (noise starts 2 s before the throttle opening): SIG not OK first seen 1.5..1.9 s BEFORE the
  throttle opening and 2.4..3.5 s before the crossing in every such run (continuing noise 20..100 %: 9 / 30 / 32 /
  32 / 27 runs; pair + loss 20 / 30 / 40 %: 7 / 20 / 31 runs); W07 2.3..3.2 s before the crossing in all of them.
  Here the rule works: the operator sees `SIG=LOST` before opening the throttle.
- Noise that starts WITH the throttle opening (`TAIL=10 estn3 L fr 0.0 0.0 rate 0.0 8 12 share 6.0`, 32 runs per
  cell): SIG not OK first seen 0.1..0.2 s after the opening; before the crossing by only 0.7..1.5 s at +50k RPM/s
  (2.0..3.9 s at +20k); W07 0.8..1.6 s (+50k) / 2.1..4.0 s (+20k) before the crossing. E06 still absent within
  10 s in 31..32 of 32 at 50 % share. With "longer than 1-2 s: stop" the engine is already above the limit when the
  operator acts at +50k RPM/s (by up to about 1.3 s at a 2 s reaction), and nothing else cuts.
  Corrected rule: "with fuel on, SIG other than OK or EV:W07 DURING an acceleration: throttle back / stop at once;
  at steady speed: do not open the throttle, stop if it lasts longer than 1-2 s."

Verdict V6-8: PARTLY_FIXED.

## V6-9 - free hunt (ppr 1 / ppr 2: no trip, SIG = OK, no W07, true speed above the limit > 0.5 s)

`v9` / `v9b` (qualified idle 35k, L 100k, +20k / +50k, 4 offsets per cell): regular loss of 1 of 2 pulses from 0.5 or
0.8 x L at ppr 1 - E06 after 40 ms (detected as a step); keep 2 of 3, 3 of 4 - E06; ppr 2 with the second pulse 4 %
wide (vanishes below the 40 us floor above 60,000 RPM) - E06 after 40 ms. Keep 1 of 3 and keep 1 of 4 (regular
under-read 1/3, 1/4) - silent over-speed in 4 of 4 (SIG OK, qualified so no W07, no E06/E07): the documented
limitation "chuỗi mất 2 trong 3 xung đọc 1/3 tốc độ" (README known limits); 1 of 4 is the same class (the text could
say "a regular loss of all but one of every m >= 3 pulses reads 1/m"). The qualified continuing-noise case
(P18am) never shows SIG = OK for 5 evaluations in a row above the limit without E06 (two VALID evaluations above the
limit trip E06). Nothing new found within the budget.

## New findings (for new_defects)

1. MEDIUM - dense-noise comparison row is an artifact of the noise width (V6-4 a): texts claim the new module cuts
   (0..1 of 32 without cut) where the original does not; with any realistic noise width both are blind (15..16 of 16).
   Files: summary 9a/9c/9d, SPEC A24 e, final report section 0 point 2 and section 4 A table.
2. MEDIUM - the band "old cuts, new does not" is described too narrowly (V6-5 e); the owner is asked to decide on
   the basis of it. Files: SPEC A24 e last paragraph, final report section 4 A ("với giới hạn đặt thấp và tăng tốc
   chậm ... Đây là điểm duy nhất").
3. MEDIUM - operator rule too slow when the noise starts with the acceleration (V6-8 5): at +50k RPM/s the indication
   precedes the crossing by 0.7..1.5 s, less than the 1-2 s grace. Files: README ppr-1 rule (line 457-458), final
   report section 0 point 2, PR text; the server prompt (server.js line 602) gives the same advice without a time
   ("không tăng nhiên liệu, dừng nếu kéo dài").
4. LOW - "none within 2 s" quoted as "không cắt" / "không đến" with "worst about 2 s" (V6-8 2): final report 4 B,
   PR text, README pair paragraph, server prompt line 609 ("E06 có thể trễ tới khoảng 2 s hoặc không đến").

## Suites

Only the lead's tools and my own experiments, as the order prescribes (no arduino-cli compile, no dashboard
harness, no server check, no mutate.sh, no tests/host/run.sh - the policy rows P18al..P18ao are checked by the other
verifier). estn / estold rebuilt against the tip header: 39 raw files, 3 comparison scripts and 2 traces reproduce
with 0 differing lines; own grids: 362 paired cells x 16 = 5,792 paired runs plus the indication and loss grids, all with nice 10 and at most 2 jobs.
