# X-v7-rpm - independent verification of RPM round 7 (tip 7e12dfd, base feb4640)
Work dir: SCR/fix/review2/work/reverify-v7-rpm/ ; report: fix/review2/reverify-v7-rpm.md
## Progress
- started: read order-v7, order-r7, X-r7 notes, A25.
- V7-0 DONE: g++ -fpreprocessed -dD -E -P of RpmV2.h at feb4640 and 7e12dfd byte-identical (md5 06b8a2c3..., 701 lines);
  objects of feb4640 rpm_tests.cpp / policy_tests.cpp built -O2 against each header byte-identical (v0/). -> FIXED
- trees: W/feb4640, W/7e12dfd (git archive), W/mix (feb4640 tests + tip header)
- 14:27 policy_tests 2 threads: feb4640 25.4 s wall / 48.4 user (102/0/13); tip 39.7 s / 71.8 (105/0/19) -> +14.3 s
- V7-2a rows: every feb4640 row byte-identical at tip except P18al, P18am; their numbers identical, splits add up (out/rows_*.txt)
- Observed: P07c/P07d run with loopJitterMs=0 (exact 100 ms evaluations) - "17th" / "+1.60 s" depend on that; check with jitter
- P18as code comment "(at idle: >= 96 us)": mode 3 (4 %) at 0.30 x 152k = 52.6 us (still > 40 us floor) - nit
- Lead's Y6 (STALE does not end the loss run, stronger) survived; check whether P07d kills it now
- 14:36 hunt qual grid (75,600 runs: L 60..152k, S0 31/38/45k, share 5..100 %, 20k..200k RPM/s, noise from 0.3..1.0 x L,
  width 8 %/60/100 us, seeds 100+): all qualified, all cut, latest 1838 ms, none > 1.9 s (out/qual.txt). Repro of P18ap worst
  with own generator: 1862 ms (bin/hunt rep ...).
- p07 robustness (out/p07.txt): jitter-free: P07c 27/27 pass (speeds 138/140/150k, seeds, change times); P07d fails 8/27 only at
  change time 9.037 (n-c-n: the 0.1 s clean gap gives no VALID evaluation). With loop jitter 0.3 / 1 ms every config fails:
  P07c row-time dt 0.014..0.031 s (< 0.05), P07d trip at the 16th LOST evaluation, row dt ~1.44 s. Rows pin the jitter-free loop.
- 14:41 dense qual grid (96,000 runs, L 55..80k, idle 31..35k, 15..35 %, 120k..200k RPM/s, f 0.70..0.90, 32 seeds, jitter 1/3 ms):
  all cut, latest 1874 ms; pause grid (6,480 runs, noise on/off): latest 1811 ms (out/qual_dense.txt, out/qual_pause.txt)
- mutants (out/mut1.txt): A1 2.2 s / A2 1.8 s KILLED (P07d etc.), A3 95 % KILLED (P07b P07c P16b);
  A3c fast rule armed from 87 % SURVIVED run.sh (P18am latest 1476 -> 1721 ms) -> FINDING (weakening not pinned)
- mutants so far: A4 KILLED (P06b P06c P12g P18aq), A5 untrusted VALID clears qual KILLED only by P18aq, A6 KILLED (many),
  A7 STALE hold 600 KILLED, A8/A9/C2 KILLED (P05 P07b P07c), C1 KILLED (+P18aq), C3 KILLED only by P07c, D1 (>=) only by P07d,
  D2 KILLED (P07d P10 A06a A06f), D3 KILLED (P07d P18j P18ad). Pending D4 D5 D6 E1.
- 15:13 batch 1 done: D4 D5 D6 KILLED; E1 SURVIVED (equivalent: STALE never follows LOST).
- batch 2 (out/mut2.txt): A3d 86 % SURVIVED (no number change), A3e 87.4 % SURVIVED (P18am 1721), A3f 88 % KILLED (P07b P07c P16b);
  A2b loss run 1.599 s SURVIVED (P18am 1476->1576, P18ap 1862->1902 ms: jittered grids trip at the 16th eval, P07d jitter-free
  cannot see < 100 ms), A2c 1.65 s KILLED (P06c P07d). -> finding: 85 % threshold unpinned (85..87.4 %) and the 1.5 s constant
  pinned only to one evaluation step; P18aq 2.5 s bound loose.
- running: hunt against A3e / A2b headers on qual + dense grids (out/qual_*_A3e.txt, _A2b.txt)
- A3e on own grids: latest unchanged 1838/1874 (more runs > 1.5 s); A2b: latest 1960 / 1986 ms (> 1.9 s in 3 / 87 runs)
- BEFORE grid (noise 0.5/1/2 s before the rise, 50,400 runs): all cut, latest 1759 ms (L 60k, 200k RPM/s); 1732 ms at 100k,
  1649 at 150k; > 1.5 s in 166 runs -> header "at most 1.5 s ... noise before the rise (P18am)" holds only on P18am grid
  (L 80k/100k). Trace out/trace_before_1730.txt (same mechanism: lagging VALID 38,256 at -103 ms, STALE, VALID at +1597, fast E07).
- 15:24 pair grid per phase (out/m_pair_pz.txt): +50k from 22.5k held in every run for pair phase 0.55 / 0.68; phase 0.80 at
  L 152k never held (12 per idle). Held E06 0.50..0.58 x; E06 after crossing <= 39 / 66 / 95 ms at 50k / 100k / 150k; none missing.
- loss grid (out/m_loss.txt): 20 % worst 4190 ms none 0; 30 % none 41, worst 6227; 40 % none 632.
- ended grid (out/m_ended.txt): loss alone <= 588 ms at 40 % (holds 0.7 s); after noise 40 %: late/none 18/9/25 of 1200 per mode,
  worst 5077 ms; 30 % worst 2438 ms.
- throttle grid (out/m_throttle.txt, m_throttle_min.txt): +50k 8 %: 0.70..2.48 s; 100 us: 0.47 s min (5 runs < 0.65 s, all ended
  in E06); +20k 2.05 / 1.75 s min.
- e06zero (bin/e06zero 60000 0.60 0.20 160000 2): ppr 2 first occurrence, pair 60k < 0.85 x 160k: E06 value 0 at 6.10 s (nit).
- SKIP run: 105/0/11, 116 rows byte-identical to the full run, only INFO rows P18aj ak an ar as at au av missing.
- guard probe (bin/pt_guard): without skip FAIL line + exit 1; with skip group not run, exit 0.
- tip2_mutate.log: 174 KILLED lines, no 'exit' killer, none killed only by skipped rows. tip3_mutate.log = "Terminated" only.
- mutate.sh L01..L07 (out/mutate_L.txt): 7/7 KILLED; L03 only P07c, L05 only P07d, L07 only P07d. 5 min 36 s.
- run.sh once (out/run_sh.log): exit 0; egt PASS, rpm_tests 49/0/1, policy 105/0/19, sim 118/118 x2. 2 min 07 s.
- report complete: V7-0 FIXED, V7-1 PARTLY_FIXED, V7-2 FIXED, V7-3 PARTLY_FIXED, V7-4 FIXED, V7-5 FIXED, V7-6 findings listed.
