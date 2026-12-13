# reverify fw-rpm - independent verification of the RPM-chain fix-up round

Scope: `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` and `tests/host/rpm/**`. The work is in commit ed96678 and is unchanged up to d2b0ab8 and cb782d5 (`git diff ed96678 d2b0ab8` is empty for these paths).

Work dir: `SCR/fix/review2/work/reverify-fw-rpm/` (WD below).
- `WD/tree`: `git archive d2b0ab8` of the firmware, `tests/host`, `LogFileFromSD` and `PROJECT_CURRENT/Docs/BringUp_Logs`.
- `WD/origtree`: the same tests with the PRE-round header `ed96678^:RpmV2.h`. Only the enum value `SH_PAIR` and its name were added, so the new tests compile.
- `WD/exp`: experiments. Copies of the verifier's v1, v2, v3, v5, v7 and v9d, plus my own burst.cpp, burst2.cpp, trace*.cpp, hump.cpp, fuzz*.cpp and cmpfuzz.py.
- `WD/proto`: a scratch prototype, analysis only (see N1).

No repository file was edited and no git write command was used.

## Suites (my own runs)

| suite | result |
|---|---|
| CI-toolchain compile (core 3.3.11, `--warnings all`), default | 1,227,235 B (93 %), RAM 56,988 B, 0 warnings. Log: `WD/compile_default.log` |
| CI-toolchain compile, bench (`-DECU_ENABLE_ARDUINO_OTA=1`, placeholder password define on the command line) | 1,280,482 B (97 %), RAM 61,640 B, 0 warnings. Log: `WD/compile_bench.log` |
| `tests/host/run.sh` on the snapshot tree | 3 suites passed: egt 30/0; rpm 49 PASS/0 FAIL/1 INFO and 66/0/4; sim 109/109 default and 109/109 bench. Log: `WD/host_all2.log` |
| `tests/host/rpm/run.sh 2` | ALL PASSED: C01 294 evaluations, 293/293 VALID; A02 max 3456 units, budget 12000; 48 s under compile load |
| Spot loops | concurrency_test 200/200 (24 s, load about 3); rpm_tests 10/10 (148 s, 2 threads, load about 4) |
| `mutate.sh` subset (MUTATE_JOBS=2): P01, P03-P12, R01, R05, W01-W03, Y02, Y25, V_MID, Y20H, V_NW20 | 21 of 21 KILLED (`WD/mutate_subset.out`, 6 min 45 s) |
| New tests against the PRE-round header | policy_tests: 14 FAIL (P01d, P12a, P12b, P12c1-3, P12d, P12h, P13a, P13c, P14a, P15a, P17b, P17c). rpm_tests: only A02 fails, because the cost hook is absent. So the tests detect the defects. |
| Dashboard harness | not run (lead instruction: another engineer is editing it) |
| Server check | not run (outside this group; server.js is not touched by it) |

Lead fact (a): image sizes, 0 warnings, run.sh 3/3 and sim 109/109 x2 are confirmed.

Side observation (pre-existing, outside this group): if `LogFileFromSD/` or `PROJECT_CURRENT/Docs/BringUp_Logs/` is absent, the egt binary crashes with SIGSEGV (`tests/host/egt/test_replay.cpp`, f3f6068) instead of reporting a missing directory. My first run.sh on a partial snapshot failed for this reason.

## Items

### fw-rpm-1 + MISSED-1 (HIGH) - FIX_INTRODUCED_DEFECT
The original defect is fixed.

v1 (verifier's grid):
- Orig: 55 of 80 rows without E06 <= 1.05 x limit. New: 11.
- The 11 remaining rows are identical in the original. In 10 of them, ppr 2 floor 40 with w 0.10, the pulses fall below the ISR floor at 150k, before the limit. In the other, sp 0.25 w 0.22 floor 40, the 30 us gap is below the floor, so the ISR sees one pulse per revolution (P7).
- ppr 1 two-pulse train: E06 at 0.505 L (accepted item 1).

v5: 24 bad rows become 0. The highest E06 point is 1.032 L.

v7: 27 bad rows become 4. All 4 are waveforms with one comparator pulse per revolution at ppr 2 (P7, identical to the original).

Differential fuzz (fuzz.cpp: 240 random cases, ppr 1/2, spacing, widths, loss, bursts, jitter, ramps through the limit with fuel on):
- E06 is never later and never missing compared with the original.
- 77 cases gain an E06 the original never gave: ppr 2 at 1.00-1.51 L, and ppr-1 two-pulse trains at 0.50 L.

Hazard tests pass:
- P12e: noise and tones at rest never form a pair.
- P12f: item 1 unchanged.
- P13a: chatter is not turned into a pair.
- P12g: H7 is still AMBIG with E06 on 2 x.

The fix introduces a new false-trip mechanism, N1 below. A pair candidate (2 x) that exists for one evaluation extends the step reference. When the disturbance ends, every correct 1 x reading has ratio 0.5 to that reference, so the module stays STEP/AMBIG with E06 on 2 x for as long as pulses continue.

Effect on a healthy, qualified, trusted engine:
- E07 1.5 s later.
- Immediate E06 when the true speed is above L/2.
- No VALID again until the pulses stop.

The original rode through these disturbances. The only exception was an extra pulse exactly at mid-period, which locks in the original too (pre-existing; ph 0.50 in trace3).

A second issue (N2): at ppr 2 a steady rising-edge bounce makes the pair read 2 x, which overrides the correct self-consistent 1 x candidate.

### fw-rpm-2 - FIXED
Verifier's v2 grid (ppr 1, floor 40, qualified, duty 0.4):
- a = g = 42 us at the rising or falling edge, 80k..135k: now CHATTER and VALID on 33/33 rows, no E06/E07. The original gave AMBIG with E07, or E06 for falling-edge bounces.
- a = 50/70 (structure larger than max(12 % T, 90 us)) stays AMBIG, as decided. Several of these rows now get E06 at 8.56 s on 2 x (pair at ppr 1 = accepted item 1). On these qualified runs, E07 followed anyway.
- At 150k (21 % of the period) the bounce stays ambiguous (P13c/P13e).

P02c and P02d pass. The 2-theta hump at configured floors 20..250 us (hump.cpp, 180 cases) is identical to the original, with no wrong VALID. The ppr-2 hug window is unchanged (Y25 and Y20H are killed).

### MISSED-2 - FIXED
v9e = the verifier's v9d on the lead's grid: ramps +10k/+25k/+50k/-25k/-50k RPM/s x loss p 0.20/0.30/0.35 x 24 seeds, qualified.

| | false E07 | VALID rows below 0.75 x truth |
|---|---|---|
| Original | 0-16 of 24 per cell (for example +50k p 0.35: 16/24; -25k p 0.30: 4/24) | — |
| New | 0 in every cell | 0 |

The step check still runs after fitRelock. refLive covers anchor (refMs_ >= lastValidMs_), so a re-locked 0.5 x value is always STEP/AMBIG (P15f and P12g pass; R05 is killed by 10 checks). The fw-rpm-3 dropout cases are not worse: v3 output is byte-identical to the original.

### fw-rpm-3 - RIGHTLY_REJECTED (no code change, by lead decision)
The INFO test P15e is present. Its output is identical to the original, and v3 is identical. The FAIL-able neighbours P15d and P15f pass.

### fw-rpm-4 + MISSED-3 - FIXED
The required FAIL-able tests exist and were checked against the code:
- P12d: B at 15-40/60-85 %, never CHATTER, never VALID below 0.75 x, E06 <= 1.05 L.
- P15a: 30-34/66-70 % boundary.
- P15d: Y02.
- P15b: fast-path guards.
- P15c: 25 % jump.

The reviewers' mutants are in mutate.sh. My subset of the 21 mutants for the high/medium items killed all 21. Y02 is killed by P15d, Y25 by P12d/P13e, and V_MID by P15a.

The INCONCLUSIVE handling exists, and TIMING is empty because A02 now counts work.

The 5 accepted survivors have reasons in mutate.sh:
- P02 (alternation check removed): a non-alternating train with consistent sums reads its own mean rate.
- R02, R03, R04: these mainly weaken guards that the step check covers. R02's reason is a little generous, because fitRelock is looser than fitAcq, but no harm was shown.

run.sh takes 28-48 s, under the 120 s limit.

### regression-2 / fw-rpm-6 - FIXED
- C01 runs lock-step. The ISR may lead by at most 5 ms of the consumer's published time, the condition-variable hand-over has no lost wake-up (seq_cst flags + mutex), the wait ends on g_stop, and evals >= expectEvals is asserted.
- The free run is used only under TSAN (C01b INFO).
- A02 asserts operation-count units <= 12000 (measured max 3456); host CPU time is information only.
- rpm/run.sh reports TIMEOUT separately (exit 3).
- A grep of tests/host/** finds no other wall-clock assertion. Only steady_clock (a print) and CLOCK_THREAD_CPUTIME_ID (INFO) remain. tests/host/run.sh now has its own limiter.
- Spot loops: concurrency 200/200 and rpm_tests 10/10, under load. The engineer's 2000/200 loops were not repeated (lead instruction).

### fw-rpm-5 - RIGHTLY_REJECTED (no code change, by decision; baseline re-checked)
V4a/V4b in rpm_tests give identical numbers with the original and the new header:
- sigma 0.2: 150/150 for seeds 1-3.
- sigma 0.3: 100/120/120.

No wrong VALID; qualification at 4.3-4.4 s.

## New defects

### N1 (medium) - a short pulse-synchronous disturbance permanently locks the RPM module into AMBIG on 2 x: false E07/E06 on a healthy engine
Mechanism, in RpmV2.h evaluate():
- :703-707: at ppr 2 the pair is evaluated even when eb is a correct self-consistent value. At ppr 1 it is evaluated when no train is self-consistent (an extra pulse wide enough to break train b).
- :710: the pair forces `ambig`.
- :715-720: the up-step rule only exists for `e.ok`, so the 2 x pair is not treated as an up-step.
- :774-776: the ambiguous 2 x value becomes refV_ and refreshes refMs_ on every evaluation.
- :717: after the disturbance every 1 x reading is a 0.4..0.625 x step, so it stays AMBIG with mul 2, without end.

Reproductions (WD/exp). Start from rest, qualified at 4.32 s, trusted, steady S from 5 s, burst of one extra pulse per period at 6.0 s:

| case | new header | original |
|---|---|---|
| burst.cpp, ppr 2, S 60k, extra 0.04 rev at 0.2/0.35 of the period, D 30/60/150 ms | E07 at 7.53 s; after the burst VALID 0/34, AMBIG 34/34 | one AMBIG row, then VALID 34/34, no trip |
| burst2.cpp, ppr 1, S 80k/100k, wide extra 0.16 rev at 0.6, D 30 ms | E06 at 6.12 s, reported 160000/200000 (true 80k/100k), plus E07 at 7.53 s | no trip |
| burst2.cpp, ppr 2, S 80k/100k, extra 0.07 rev | E06 at 6.05/6.12 s | no trip |

The trace (trace_new 2 60000 0.40 0.03) shows 6.10 AMBIG with e06 120060, then STEP with e06 about 120000 on every row to the end.

Probability that a burst starting at a random offset locks in (ppr 2, 60k, extra pulse at 0.2 T; 34 offsets per duration):

| burst duration | lock-in, new | lock-in, original |
|---|---|---|
| 10 ms | 2/34 | — |
| 15 ms | 4/34 | — |
| 20 ms | 5/34 | — |
| 30 ms | 10/34 | 0/34 |
| 50 ms | 16/34 | 0/34 |

Fuzz: 3 of 240 random cases end in a false E06 at 0.50-0.60 L after a burst: case 112 (ppr 1, one pulse per revolution, 263 ms burst), case 144 (ppr 1, 116 ms) and case 230 (ppr 2, 120 ms). The original rode through all three.

Pre-existing part: an extra pulse exactly at mid-period (ph 0.50) already locks in the original (trace3), and P04g pins only the persistent case. The pair rule widens the trigger from about +-7.5 % around mid-period to almost any phase.

The engineer noted the lock-in as a fail-safe "residual" in open_issues. The note does not say that a 10-50 ms disturbance on a qualified engine leads to a false fuel cut and no VALID again until the pulses stop. No test covers a disturbance that ends.

Fix trade-off: a lead decision is needed.
- The obvious remedy was prototyped in WD/proto: an ambiguous 1.6..2.5 x candidate set upStep, so it does not extend refV_.
  - It keeps the rpm suite green.
  - It makes all burst cases behave like the original.
  - It re-opens MISSED-1 in fuzz case 76: ppr 2, 10 % loss, the merged 0.5 x train acquired VALID first. New: E06 at 1.006 L. Prototype: E06 never, the same as the original.
- So the chain lock-in is what protects MISSED-1 when the pair is only intermittent.
- A fix must distinguish "the earlier VALID was right" from "the earlier VALID was 0.5 x". Alternatively, the lead accepts this as a documented false-trip mechanism.

Either way, add FAIL-able tests:
- (a) A 10-300 ms burst on a qualified VALID engine (ppr 1 wide extra pulse, ppr 2 any visible extra pulse) must not cause E07, nor an E06 after the burst; VALID must return within 0.5 s.
- (b) Fuzz case 76 must keep E06 <= 1.05 L.

### N2 (low) - at ppr 2 a steady rising-edge bounce (15-30 % of the period) makes the pair read 2 x and overrides a correct 1 x candidate
P13d is INFO only.

| P13d case | original | new |
|---|---|---|
| 60k, 42 us bounce | AMBIG, E06 value 60000 (correct) | E06 value 119880 |
| 80k, 42/50 us bounce | no candidate | E06 at 160000, trip at about 0.53 L |

Persistent case in trace2 (ppr 2, 60k): original e06 is 1 x, new e06 is 2 x.

Accepted item 1 covers 2 x only at ppr 1. The lead decision assumed the pair reads the true speed at ppr 2. The hazard list asked that chatter not be turned into a pair candidate; the gate only excludes the CHATTER class, and at ppr 2 the bounce beyond the 15 % hug window is classified AMBIG.

The result is fail-safe: the signal is AMBIG anyway and the engine is never VALID (W07). The engineer listed it in behaviour_changes. It needs the lead's acceptance or a FAIL-able decision, and a docs line.

### N3 (low, pre-existing, outside this group) - tests/host/egt crashes with SIGSEGV when the replay log directories are absent
`tests/host/egt/test_replay.cpp` (f3f6068). run.sh reports egt FAIL (exit 139) instead of a clear "log directory missing". A full clone is not affected.

## Remark on lead fact (d), outside this group, read only
validateConfig() (ECU_ManualV1.ino:812-815) clears any raw.githubusercontent.com URL containing /Ardu_ECU/ or /Adru_ECU/ at every boot and loadcfg (src != "set").
- A manual `ota check` does not need x-MD5 (only the automatic boot check refuses a file without it).
- An operator who deliberately sets that URL therefore loses it at the next reboot, after one cfgNotice line.

I agree that a one-time migration (an NVS flag, or matching only the exact old default strings) is the right shape. What depends on it:
- loadcfg of an exported file (the URL is cleared again).
- The pending-update cancellation (the URL changes, so a pending check is cancelled; harmless at boot).
- The boot OTA check, which is skipped with "no OTA URL set".
