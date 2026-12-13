# X-docs - fixes for the curated docs findings (review2/curated-docs.md)

Owned: PROJECT_CURRENT/Docs/{RPM_FRONTEND_REWORK.md, EGT_GLOWPLUG_GROUNDING.md, BringUp_Logs/README.md,
JETENGINE_ECU_DESIGN_REFERENCE.md, STARTER_MOTOR_IMPLEMENTATION_GUIDE.md}. No code, no changelog, no git writes.
Work dir: SCR/fix/xdocs/ (fresh copy of RpmV2.h, md5 85d5364b... == repo; reviewer sims rebuilt there).

## Reproduction (before)
- hw-docs-1: `python3 -I hpf_v.py` / `hpf2.py` -> |H_C15(1 Hz)| 0.282/0.528/0.804/0.943/0.985 for R37 4.7k/10k/22k/47k/100k;
  1.6 Vpp set at 1 Hz -> 5.67/3.03/1.99/1.70/1.62 Vpp in band; after W2(a) a correct 1.6 Vpp in band reads 0.13-0.45 Vpp
  at 1 Hz. LM358 max unclipped 2.00-2.60 Vpp (1.85-2.45 with W1). Reproduced (hpf.out, hpf2.out).
- hw-docs-2: `./acq2 0.002` (real RpmV2.h, random loop timing): 900 RPM 0 LOST; 920-1120 never acquired, LOST in 6-59/340
  frames; 1140-1400 acquired 20/20; 1180/1200 still 11/31 non-OK frames. `./acq3 0.002 2 0.5 420 720 20` (ppr 2): LOST from
  460, acquired from 580. Duty 0.3 / 0.7 (ppr 1): floor 1100 / 1160. Reproduced (acq2.out, acq3_*.out).
- hw-docs-3: `./coast tau` tau 1/2/4/8 s: OK -> NONE at 391/437/474/477 RPM, 0 STALE evals; linear 3000->0 in 10/20/40 s:
  365/475/462 RPM, 0 STALE. Reproduced (coast.out).
- hw-docs-M2: `./stale 3000`: OK 3000 -> STALE 504/274/188 -> NONE; `./stale 30000`: STALE 583/296/198 -> NONE (stale.out).
- hw-docs-4: SPEC l.73 (ENGINE_LIVE refuses rpmreset, rpmdetail on) + l.136 engineLive() includes startUs > ESC_SAFE_US.
  Read-only check of the in-flux .ino agrees (engineLive l.374, `rpmreset` -> refuseLive). `./step` sims: no state change
  at a step boundary.
- hw-docs-5: `grep -n RPM= RPM_TEST_STARTER_log_20260719_run2.txt` -> l.74/80/84/88 RPM 106952/365854/260870/240964
  (60e6/RPM = 0.561/0.164/0.230/0.249 ms), l.85 RPM 1507 (39.8 ms, off-grid); all five raw=4, NOISE=NOISY, PWM 1250-1300.
- hw-docs-6: `python3 -I egtlogs.py LogFileFromSD` -> ECU222: 44 empty + 1 x 2047.8 rows, starterUs {1260}, ign {0},
  pump {1000}, valves {0}; span 338926-366982 ms = 28.06 s; sub-episodes 13.5 + 6.5 + 0.5 s (28+14+2 rows); EGT 53.3 C
  before, 45.8 C after.
- hw-docs-M3: `python3 -I egtstats.py LogFileFromSD` -> new format (71 files): 45,395 DATA rows, 47 empty/out-of-range
  + 3 rows of 0.0 C (ECU220) = 50 invalid, 0 with pump > 1000. Old format (200 files): 1,611 DATA rows, 66 invalid,
  7 with pump > 1000: ECU045 718361 (ign 1), ECU046 512770 + 711441, ECU048 364162 (the 4 isolated rows) AND ECU019
  1827699/1828222/1828742 (pump 1160, both valves open) in a session whose EGT was invalid in all 41 DATA rows.
