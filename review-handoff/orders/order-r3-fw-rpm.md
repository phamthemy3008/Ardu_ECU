# WORK ORDER r3-fw-rpm  (round 3, module engineer: RPM chain)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` and `tests/host/rpm/**`.
YOU MUST NOT EDIT: `ECU_ManualV1.ino`, `EgtGuard.h`, `tests/host/sim/**`, `tests/host/egt/**`, `tests/host/run.sh`,
server, dashboard, docs. The public interface of the module that the sketch uses must stay source compatible; if an
item needs a change in the sketch or in a sim scenario, do NOT make it - write the exact change under open_issues.
State to start from: commit `b0bfdd4` for your files (the working tree equals it for your files; the branch tip is
further for other files: sketch `a6bb8ea`, sim suite 118 scenarios).

Read first:
- the independent verifier's report on b0bfdd4: `fix/review2/reverify-r2-fw-rpm.md`, structured result
  `fix/notes/reverify-r2-fw-rpm.result.json` (items, new_defects 1-5), its experiments in
  `fix/review2/work/reverify-r2-fw-rpm/` (`exp/rb.cpp` noise lead-in, `exp/wv2.cpp` mid-period lead-in, `exp/blind.cpp`
  modes 1 and 3, `exp/wv.cpp`, `exp/later.cpp`, `grids.sh`, header variants under `v/` incl. prototype `p2`,
  `mutate_own.log` with mutants M01-M25);
- your round-2 notes `fix/notes/X-r2-fw-rpm.md`, the round-2 order `fix/orders/order-r2-fw-rpm.md` (it stays binding
  where this order does not change it), SPEC `fix/SPEC.md` addenda A15 a and A17 (A17 = the decisions below).

## Basis of the decisions

The module's own header states it: at ppr 1 the pair value is 2 x the true speed (over-read, fail-safe); at ppr 2 it is
the true speed when the pulses are real, and an evenly spaced single train can be an under-read by half ("ppr 2 errs on
under-read"). So the pair value is needed for over-speed protection at ppr 2 only. Round 2 treated a first pair
occurrence as mere evidence for both settings; the verification showed the price at ppr 2: a real second pulse that is
visible only now and then never trips E06 (blind over-speed with the display at VALID 0.5 x), and a persistent real pair
during a fast acceleration trips one evaluation late.

## LEAD DECISIONS (SPEC A17; they refine rules 1-5 of the round-2 order)

R3-1 (verifier's new defect 1; both ppr settings) - the age of the reference must not turn a doubling into a
"plausible step". A pair candidate 1.8..2.2 x a live reference set by VALID evaluations is an OCCURRENCE (round-2
rule 2) whatever the age of that reference (the verifier's prototype `p2`); outside that band the round-2 test
(1.6..2.5 x and not reachable at DRPM_MAX) stays. You may implement a better criterion (for example plausibility
measured from the last clean refresh with a capped age) if it beats `p2` on the acceptance numbers below.

R3-2 (new defects 2 and 3; ppr 2 ONLY; E06 ONLY) - at ppr 2 the over-speed check believes the pair value from the
first occurrence:
 a. Reference, state and E07 logic are unchanged: a first occurrence does not raise the reference, is ambiguous, is
    never VALID, and release works as in round 2 (no lock-in from a burst).
 b. E06 window path: an occurrence whose pair value is above the limit counts as an over-speed evaluation (as an
    established pair does today). E06 fast path: an occurrence whose pair value is >= 85 % of the limit arms it, and it
    then works on the sums of neighbouring intervals as for an established pair.
 c. E06 memory: a second over-limit pair occurrence within LOSS_MS (1500 ms) of an earlier one trips E06 even when
    the two are not consecutive evaluations and the hypothesis expired in between. PAIR_HOLD_MS (700 ms) and
    PAIR_FACT_MS stay what they are for the reference / state logic.
 d. At ppr 1 none of a-c applies: first occurrence = E06 on the single train, exactly as in round 2.
 Accepted consequence (priority 3 below): at ppr 2 a structured burst (one extra pulse per period at a stable phase)
 on a healthy, evenly spaced train above half the limit can trip E06, as it did on ed96678. It must never give a
 wrong VALID and never E07.

R3-3 (new defect 4; both ppr settings) - while a pair is established, a single-train measurement 1.6..2.5 x the kept
reference is another occurrence: ambiguous, hold refreshed, never VALID. Only a measurement that agrees with the kept
reference (0.625..1.6 x, plausible step) may end the hypothesis and be VALID.

R3-4 (new defect 5) - tests. FAIL-able pins for: a later legitimate deceleration after a pair episode (stale kept
reference: M18 / M17), the contradiction band edges (1.55 / 1.65 x, 2.45 / 2.55 x and the new 1.8 / 2.2 x band:
M02 / M03 / M04), the release-band edge (M14), the fact-span edges 750 / 850 ms (M24 / M25), the hold time (M22), the
hypothesis dropped when the reference dies (M07), a VALID-derived continuation at 0.7 x / 1.4 x (M21), and the others
of M01-M25 that are not equivalent. Add M01-M25 (texts adapted to the new code) to `mutate.sh`; every mutant is killed
or listed under ACCEPTED with a reason that a reader can check.

PRIORITIES when goals collide:
1. over-speed protection at ppr 2 (a real pair whose value is over the limit trips E06 no later than on ed96678) and
   "never a wrong VALID" (below 0.75 x or above 1.25 x of the true speed, except the release cases of round-2 rule 4
   that the lead accepted);
2. no false trip at ppr 1, and at ppr 2 while the pair value is below the limit (speeds below half the limit);
3. at ppr 2 with the pair value above the limit an E06 from a structured burst is accepted.
If 1 and 2 cannot both be met for an item: keep 1, report the numbers.

## ACCEPTANCE (FAIL-able tests in tests/host/rpm; numbers of the families in your notes: orig = ed96678^, old = ed96678, new = b0bfdd4, r3 = yours)

 (a) Short bursts - the verifier's grid (33,600 runs: ppr 1 / 2, 21 phases, 0.30 / 0.55 / 0.66 / 0.90 L, 10-80 ms,
     40 offsets). ppr 1 at every speed and ppr 2 at 0.30 L: 0 bad runs outside ph 0.46..0.54, as on b0bfdd4 (P18a / P18b
     unchanged for these). ppr 2 at 0.55 / 0.66 / 0.90 L: never a wrong VALID, no E07; E06 allowed - report the share of
     runs that trip per burst length and pin it. State exactly which assertions of P18a / P18b / P18j changed for
     these three speeds and why; nothing else in them may be loosened.
 (b) Noise lead-in - `exp/rb.cpp` NOISEMS grid (1200 runs) and `exp/wv2.cpp`: while the pair value is below the limit
     (speeds below L / 2) and the whole disturbance is <= 600 ms: E06 0 and E07 0. `p2` leaves 7 / 1200 E07: aim at 0
     and explain every remaining run with its trace. At ppr 1 above L / 2: no E06 from a first occurrence; an E06 while
     a long burst lasts stays the accepted behaviour of round 2 (b). FAIL-able test: 200-500 ms random-phase extra
     pulse then 100 ms regular extra pulse at 0.30 / 0.40 / 0.49 L, ppr 1 and 2, 40 offsets: no E06, no E07, VALID back.
 (c) Isolated occurrences at ppr 2 - `exp/blind.cpp` mode 1 (360 runs): E06 in every run in which two windows with a
     pair value above the limit fall within 1500 ms of each other, at the second such window at the latest; no run in
     which ed96678 trips and yours does not, except windows too short to give any pair candidate or to complete the
     fast path - list those. FAIL-able test: occurrences every 750 / 900 / 1300 ms with the pair value above the
     limit -> E06 by the second occurrence.
 (d) Acceleration with a persistent real pair at ppr 2 - `exp/blind.cpp` mode 3 (600 cases, wide and narrow B): E06
     never later than on ed96678: worst trip per rate not above 1.074 / 1.103 / 1.151 / 1.195 L (20k / 50k / 100k /
     150k RPM/s); narrow B: no E06 missing where ed96678 trips. FAIL-able test at 50k and 150k RPM/s.
 (e) Neighbourhood family (nb, 1200 cases, ppr 2): table orig / old / new / r3 with E06, E06 at <= 1.05 L, VALID
     below 0.75 x after B appeared, VALID below 0.75 x while the truth is above L. No case may lose E06 against
     b0bfdd4; every case that trips on ed96678 with the truth at or above L and not on r3 is listed with the reason.
 (f) R3-3 - `exp/wv.cpp` grid (64 cases x 20 runs): 0 rows VALID >= 1.5 x of the truth; FAIL-able test "established
     pair, then a mid-period train within PAIR_HOLD_MS".
 (g) Unchanged and green without loosening: `tests/host/rpm/run.sh` (policy + rpm tests incl. P12*, P13*, P14*, P15*,
     P17*, P18c-l, C01, A02 cost budget); fuzz 240 and fz10 2400: E06 never missing where the truth reaches L and
     never later than on b0bfdd4; H7 (P12g) and the INFO rows; the verifier's v1 / v5 / v7 / v9e grids: byte-identical
     to b0bfdd4 at ppr 1; at ppr 2 report every differing row and why (expected: equal to ed96678 again where
     b0bfdd4 was later, never later than b0bfdd4); millis / micros wrap around the new memory (c).
 (h) `mutate.sh` complete (MUTATE_JOBS=2): 0 survivors outside ACCEPTED.

SUITES: while working use `tests/host/rpm/run.sh` and your experiments. At the end run ONCE: `mutate.sh`, the
CI-toolchain compile of the sketch with your header (default and bench build; the bench build must stay at or below
1,290,000 B - it is 1,281,802 B at the tip, so the header may grow by about 8,000 B at most; report both sizes) and the
complete `tests/host/run.sh` (sim 118 / 118 in both builds). If a sim scenario changes BECAUSE OF YOUR HEADER: report
name, old and new behaviour and why the new one is right; do not edit it.
SHARED MACHINE (4 CPUs, a verifier of the sketch is running simulations): `nice -n 10` for every build, test and
loop, never more than 2 jobs in parallel; do not run the dashboard harness. No git write commands, no version bump.
Update the header comment of RpmV2.h (pair candidate, protection, ppr paragraphs) to what the code does.
Notes file: `fix/notes/X-r3-fw-rpm.md` (keep a status log current: you can be interrupted). List every
operator-visible change under behaviour_changes and one line per docs-relevant limit under open_issues.
