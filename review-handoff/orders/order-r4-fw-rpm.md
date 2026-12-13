# WORK ORDER r4-fw-rpm  (round 4, module engineer: RPM chain)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` and `tests/host/rpm/**`.
YOU MUST NOT EDIT: `ECU_ManualV1.ino`, `EgtGuard.h`, `tests/host/sim/**`, `tests/host/egt/**`, `tests/host/run.sh`,
server, dashboard, docs. The public interface of the module that the sketch uses must stay source compatible; if an
item needs a change in the sketch or in a sim scenario, do NOT make it - write the exact change under open_issues.
State to start from: commit `a2e18de` for your files (the working tree equals it for your files; the branch tip
`1bcac04` is further for other files only; sim suite 118 scenarios).

Read first:
- the independent verifier's report on a2e18de: `fix/review2/reverify-r3-fw-rpm.md`, structured result
  `fix/notes/reverify-r3-fw-rpm.result.json`, its work directory `fix/review2/work/reverify-r3-fw-rpm/`:
  header variants `v/<name>/RpmV2.h` (r3 = a2e18de, new = b0bfdd4, old = ed96678, p2, N16, N1..N14, L3, L12..L15),
  generators `exp/` (`rb.cpp` noise lead-in, `gap.cpp` real acceleration across a noise gap, `l3.cpp`, `l13.cpp`,
  `ex2.cpp` noise models B and G, `wv2.cpp`, `nb76.cpp`, `fuzz*.cpp`, `v1/v5/v7/v9e`), pins `pin/pins.inc`
  (tPinPairThenEven = PIN3, tPinDoubledPpr1 = PIN13), scripts `claims.sh`, `grid2.sh`, `noise.sh`, `mkmut.py`,
  `mymuts.py`, `runmut.sh`, outputs `out/`;
- your round-3 notes `fix/notes/X-r3-fw-rpm.md`, the round-3 order `fix/orders/order-r3-fw-rpm.md` (it stays binding
  where this order does not change it), SPEC `fix/SPEC.md` addenda A17 and A20 (A20 = the decisions below).

Result of that verification in one paragraph: suites, both compiles, the grids and every number of your round-3 notes
were reproduced. Open: (1) the noise lead-in still locks the reading and trips E07 at 0.20..0.25 x limit (the idle
band) - about 88 % of runs at both ppr settings, as on b0bfdd4; (2) two outcomes of the round-3 rule "established pair:
a measurement 1.6..2.5 x the kept reference is another occurrence" at ppr 2 that need a second pulse whose phase moves;
(3) mutants with a proven behaviour difference survive the repository suite.

## LEAD DECISIONS (SPEC A20)

R4-1 (medium; report 4.3, "D-2") - ppr 1 ONLY: a candidate 1.8..2.2 x a live reference set by VALID evaluations
  contradicts that reference WHATEVER the reference's age (no `PAIR_AGE_MS` cap, no reachability test for this band at
  ppr 1). Reason: the cap exists for the ppr-2 neighbourhood cases (a real second pulse that appears over a half-speed
  reference); at ppr 1 the pair value is the over-read, so a doubling never has to be believed against a VALID
  reference on its first sight. The rest of `contradicts()` (1.6..4 x, reachability outside the band) is unchanged, and
  ppr 2 is unchanged altogether. The verifier's variant `v/N16/RpmV2.h` is the starting point - judge it, do not copy it
  blindly: you may choose a different criterion ONLY if it meets every number below at least as well; say why.
  Check the low-speed side yourself (the verifier did not): `plausibleStep()` allows 15,000 RPM per evaluation, so
  below about 13k..19k RPM a doubling was "reachable" until now even with a fresh reference. With R4-1 a pair
  candidate at 2 x is an occurrence there too. Measure starter ramps at ppr 1 from 1,500 RPM to 40,000 RPM at 5k / 15k /
  40k RPM/s in three signal families - (i) clean single train, (ii) a real second pulse at 30 / 40 / 45 % of the period
  from the first edge on (a permanent pair), (iii) clean train plus random-phase extra pulses in bursts of 50..300 ms
  every 0.5..1 s - and compare with a2e18de row by row: (i) must be identical; for (ii) and (iii) report every run with
  a LOST stretch longer than 300 ms, a VALID off by more than 25 %, an E06 or an E07 that a2e18de does not have, with
  its trace. If the plain N16 rule makes a ramp worse, restrict it by the smallest condition that keeps the idle
  result (for example a lower bound on the reference speed) and report the numbers for both variants.

R4-2 (accepted, NO code change; report 3 "D-1", 4.4 "D-3", 4.5 "D-4", 4.3 ppr-2 part) - these stay as they are; they
  are written into the header comment where the comment would otherwise promise more, and into your notes as one
  docs line each (numbers from the report or your own re-measurement):
  a. ppr 2, single train VALID at half speed (second pulse invisible), then the second pulse shows as a pair and as an
     evenly spaced train for less than PAIR_FACT_MS in total, then vanishes: released to the half-speed reading again
     (no E06 from that episode). Candidate N5 is REJECTED: it turns short noise episodes below half the limit into E07
     (474 of 480 runs), which acceptance (b) of round 3 forbids.
  b. ppr 2, pair then evenly spaced train for ever: never VALID, E07 after LOSS_MS; E06 keeps working on the ambiguous
     value. No bound on the number of such occurrences (a bound would give VALID at 2 x again where the extra pulse is
     noise).
  c. ppr 2: first-occurrence arming of the fast path adds a rare over-read under dense burst noise below half the
     limit (+4 runs in 480 run-minutes).
  d. ppr 2 keeps the PAIR_AGE_MS cap: a noise lead-in at 0.20..0.25 x limit can still end in E07 (about 88 % of
     such lead-ins). The alternative loses E06 in 5 neighbourhood cases; over-speed protection has priority.
  For a, b and d add one INFO row each (counts only, no assertion) to policy_tests so that a later change of these
  numbers is visible in the test output.

R4-3 (low; report 3, 5, 7 "D-5" and the lead's mutants) - pins. Add to `tests/host/rpm/policy_tests.cpp`:
  - PIN3 and PIN13 from `pin/pins.inc` (rename to the P18 series; keep the assertions);
  - P18r variant with the mid-period train lasting 3 s: never VALID >= 1.5 x (kills N1);
  - ppr 2, 45.6k..70k RPM: a pair for 0.2..0.3 s then a mid-period extra pulse for 0.2..0.4 s: no E07, no E06, VALID
    back within 1.0 s after the disturbance (kills N5);
  - P18m with 0.20 / 0.23 / 0.25 x limit at ppr 1 for the 35 % pattern: no E07, never VALID off by more than 25 %,
    no E06, VALID back within 1.0 s (fails on a2e18de: this is the pin of R4-1). For a 50 % (evenly spaced) lead-out
    measure the same rows and pin the result that R4-1 gives; if E07 remains there, do NOT extend the code change
    for it (an evenly spaced doubling takes the step check, not `contradicts()`) - report the count and one trace;
  - P18u changed for R4-1 (state exactly which rows changed: "1.85 x at 40k" becomes an occurrence; say what happens
    to the 700-ms-old 2.1 / 2.15 x rows and to the rows outside the band);
  - try a pin for N7 (ppr 1: a doubled train followed within 700 ms by one pair candidate, then clean: no E07, VALID
    back) and for N6; if a mutant can only be shown to differ in the fail-safe direction (N6, N10, N13) put it into
    ACCEPTED with that reason.
  Add to `tests/host/rpm/mutate.sh`: L3, L13, N1, N3, N5, N6, N7, N10, N13 (text edits as in `mkmut.py` / the lead's
  `verify_r3rpm.sh`, section "own mutants") and at least four mutants of the R4-1 line (band edges 1.8 and 2.2, the ppr
  condition removed, the band applied at ppr 2 as well). Expected: all killed except those you put into ACCEPTED.

## ACCEPTANCE (families: old = ed96678, new = b0bfdd4, r3 = a2e18de, r4 = yours)

 (a) R4-1 idle: `exp/rb.cpp` pattern of report 4.3 (200 / 300 / 500 ms random phase, then 100 ms regular at 35 % and
     at 50 %, 40 offsets) at 0.20 / 0.21 / 0.22 / 0.23 / 0.24 / 0.25 / 0.26 / 0.28 x limit, ppr 1. For the 35 % pattern: E07 0,
     E06 0, no VALID off by more than 25 %, VALID back within 1.0 s. For the 50 % pattern: the counts for r3 and r4
     (never worse than r3). Explain every remaining run with its trace. ppr 2: identical to r3.
 (b) Everything at ppr 2 is BYTE-IDENTICAL to r3: nb table (692 / 455 / 269 / 222), wv grid, the short-burst grid,
     blind modes 1 and 3, v-grids, fz10 and fuzz rows of ppr 2. Show it with a diff of the outputs, not a summary.
 (c) ppr 1 against r3: fz10 2400 and fuzz 240 - E06 never missing where the truth reaches the limit and never more
     than one evaluation later; v1 / v5 / v7 / v9e and the official noise grid - list every differing row and why (the
     verifier found none for N16); round-3 acceptance (a), (b) at 0.30..0.66 x limit and (g) stay green.
 (d) `exp/gap.cpp` (720 runs, real acceleration across a noise gap): E07 not above 499 (r3: 492, new: 479); list the
     configurations with more E07 than r3 and say whether a real engine can produce them.
 (e) The starter-ramp comparison of R4-1 with its table.
 (f) `tests/host/rpm/run.sh` green with the new tests; every new test shown to FAIL on the header it is meant to
     catch (PIN3 on L3 and N3, PIN13 on L13, the 3-s variant on N1, the short-pair test on N5, the idle rows on r3).
 (g) `mutate.sh` complete (MUTATE_JOBS=2): 0 survivors outside ACCEPTED; report the totals.

SUITES: while working use `tests/host/rpm/run.sh` and your experiments. At the end run ONCE: `mutate.sh`, the
CI-toolchain compile of the sketch with your header (default and bench build; the bench build must stay at or below
1,290,000 B - it is 1,282,194 B now; report both sizes and the warning count) and the complete `tests/host/run.sh`
(sim 118 / 118 in both builds). If a sim scenario changes BECAUSE OF YOUR HEADER: report name, old and new behaviour
and why the new one is right; do not edit it.
SHARED MACHINE (4 CPUs, a dashboard engineer runs a timing-sensitive browser harness at the same time): `nice -n 10`
for every build, test and loop, never more than 2 jobs in parallel; do not run the dashboard harness or the server
check. No git write commands, no version bump.
Update the header comment of RpmV2.h (contradiction band, ppr paragraphs, the limits of R4-2) to what the code does.
Notes file: `fix/notes/X-r4-fw-rpm.md` (status log first, keep it current: you can be interrupted). List every
operator-visible change under behaviour_changes and one line per docs-relevant limit under open_issues.
