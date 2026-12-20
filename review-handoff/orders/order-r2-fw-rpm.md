# WORK ORDER r2-fw-rpm  (round 2, module engineer: RPM chain)

YOU OWN (may edit): `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` and `tests/host/rpm/**`.
YOU MUST NOT EDIT: `ECU_ManualV1.ino`, `EgtGuard.h`, `tests/host/sim/**`, `tests/host/egt/**`, `tests/host/run.sh`
(another engineer is editing the sketch, `tests/host/sim/**` and `tests/host/egt/**` at the same time). The public
interface of the module that the sketch uses must stay source compatible; if an item needs a change in the sketch,
do NOT make it - write the exact change needed under open_issues.

BINDING TEXT FOR THIS ROUND: the LEAD DECISIONS below (they take the place of the curated file for these items) and
SPEC addendum A15. Everything decided before stays binding: `fix/review2/curated-final-fw.md` section E, SPEC 2.4,
A11, A12, A14 (h), `fix/review2/curated-mod-rpm.md`, the accepted hazards (1)-(7) in `fix/review_final_note.txt`.
Read first: the independent verifier's report `fix/review2/reverify-fw-rpm.md` (items N1, N2), its structured
result `fix/notes/reverify-fw-rpm.result.json`, and its experiments in `fix/review2/work/reverify-fw-rpm/`
(`exp/burst.cpp`, `burst2.cpp`, `trace*.cpp`, `fuzz*.cpp`, `cmpfuzz.py`, `proto/` = the naive remedy that loses
fuzz case 76). Your own round-1 notes: `fix/notes/X-fw-rpm.md`, result `fix/notes/fix-fw-rpm.result.json`.

## Item N1 (MEDIUM, top priority) - a short disturbance must not lock the module on the 2 x reading

What happens now (commit ed96678, RpmV2.h evaluate(), EVAL_MS = 100): a qualified, trusted VALID engine at speed v
gets one extra pulse per period for 10-50 ms. One evaluation sees the pair candidate (2 v). It is ambiguous but not an
up-step (that rule needs `e.ok`), so it becomes the step reference. Every later correct reading (v) is then a 0.5 x
step: STEP / x 2, the chain refreshes the reference on every evaluation, with no end while pulses continue. Result on a
healthy engine: E07 after 1.5 s, or E06 at once (window or fast path) when v > limit / 2. The pre-round header rode
through these bursts (one ambiguous row). The naive remedy (ambiguous 2 x never extends the reference) loses E06 in
fuzz case 76 (ppr 2, 10 % loss, the merged 0.5 x train was acquired VALID first, the pair candidate shows up only in
some evaluations).

LEAD DECISION (principle - a single occurrence is evidence, a recurring one is a fact):
1. Unchanged: whenever the pair candidate does NOT contradict a live reference that was last set by a VALID
   evaluation (no live reference, a reference that itself came from ambiguous values, or a plausible continuation),
   it keeps every role it has today (E06 window path, fast path on pair medians, step reference).
2. A pair candidate that contradicts a live VALID-derived reference (ratio 1.6..2.5, not plausible as a real step in
   the elapsed time) is first an OCCURRENCE: the reference is kept (as in the existing up-step case), the evaluation is
   ambiguous (shape PAIR), and E06 - window path AND fast path - does not act on this single value: for that
   evaluation E06 uses what it would use without the pair candidate (the higher self-consistent train, else nothing),
   as the pre-round header did.
3. The pair hypothesis is ESTABLISHED when a second occurrence follows within PAIR_HOLD_MS (two consecutive
   evaluations included). From then on today's behaviour applies unchanged - reference raised to the pair value,
   STEP x 2 for single-train readings, E06 window and fast path on the pair value - for as long as occurrences keep
   coming within PAIR_HOLD_MS of each other.
4. RELEASE: when no occurrence has been seen for PAIR_HOLD_MS and the current measurement is a self-consistent single
   train that agrees with the kept VALID-derived reference (plausible step from it over the elapsed time), the
   hypothesis is dropped: the reference goes back to that train and the state can be VALID again (same episode and
   trust rules as after any other ambiguous stretch). A reference that came from VALID evaluations and is followed
   by a 0.5 x reading WITHOUT any pair occurrence (every 2nd pulse lost, H7) is NOT affected by this rule: it stays
   STEP with E06 on 2 x exactly as today.
5. PAIR_HOLD_MS is yours to choose between 300 and 1000 ms: take the largest gap between pair occurrences in the
   cases that need E06 (fuzz case 76 and its neighbours, the v1 / v5 / v7 grids) with margin, and keep
   burst length + PAIR_HOLD_MS below LOSS_MS for the bursts of test (b). Report the value and the measurements.
6. The extra pulse exactly at mid-period (the verifier's `trace3`, ph 0.50: a self-consistent 2 x train, which locked
   the pre-round header in as well) should ride through a short burst by the same reasoning. Do it if the same
   mechanism covers it with a small change; otherwise describe what it would take under open_issues.
You may implement the principle differently if your experiments show a simpler rule with the same results - the
acceptance tests below decide, and the priorities are binding.

PRIORITIES when two goals collide: first over-speed protection and "no wrong VALID" (tests c, d, e), then no false
trip from short bursts (test a), then the bounded behaviour of long bursts (test b). If you cannot reach (a) without
breaking (c)-(e): leave the committed header as it is, report status "partial" with the best variant and its numbers.

ACCEPTANCE (add FAIL-able tests to tests/host/rpm; a test that only prints is not enough for a, c, d, e):
 (a) Short bursts on a qualified, trusted VALID engine with fuel on: one extra pulse per period; ppr 1 (extra pulse
     wide enough to break the single train) and ppr 2 (any visible extra pulse); phases 0.2 / 0.35 / 0.6; burst
     lengths 10, 20, 30, 50, 80 ms; at least 34 start offsets across one evaluation period; speeds 0.30, 0.55, 0.66
     and 0.90 of the limit. Required: no E06, no E07, VALID again within 0.3 s after the burst ends, trust kept,
     never a VALID below 0.75 x or above 1.25 x of the true speed.
 (b) Long bursts (150, 300, 600 ms): never a wrong VALID; no E07 for 150 and 300 ms; below limit / 2 no E06; above
     limit / 2 an E06 WHILE the burst lasts is the accepted conservative behaviour (pin what happens, say so in
     behaviour_changes); when the burst ends without a trip, VALID returns within PAIR_HOLD_MS + 0.3 s.
     Recurring bursts (for example 30 ms every 300 ms) may end in E06 / E07 - pin that no wrong VALID appears.
 (c) Fuzz case 76 as a fixed regression test: E06 at or below 1.05 x limit. Differential fuzz (the verifier's 240
     cases, new header against ed96678): E06 never missing; report every case where it is later and by how much; no
     case beyond 1.05 x limit that was within before. Cases 112, 144, 230: report what happens now.
 (d) Everything that exists stays green without loosening: `tests/host/rpm/run.sh` (policy + rpm tests incl. P12*,
     P13*, P14*, P15*, P17*, C01, A02 cost budget), the verifier's v1 / v5 / v7 / v9e grids give the same E06 rows
     as with ed96678, `mutate.sh` (add mutants for: second-occurrence rule removed, hold time, release condition,
     "agrees with the kept reference" check, the H7 exemption - each must be killed or explained).
 (e) H7 (P12g) and the fw-rpm-3 INFO output unchanged.

## Item N2 (LOW) - ppr 2, steady rising-edge bounce at 15-30 % of the period reads 2 x

LEAD DECISION: accepted as conservative behaviour (the signal is ambiguous from the start, never VALID, W07 warns;
intervals alone cannot tell it from a real two-pulse train at twice the speed). No code change. Turn the INFO test
P13d into a FAIL-able pin of exactly this (never VALID, E06 value = pair value, trip at about 0.53 x limit) and write
one line for the docs owner under open_issues.

SUITES: while working use `tests/host/rpm/run.sh` and your experiments. At the end run ONCE: `mutate.sh` (MUTATE_JOBS=2),
the CI-toolchain compile of the sketch (report the image size; the bench build must stay at or below 1,290,000 B -
now 1,280,482 B - and the other engineer needs part of that room) and the complete `tests/host/run.sh`. If the egt
suite or a sim scenario fails at that moment, the other engineer may be mid-edit: wait 3 minutes, re-run once, then
check the failing scenario against the committed sketch (`git show HEAD:<path>`) before you conclude anything, and
report exactly which sim scenarios fail BECAUSE OF YOUR CHANGE (name, old vs new behaviour, why the new one is right).
Long acceptance loops: concurrency_test 300 runs and rpm_tests 30 runs are enough for this round (the timing
robustness itself was not changed).
Notes file: `fix/notes/X-r2-fw-rpm.md`. List every operator-visible change under behaviour_changes.
