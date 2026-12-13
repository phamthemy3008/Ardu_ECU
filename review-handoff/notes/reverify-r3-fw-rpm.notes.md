# reverify-r3-fw-rpm - working notes (independent verifier)
Work dir: fix/review2/work/reverify-r3-fw-rpm/ (t_<commit>/ exports, v/{r3,new,old}/RpmV2.h, exp/ copied from work-r3-rpm/exp)
## Status log
- set up exports a2e18de / b0bfdd4 / ed96678 and variant headers.
- host run.sh on full a2e18de export: 3/3 (egt PASS, rpm 49/0/1, policy 92/0/4, sim 118/118 x2), 82 s. (partial export without
  LogFileFromSD fails the egt replay - export artefact only). Compile default+bench started (fix/build/rv-r3rpm-*).
- L3 PROVEN non-equivalent (exp/l3.cpp, WA=0.20 WB=0.20 l3 121600 5.0 0.40 0.2 0.8 6.0 50000 200000): at 6.1 s r3 LOST
  (STEP, E06 value 122117 ~ truth 126614), L3 VALID 61058; r3 E06 6.64 s (1.011 L), L3 never (truth to 1.32 L).
  Grid (FROM_END=1, S1 .6/.8 L, D1 .2/.3, D2 .4-1.2, 10 offs): L3 E06 0/160; r3 E06 where span>=800.
- NEW DEFECT (R3-3 + release): same grid, span D1+D2 < 800 ms (D1 .2 D2 .4/.6, D1 .3 D2 .4): r3 E06 0/50, VALID<=0.75x
  50/50 (release to the A-only under-read); b0bfdd4/ed96678 E06 10/10 each at 1.011 L, wrong VALID 0.
- R3-3 cost: B real, pair 200/400 ms then evenly spaced for ever (D2=-1): r3 E07 80/80 at 0.45..0.8 L (LOST for ever while
  truth within 0.8..1.25x); b0bfdd4/ed96678 0/80 (VALID at truth). Without the pair phase (B even directly): E07 on all
  three (pre-existing upStep rule, LOST until the reference dies 2 s).
- L13 PROVEN (exp/l13.cpp, l13 91200 4.0 1.0 0.50 0.16 3): r3 E06 +0.04..0.11 s (2x value 182371), L13 E06 value 0,
  no E06 in 1 s; 2.5 s train: E06 2.0 s late (reference dies). new/old also trip at +0.04..0.11.
- CI compile (full export): default rc0 1,228,979 B, bench rc0 1,282,194 B, 0 warnings (fix/build/rv-r3rpm-*.log).
- Pins written (pin/pins.inc, pin/policy_pins.cpp = policy_tests + 2 pins): PIN3 kills L3 (and N3), PIN13 kills L13; both
  pass on r3/new/old. (variant of PIN3 with even phase 0.4 s instead of 0.8 s = pin of the new defect: fails on r3.)
- Own mutants (runmut.sh, out/mymut.log): N1 (R3-3 without ambig) SURVIVES: non-equivalent - 3 s mid-period train after
  a pair: VALID >= 1.5x ~11 rows/run (wv2 S 0.35 0.3 0.1 0.48 3.0 ppr 2) - reference not refreshed -> dies after 2 s ->
  hypothesis dropped -> VALID at 2x. N2 killed P18e. N3 killed only by PIN3. N4 survives = equivalent (as M12).
- acc2 (pre-existing): r3 == b0bfdd4 in all 12 configs; ed96678 worse (E06 6/10 + E07 6/10 at every rate, incl 20k).
- grid2 (own exposure generator exp/ex2.cpp, 49,300 runs/header): r3 below 0.5 L: E06 0; E07 37 runs + wrongV 9 runs all
  at ppr 2 ph 0.46/0.54 (mid zone). ppr 2 S above 0.5 L other phases: 10/20 ms 0 %, 30 ms 2 %, 40 12 %, 50 18 %, 60 22 %,
  80 40 %, 150-600 ms 75 %; mid zone 30 ms 32 % .. 80 ms 70 %, 150+ 100 %.
- grid2 r3/new/old (49,300 runs each): E06 < 0.5 L 0/0/0; E07 all 2051/5697/16069; E07 < 0.5 L 37/1566/6120 (r3: all ppr 2
  ph .46/.54); wrongV 14/117/247. No config with more E07 or wrongV on r3 than on b0bfdd4; ppr 1 E06 never higher.
  ppr 2 > 0.5 L structured other phases E06 r3/new/old: 10ms 0/0/51 of 816, 20 0/0/89, 30 16/0/167, 40 100/0/233,
  50 147/0/294, 60 180/0/341, 80 325/0/492, 150 612/302/612, 300/600 612/612/612 -> r3 always <= ed96678.
- running: mutants (out/mymut.log), claims.sh (fz10/nb/grids r3,new,old). Next: noise.sh r3/new (trips/min), idle-speed
  noise lead-in (R3-1 cap below 38.7k), N5 candidate fix vs wv/l3 grids, report.
- mutants done: N9 N11 N12 killed (P18n/o, P18o/p, P18m/o/p); N10 N13 survive (fail-safe direction only: can only add E06);
  N14 L14 equivalent (trip latched, memory cleared by clearTrips/fuel off); N5 survives (candidate fix, non-equivalent);
  L12 killed P18e, L15 killed P18p.
- noise.sh (out/noise_*.txt): model G (EMI glitch groups) 0 trips all versions; model B (stable-phase bursts 10-80 ms,
  Poisson) ppr 2 > L/2: r3 lam 0.2/s 0.9-3.3 E06/min (new 0.2-1.25, old 2.4-5.8); lam 1/s 9.5-28 (new 3.7-6.0, old 20-39).
- N5 (R3-3 = fact): fixes defect A (l3 grid E06 160/160, wrongV 0) but costs (b): short pair 0.2-0.3 s + mid-period
  0.2-0.4 s at 45.6-70k ppr 2: E07 474/480 (r3 0/480). wv/mid/noise/nb identical to r3. Does not fix defect B.
- IDLE HOLE (pre-existing, not closed by R3-1): P18m-style noise lead-in (ph 0.35, 200/300/500 ms + 100 ms) at
  0.20-0.25 L: r3 E07 ppr1 420/480, ppr2 422/480; new/old same; p2 1/960. r3 clean from 0.26 L. ph 0.5 doubling same.
  N16 (age-independent 1.8-2.2 x at ppr 1 only): ppr1 idle 0/840, fz10 + v1/v5/v7/v9e + official noise identical to r3,
  only P18u fails (pins the cap at ppr 1); gap.cpp (real accel across noise gap) E07 499 vs r3 492 of 720.
- report: fix/review2/reverify-r3-fw-rpm.md
