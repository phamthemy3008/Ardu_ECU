# Re-verification fw-egt (EgtGuard.h, tests/host/egt/**) - independent verifier

Scope: work order order-fw-egt.md (fw-egt-1, fw-egt-2, fw-egt-4), commit daeb9a7 (= working tree for these files,
`git diff daeb9a7` empty; firmware tree = d2b0ab8; `git status` clean before and after my runs).
Work dir: fix/review2/work/reverify-fw-egt/ (exp/ = verifier experiments re-run, mut/ = mutation script + 6 own
mutants, tree/ = scratch sim with 3 extra scenarios, tree2/ = scratch sim with a prototype sketch fix, notes/).

## Suites (run by me)
- CI toolchain compile (core 3.3.11, --warnings all), default build of the current tree: 1,227,235 B (93 %), 0 warnings,
  exit 0 (bench build not compiled by me). Matches lead fact (a).
- tests/host/run.sh: "3 suite(s) passed (egt rpm sim), 0 failed" - egt 30 tests 0 failed; rpm 49 PASS + 66 PASS;
  sim 109/109 default + 109/109 bench.
- Verifier experiments rebuilt against c293472's header (base) and the current header (cur) - all engineer numbers
  reproduced exactly:
  - exp_one no-trip runs: FFFFFHLHLHH 57/66 -> 0/66, FFFFHLHH 26/48 -> 0/48, FFFFHLHLHH 35/60 -> 0/60,
    FFFFHLHLHLHH 27/72 -> 0/72.
  - exp_flaprand (300 random cases): identical (0 extra, 0 earlier, 232 same, 68 neither).
  - exp_single: 12/11/11/10 reads at 120/125/130/135 ms - identical.
  - exp_bursts: trip table identical (only the inv% column of the m=1 rows moves, those rows trip in both).
  - myreplay (HOLD/NEAR/STRS x 3 seeds): 9/9 runs "E02 0 E03 2" (ECU019@1679709, @1828699) - identical.
  - exp_cjgap: false-E02 rows -> 0; only the true-900 C row trips (legitimate).
  - exp_gapstep: real step during a gap at CJ 1 C: 0 -> 2 rejected frames, valid 120 -> 360 ms.
  - exp_lock 300k: never stuck; worst valid+correct 750 -> 619 ms.
  - exp_pat HLF<=9: max H share without trip 0.38 -> 0.33 (FHLLHHFFF, the documented median-of-3 residual).
- Mutation (engineer's mut.py on copies + 6 own mutants V1..V6, 2 jobs): 42/47 killed. Engineer's 41: 37 killed
  (claim confirmed); N12, N21, N29, N30 equivalent (agree with the reasoning). N2 (= old code of fw-egt-2) and X1
  (rule removed) are killed by the new tests. Own: V1 rule only while EGT invalid - killed; V2 `>` instead of `>=` -
  killed; V3 reset keeps text - killed; V4 tcBad only after a gap - killed; V5 |CJ|<3 -> <1 - killed;
  V6 "no-confirmed trip not latched (a later confirmed sample with fuel still on clears it)" - SURVIVED (test gap, nit).

## Items
### fw-egt-1 - FIXED
Rule implemented per lead decision (verifier fix2), with the required fuel-on edge (`fuelWas_`). One timestamp
`noConfFromMs_` = max(fuel-on edge / every fuel-off e03 call, last confirmed sample) - equivalent to fix2; monotonic
millis in the sketch (update gets egt.lastReadMs = millis(), e03 gets a later millis()), so it never runs ahead of
nowMs. Gates met: replay 0 false E02/E03 with the 2 legitimate ECU019 E03; all verifier patterns trip; false-trip
measurements identical. Own text `UNCONFIRMED` via e03Text(); the sketch uses it (ECU_ManualV1.ino:710), telemetry keeps
faultText(); sim scenario egt_e03_unconfirmed pins the line. Format unchanged (A14 d). Header comment updated.
Counterpart texts not yet updated (tracked by docs / web work, curated-final-docs section 3): Docs
EGT_GLOWPLUG_GROUNDING.md:111, dashboard E03 text index.html:1714, assistant prompt server.js:582 list only the old
rules / fault names. No parser depends on the FAULT value list (checked), so nothing breaks.

### fw-egt-2 - FIXED
`!gapSeen_ &&` removed exactly as decided. exp_cjgap: 0 false E02, value never shown wrong; recovery numbers as the
verifier listed (worst 619 ms, never stuck; cost 2 frames / 360 ms only when the TC moved > 100 C during a gap at
|CJ| < 3 C; single-burst E03 threshold 12 -> 10 reads in that case, consistent with both the continuous rule and the
new rule). Candidates still need TC agreement (<= 100 C), so a fast real ramp re-baselines (no lock-out).

### fw-egt-4 - FIXED
All tests the decision lists are present (INVALID-word flapping, fault text after INVALID frames, cold-CJ step then
tracking, candidate TC agreement, sparse-frame gradient edge, fw-egt-1 rule, fw-egt-2 post-gap) and the mutation
re-run is reported (37/41, equivalent survivors). Nit: the latch of the new rule while fuel stays on is not pinned
(V6 survives); no field effect because the sketch cuts fuel at the trip.

## New defects
1. (low) E03 from the new rule can leave a hot engine without the cooling purge.
   The new rule fires by design while the EGT can still look valid (a provisional sample < 600 ms old). emergencyStop()
   -> thermalReason() then trusts that value: `if (egt.ok && !isnan(egt.c)) return egt.c > PURGE_COOL_C;` (ino:1601).
   When the last provisional pair is a wrong LOW pair, the engine that just had fuel cut is treated as cold: no purge,
   starter not started, `EV:A04`.
   Proof (scratch sim tree/, scenario rv_e03u_lowpair: running engine, true EGT 700 C, connector pattern
   FFFFFHLHLHLL with L = 40 C): `EV:A04` + `ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED` at 11.647 s; 20 s later starter
   1000 us, purgeActive 0. Same with the last pair high (rv_e03u_hipair, FFFFFHLHLHH): `EV:A03|EGT=700.0`, purge.
   Before this round the pattern did not trip at all (worse); the hole is the A14 decision trusting EGT validity for
   an E03 cause. Prototype fix (tree2/): in emergencyStop() `thermal = strcmp(cause, "E03") == 0 || thermalReason()`
   (E03 needs tripFuelOn(), so mayBeHot is always true and "EGT invalid AND mayBeHot" applies) -> rv_e03u_lowpair
   purges (`EV:A03|EGT=40.0`, starter 1300, purge armed); whole sim 112/112 (109 + 3 experiments). A cleaner variant
   prints EGT=ERR for this cause. Owner: main sketch (fw-main-a, A14 table).
2. (nit, test coverage) V6: the "latched while fuel on" property of the new rule is not tested.

## Lead facts
(a) confirmed for the default image and run.sh. (c) agree (EN reset reads POWERON on the classic ESP32); note that
new defect 1 is the same family - thermalReason() decides from egt.ok, which an E03 cause should override.
(d) the clear only hits raw.githubusercontent.com URLs containing /Ardu_ECU/ or /Adru_ECU/ and never on `set`; that
host sends no x-MD5, so under A14 f such a URL can never pass `ota confirm` - clearing it every boot loses nothing that
works, but it is silent data loss of an operator setting; a one-time migration (NVS flag) is cleaner. Whatever is
chosen, the ota sim scenarios that assert the clear at loadcfg / boot and the docs note must follow. Not my area,
not tested further. (b)(e) not my group.
