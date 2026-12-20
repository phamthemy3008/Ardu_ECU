# X-r2-fw-rpm - round 2 (RPM chain): N1 (pair occurrence / establish / release), N2 (P13d pin)
Owner files: PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h, tests/host/rpm/**.
Work dir: SCR/fix/work-r2-rpm/ (scratch copies, experiments).

## Status log
- started: read order-r2-fw-rpm.md, reverify-fw-rpm.md + result json, SPEC A15, own round-1 notes.
- Reproduced with the verifier's experiments (copied to SCR/fix/work-r2-rpm/exp; cur = cb782d5 header): burst.cpp
  lock-in E07 7.53 at ppr 2 60k ph 0.4-0.7; burst2.cpp E06 6.05/6.12 at 80k/100k; fuzz cur == verifier's fuzz_new.
- Implemented (RpmV2.h evaluate()): refValid_ (reference set by VALID or extended by a continuation 0.625..1.6 x of it),
  pairHyp_ 0/1/2 (none / one occurrence / established), pairOccMs_, keptV_/keptMs_, PAIR_HOLD_MS (start 500),
  contradicts() = live VALID-derived ref, ratio 1.6..2.5, not plausible at STEP2X_RPM_PS. First occurrence: cand =
  single train (no pair), ambiguous, reference kept (keepRef). Second within hold: established (today's path). Release:
  established, no occurrence > hold, e.ok, e.v/keptV_ in (0.625, 1.6) and plausibleStep(DRPM_MAX) -> ref = e.v.
  VALID clears an established hypothesis; !refLive clears any.
- First results: burst/burst2 all lock-ins gone (VALID after the burst 34/34); E06 only for 150 ms bursts above L/2
  (6.14 s, during the burst). v1/v5/v7/v9e outputs byte-identical to cur. Fuzz vs cur: 112 E06 gone (was false 0.50 L),
  144 back to orig (156661), 88 back to orig (154429), 6 back to orig (155835); vs orig: never later/missing.
  Case 230: unchanged (false E06 0.57 L): reference from ambiguous values (never VALID) -> rule 1 (lead), report.
- Fuzz b2/c122 showed the STEP2X rate (20k RPM/s) over an old reference (1.7 s, engine really +42k RPM/s) flagged a TRUE
  pair as an occurrence -> E06 1.197 -> 1.298 L. contradicts() now uses DRPM_MAX (physically unreachable), b2/c122 = cur.
- Neighbourhood experiment exp/nb76.cpp (ppr 2, A train VALID 0.5x first, B appears at tB with loss pB 0..0.6, 1200 cases):
  b3/c6 showed a WRONG 0.5x VALID after release (pair for 1.4 s, then B vanished below the floor). Added PAIR_FACT_MS =
  1000: no release once the occurrences of the episode span >= 1 s (pairSinceMs_). Bursts <= 600 ms still release.
  Hold sweep (with FACT), nb family 1200 cases: E06 orig 158 / cur 722 / h0 659 / h300 679 / h500 682 / h700 687 /
  h1000 693; cases with VALID < 0.75x after B appeared: orig 517 / cur 231 / h700 271. Remaining losses vs cur are mostly
  single-occurrence runs (one pair in 9 s; accepted by the lead principle). Max gap between occurrences: 3.4 s (beyond
  any allowed hold). Fuzz 2400 (10 seeds) and v1/v5/v7 grids identical for every hold (hypothesis never engaged there,
  except bursts). Chosen PAIR_HOLD_MS = 700: 600 ms burst + 700 + 100 ms evaluation < LOSS_MS 1500.
- Generalized variant (work-r2-rpm/gen: any ambiguous non-e.ok ~2x candidate counts as an occurrence) fixes the
  mid-period burst (trace3 grid ppr 1/2, 60k/100k, ph 0.47/0.50, 30/50 ms: cur and final 12/16 E07 + 4/16 E06, gen 0/16)
  but loses E06 in 7 more nb cases (ppr 2, B at 0.46-0.48 spacing, intermittent after a 0.5x VALID). Not applied
  (over-speed first); described under open_issues.
- FACT 1000 -> 800 (nb b1/c32: pair 0.9 s, released, then VALID 0.5x and E06 missing; with 800: E06 1.006 L = cur).
  Long-burst spans measured (exp/bspan.cpp, 540 runs 150/300/600 ms): max occurrence span 503 ms, max VALID return
  0.85 s after the burst. FACT 800: nb E06 688 (h700 687), <= 1.05 L 455 (454); fz10 identical.
- Draft test P18f found a WRONG VALID at half speed (present in cur too): 300 ms burst (pair established, reference
  raised to 2 S), then every 2nd pulse lost -> single 0.5 S = 0.25 x the raised reference (outside 0.4..0.625) ->
  VALID 30k at true 60k. Fix: while a pair is established the 0.4..0.625 x step check also applies against the kept
  reference (kr). nb/fz10/grids unchanged by it.
- Tests (policy_tests.cpp): P13d INFO -> FAIL-able pin; P18a/b short bursts (2 x 2040 runs), P18j two bursts 1.0/1.5 s
  apart, P18c long bursts (432 runs), P18d recurring, P18e fact (ramp / 1.2 s / 200 ms on-off), P18f burst then
  every-2nd loss (3 cases), P18g case 76, P18h series 2 case 122, P18i INFO 112/144/230, P18k series 3 c145 + series 2
  c68, P18l late-B series 5 c115. Against cur: P18a/b/j/c/f FAIL (the defect); the rest pass on cur (they pin the fix
  against its mutants).
- Mutants H01..H21 against the draft tests: all killed except H09 (release plausible-step check; equivalent below ~200k
  reference) and H19 (hypothesis kept after VALID; no case reaches it) -> ACCEPTED with reasons. N08/N14/N15/N23 texts
  adapted to the changed lines (same mutation).
- Final measurements: rpm run.sh 49/0/1 + 78/0/4 (was 66/0/4; P13d INFO -> PASS, P18i new INFO), 41 s. Only existing
  row changed: P13c E06 8.56 -> 8.66 (ppr 1 bounce 2x at 150k, first occurrence not used; E07 8.63 first anyway).
  v1/v5/v7/v9e byte-identical to cur (= ed96678). Verifier fuzz 240: 6 0.966->1.025 L, 88 0.595->1.016 L, 144
  0.595->1.031 L, 112 E06 gone (truth max 0.76 L), 76 unchanged 1.007 L, 230 unchanged 0.568 L (rule 1).
  fz10 2400 vs cur: missing only where the truth never reaches L (4); 27 later (all but b8c114 +20 ms 1.052->1.059 L and
  b1c6 were cur trips below L); beyond 1.05 L now: b5c178 0.629->1.062 L (= orig), b10c53 0.754->1.051 L (orig 1.513);
  no E07 change. vs orig (ed96678^): 1 missing (b5c166), 3 later (b5c153, b6c41, b7c117) - same as cur vs orig.
  nb 1200: E06 orig 158 / cur 722 / final 688; <= 1.05 L 116 / 485 / 455; VALID<0.75x after B 517 / 231 / 269.
- CI compile (HEAD sketch + this header, scratch copy): default 1,227,971 B (+736), bench 1,281,142 B (+660), 0 warnings.
- Full tests/host/run.sh: 3/3 (egt 30/0, rpm 49+78, sim 112/112 both builds), 67 s. concurrency_test 300/300 (17 s).
- Loops: concurrency_test 300/300 (17 s), rpm_tests (1 thread) 30/30 (765 s); sources sha256 in work-r2-rpm/loops/src.sha.
- mutate.sh MUTATE_JOBS=2 (full run, ~45 min): 121 mutants, 112 killed, 7 accepted (V_S1 P02 R02 R03 R04 + H09 H19),
  0 survived, 2 INVALID (H15/H16 did not build under -Werror: unused variable) -> mutant texts fixed, re-run alone:
  H15 killed (P18l), H16 killed (P18a P18b P18j). Header comment-only edit after the compile (kept-reference note).
- Status: done for N1 (items 1-5) and N2; item 6 (mid-period burst) not fixed -> open_issues with the gen numbers.
