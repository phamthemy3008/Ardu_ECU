#!/usr/bin/env bash
# Mutation check for RpmV2.h (not run by run.sh; takes several minutes).
# Each mutant is one seeded defect (exact text edits of the header). For every mutant the host tests (policy_tests,
# then rpm_tests) are rebuilt against the mutated header in a temporary directory and run with one thread each; a
# mutant is KILLED when a check FAILs (rpm_tests is skipped once policy_tests has killed it; MUTATE_ALL=1 runs both),
# SURVIVED when everything passes, INVALID when the edit no longer matches or does not build. A run that ends in a time
# limit (MUTATE_TIMEOUT s, default 600) or whose only failing checks depend on host speed (TIMING) is INCONCLUSIVE: it
# is re-run alone after the parallel pass with 3 x the limit, and stays INCONCLUSIVE if that does not decide it.
# policy_tests runs with RPM_POLICY_SKIP_INFO=1: the groups whose rows are all INFO (they cannot kill a mutant) are skipped.
# Usage: tests/host/rpm/mutate.sh [mutant-id ...]      (default: all; MUTATE_JOBS = parallel mutants, default CPUs)
# Exit status: 1 if any mutant not listed in ACCEPTED SURVIVED, or any is INVALID or INCONCLUSIVE; 2 if the
# unmodified header fails.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
HEADER="$HERE/../../../PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/rpmv2-mut.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
export HERE HEADER TMP CXX="${CXX:-g++}"
rc=0
python3 - "$@" <<'PYEOF' || rc=$?
import os, shutil, subprocess, sys, concurrent.futures as cf

HERE, HEADER, TMP, CXX = os.environ["HERE"], os.environ["HEADER"], os.environ["TMP"], os.environ["CXX"]
CONTRA = "!plausibleStep(v, refV_, (k >= 1.8f && k <= 2.2f && age > PAIR_AGE_MS) ? PAIR_AGE_MS : age);"
BAND = "return k >= 1.6f && k <= 4.0f && "
DBL1 = "    if (ppr_ == 1u && k >= 1.8f && k <= 2.2f) return true;\n"
OCC2 = "      e.ok = false; ambig = true; pairOccMs_ = nowMs;            // ~2 x the kept reference: another occurrence\n"
KEEP1 = "      keepRef = true;                                            // ppr 1: a doubled train extends no VALID reference\n"
OCCV = "    if (occV >= 0.85f * maxRpm_ && occV > e06v_) { e06v_ = occV; fastOnA_ = true; fastMul_ = 1.0f; fastPair_ = true; }\n"
PAIRV = "        if (pair && ep.v > cand) { cand = ep.v; candOnA = true; candPair = true; if (ppr_ == 2u) pairV = ep.v; }\n"
RESET_OFF = "lostFast_ = 0; osWin_ = 0; osFast_ = 0; osPair_ = false; fuel3s_ = false; }"
# id, description, [(old, new), ...]   (every old text must occur exactly once)
M = [
  # reviewers' surviving mutants, adapted to this header
  ("F3", "fast path not gated by fuelOn (all gates)", [("if (!(fuelOn && fastArmed_)) { osFast_ = 0; return; }", "(void)fuelOn; if (!(fastArmed_)) { osFast_ = 0; return; }"),
                                                       ("if (fuelOn && fastArmed_) buildTrains(nowUs, 0u, false);", "if (fastArmed_) buildTrains(nowUs, 0u, false);"),
                                                       (RESET_OFF, "lostFast_ = 0; osWin_ = 0; osPair_ = false; fuel3s_ = false; }")]),
  ("W2", "window path not gated by fuelOn (both gates)", [("if (fuelOn && e06v_ > 0.0f) {", "if (e06v_ > 0.0f) {"),
                                                          (RESET_OFF, "lostFast_ = 0; osFast_ = 0; osPair_ = false; fuel3s_ = false; }")]),
  ("F4", "fast-path arming at 97 % instead of 85 %", [("fastArmed_ = e06v_ >= 0.85f * maxRpm_;", "fastArmed_ = e06v_ >= 0.97f * maxRpm_;")]),
  ("G1", "acquisition accepts 7 of 8 singles", [("if (f.singles == ACQ_N && f.sumD > 0u", "if (f.singles + 1u >= ACQ_N && f.sumD > 0u")]),
  ("G3", "tracking accepts 60 % explained", [("if (f.good >= 3u && f.good * 100u >= 80u * n && f.sumD > 0u", "if (f.good >= 3u && f.good * 100u >= 60u * n && f.sumD > 0u")]),
  ("G4", "tracking without the freshness check", [("f.sumD > 0u && (uint64_t)sinceLast <= 3ull * m) {", "f.sumD > 0u) { (void)sinceLast;")]),
  ("Q2", "qualification run never reset", [("} else if (!(state_ != VALID && edgesGo && qualRun_ && (uint32_t)(nowMs - qualLastMs_) <= HOLD_MS)) qualRun_ = false;", "}")]),
  ("S2", "STALE value not capped by 60e6/(age*ppr)", [("rpm_ = lastValid_ < ub ? lastValid_ : ub;", "rpm_ = lastValid_; (void)ub;")]),
  ("T3", "W07 gap timer not wrap-safe", [("if (w07Block_ && (uint32_t)(nowMs - w07LastMs_) >= W07_GAP_MS)", "if (w07Block_ && nowMs >= w07LastMs_ + W07_GAP_MS)")]),
  ("T4", "E07 loss timer not wrap-safe", [("else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;", "else if (nowMs > lostSinceMs_ + LOSS_MS) lossTrip_ = true;")]),
  ("T5", "qualification timer not wrap-safe", [("if (!qualified_ && (uint32_t)(nowMs - qualSinceMs_) >= QUAL_MS)", "if (!qualified_ && nowMs >= qualSinceMs_ + QUAL_MS)")]),
  ("T6", "ISR run-length compare not wrap-safe", [("    if (len >= isrFloorUs_) {", "    if (tUs >= start + isrFloorUs_) { (void)len;")]),
  ("X3", "reset() keeps the trip latches", [("    mHead_ = h; validFrom_ = h;\n    initLoop(h, e, s, p);",
                                            "    mHead_ = h; validFrom_ = h;\n    const bool os = overspeed_, lt = lossTrip_;\n    initLoop(h, e, s, p);\n    overspeed_ = os; lossTrip_ = lt;")]),
  ("V_Q1", "E07 ignores LOST_NOISY", [("if (qualified_ && (state_ == LOST_NOISY || state_ == NO_SIGNAL)) {", "if (qualified_ && state_ == NO_SIGNAL) {")]),
  ("V_D3", "relative floor removed (train b = train a)", [("      relUs_ = f;\n", "      relUs_ = minUs_; (void)f;\n")]),
  ("V_D4", "relative floor = interval/10", [("uint32_t rel = d[(4u * n) / 5u] / 5u;", "uint32_t rel = d[(4u * n) / 5u] / 10u;")]),
  ("V_G2", "tracking freshness 6 periods", [("f.sumD > 0u && (uint64_t)sinceLast <= 3ull * m) {", "f.sumD > 0u && (uint64_t)sinceLast <= 6ull * m) {")]),
  ("V_G3", "intervals explained up to k = 8", [("if (k < 1u || k > 4u) continue;", "if (k < 1u || k > 8u) continue;")]),
  ("V_G4", "lower median", [("return n ? b[n / 2u] : 0u;", "return n ? b[(n - 1u) / 2u] : 0u;")]),
  ("V_S1", "STALE re-acquires with the tracking rule", [("    if (shape_ != SH_AMBIG && shape_ != SH_STORM) {\n      if (prev == VALID) {", "    if (shape_ != SH_AMBIG && shape_ != SH_STORM) {\n      if (prev == VALID || prev == STALE) {")]),
  ("V_T2", "fuel-on 3 s timer not wrap-safe", [("(uint32_t)(nowMs - fuelSinceMs_) > W07_FUEL_MS", "nowMs > fuelSinceMs_ + W07_FUEL_MS")]),
  # rules introduced by the hardening
  ("N01", "trust ceiling 250k instead of 25k", [("TRUST_MAX_RPM = 25000.0f;", "TRUST_MAX_RPM = 250000.0f;")]),
  ("N02", "rest check never untrusts", [("if (rpm_ >= 0.95f * restRef_) trusted_ = false;", "if (rpm_ >= 9.95f * restRef_) trusted_ = false;")]),
  ("N03", "untrusted VALID qualifies the engine", [("if (state_ == VALID && trusted_ && rpm_ >= (float)QUAL_RPM) {", "if (state_ == VALID && rpm_ >= (float)QUAL_RPM) {")]),
  ("N04", "W08 every 5 s also with fuel off", [("(fuelOn ? W08_GAP_FUEL_MS : W08_GAP_REST_MS)", "(fuelOn ? W08_GAP_FUEL_MS : W08_GAP_FUEL_MS)")]),
  ("N05", "unclear train classed CHATTER instead of AMBIG", [("    if (ppr_ == 1u && allNear) return SH_CHATTER;   // bounce at a mid-period edge (ppr 1: train (b) cannot under-read)\n    return SH_AMBIG;",
                                                             "    if (ppr_ == 1u && allNear) return SH_CHATTER;   // bounce at a mid-period edge (ppr 1: train (b) cannot under-read)\n    return SH_CHATTER;")]),
  ("N06", "ppr-1 'near' chatter rule also at ppr 2", [("if (ppr_ == 1u && allNear) return SH_CHATTER;", "if (allNear) return SH_CHATTER;")]),
  ("N07", "mid-period extra pulses not excluded from CHATTER", [("if (best * 100u > 15u * (uint64_t)T || mid) allHug = false;", "(void)mid; if (best * 100u > 15u * (uint64_t)T) allHug = false;")]),
  ("N08", "down-step (0.4..0.625 x) not flagged", [("if ((ratio >= 0.40f && ratio <= 0.625f) || (kr >= 0.40f && kr <= 0.625f)) {", "if ((ratio >= 0.40f && ratio <= 0.0f) || (kr >= 0.40f && kr <= 0.0f)) {")]),
  ("N09", "E06 not on the higher candidate", [("    else if (!stormed && cand > 0.0f) {\n      e06v_ = mul * cand;", "    else if (false && !stormed && cand > 0.0f) {\n      e06v_ = mul * cand;")]),
  ("N10", "no x2 after a halving", [("{ e.ok = false; ambig = true; mul = 2.0f; shape_ = SH_STEP; }", "{ e.ok = false; ambig = true; mul = 1.0f; shape_ = SH_STEP; }")]),
  ("N11", "fast E07 rule disabled", [("if (lostFast_ >= 2u) lossTrip_ = true;", "if (lostFast_ >= 200u) lossTrip_ = true;")]),
  ("N12", "fast E07 on a single evaluation", [("if (lostFast_ >= 2u) lossTrip_ = true;", "if (lostFast_ >= 1u) lossTrip_ = true;")]),
  ("N13", "fast E07 from 30 % of the limit", [("lastValid_ >= 0.85f * maxRpm_) {", "lastValid_ >= 0.30f * maxRpm_) {")]),
  ("N14", "storm guard disabled", [("STORM_EDGES_PS = 60000,", "STORM_EDGES_PS = 6000000,")]),
  ("N15", "storm guard at 20k edges/s", [("STORM_EDGES_PS = 60000,", "STORM_EDGES_PS = 20000,")]),
  ("N16", "interrupt never re-enabled after a storm", [("    if (irqOff_) { RPMV2_IRQ_ENABLE(); irqOff_ = false; }\n", "    if (false) { RPMV2_IRQ_ENABLE(); irqOff_ = false; }\n")]),
  ("N17", "no neutral hold for the qualification run", [("} else if (!(state_ != VALID && edgesGo && qualRun_ && (uint32_t)(nowMs - qualLastMs_) <= HOLD_MS)) qualRun_ = false;", "} else qualRun_ = false;")]),
  ("N18", "no neutral hold for the E06 window count", [("} else if (!(fuelOn && edgesGo && osWin_ && (uint32_t)(nowMs - osWinMs_) <= HOLD_MS)) osWin_ = 0;", "} else osWin_ = 0;")]),
  ("N19", "DUTY rule disabled", [("if (fa.good * 100u >= 80u * nA) return SH_DUTY;", "if (fa.good * 100u >= 800u * nA) return SH_DUTY;")]),
  ("N20", "re-lock disabled", [("const bool anchor = haveAnchor_ &&", "const bool anchor = false && haveAnchor_ &&")]),
  ("N21", "trust kept without the plausibility check", [("const bool fresh = !(anchor && plausibleStep(e.v, lastValid_, nowMs - lastValidMs_));", "const bool fresh = !anchor;")]),
  ("N22", "implausible ~2x up-step accepted", [("else if (e.ok && ratio >= 1.6f && ratio <= 2.5f &&", "else if (e.ok && ratio >= 1.6f && ratio <= 0.0f &&")]),
  ("N23", "ambiguous evaluations never extend the step reference", [("else if (ambig_ && !upStep && !keepRef && e06v_ > 0.0f && (chain_ || !refLive)) {", "else if (ambig_ && !upStep && !keepRef && e06v_ < 0.0f && (chain_ || !refLive)) {")]),
  ("N24", "ppr-1 width alternation ignored", [("return a * 10u >= b * 13u || b * 10u >= a * 13u;", "return a * 10u >= b * 130u && b * 10u >= a * 130u;")]),
  ("N25", "relative floor not capped by the run lengths", [("        rel = capRuns(act, nAct < 32u ? nAct : 32u, minLen, rel);\n        rel = capRuns(ina, nIna < 32u ? nIna : 32u, minLen, rel);\n", "        (void)minLen; (void)act; (void)ina;\n")]),
  ("N26", "relative floor from the median instead of the 80th percentile", [("uint32_t rel = d[(4u * n) / 5u] / 5u;", "uint32_t rel = d[n / 2u] / 5u;")]),
  ("N27", "fast path ignores the x2 multiplier", [("rpmFast_ = fastMul_ * (float)(k * 60000000.0", "rpmFast_ = (float)(k * 60000000.0")]),
  ("N28", "ISR records runs below the configured floor", [("    if (len >= isrFloorUs_) {", "    if (len >= 1u) {")]),
  ("N29", "E06 ignores untrusted VALID", [("    if (state_ == VALID) e06v_ = rpm_;\n    else if (!stormed && cand > 0.0f) {",
                                            "    if (state_ == VALID && trusted_) e06v_ = rpm_;\n    else if (state_ != VALID && !stormed && cand > 0.0f) {")]),
  ("N30", "rotation proof ignores trust", [("return state_ == VALID && trusted_ && rpm_ > 1000.0f; }", "return state_ == VALID && rpm_ > 1000.0f; }")]),
  ("N31", "W07 suppressed by an untrusted VALID", [("w07Cond_ = fuelOn && fuel3s_ && !(state_ == VALID && trusted_) && !qualified_;", "w07Cond_ = fuelOn && fuel3s_ && !(state_ == VALID) && !qualified_;")]),
  ("N32", "RNOISE CLEAN/WARN for an untrusted VALID", [("    if (state_ == VALID && !trusted_) return \"UNTRUSTED\";\n", "")]),
  ("N33", "RNOISE not AMBIG for an ambiguous train", [("    if (ambig_) return \"AMBIG\";\n", "")]),
  ("N34", "STALE held 3 s", [("STALE_HOLD_MS = 300,", "STALE_HOLD_MS = 3000,")]),
  ("N35", "SPORADIC up to 1/2 of the intervals", [("if (extras * 4u <= nInt) return SH_SPORADIC;", "if (extras * 2u <= nInt) return SH_SPORADIC;")]),
  ("N36", "re-lock needs no singles", [("if (f.good * 100u >= 80u * n && f.singles * 2u >= n &&", "if (f.good * 100u >= 80u * n && true &&")]),
  # timing, trust, storm guard and classifier boundaries
  ("Y02", "NO_SIGNAL never ends the step-reference chain", [("    else if (state_ == NO_SIGNAL) chain_ = false;\n", "")]),
  ("Y03", "fast path accepts 3 explained intervals", [("if (f.good >= 5u && m > 0u) rpmFast_", "if (f.good >= 3u && m > 0u) rpmFast_")]),
  ("Y04", "fast path without the plausibility cap", [("if (rpmFast_ > maxRpm_ && rpmFast_ <= PLAUSIBLE_MAX_RPM) {", "if (rpmFast_ > maxRpm_) {")]),
  ("Y05", "storm guard minimum span 200 us", [("(el > 2000u ? el : 2000u)", "(el > 200u ? el : 200u)")]),
  ("Y06", "old records never expire", [("else if ((uint32_t)(nowMs - lastHeadMs_) > 2000u) validFrom_ = h;", "else if ((uint32_t)(nowMs - lastHeadMs_) > 2000000000u) validFrom_ = h;")]),
  ("Y07", "edgesGo ignores the edge-rate collapse", [("(edgesPs_ >= 40u && 4ull * edgesPs_ >= (uint64_t)edgesAtValid_)", "(edgesPs_ >= 40u)")]),
  ("Y08", "neutral hold 5 s", [("HOLD_MS = 500;", "HOLD_MS = 5000;")]),
  ("Y10", "plausible-step margin 30 %", [("return dv <= rate * dtS + 0.03f * ref;", "return dv <= rate * dtS + 0.30f * ref;")]),
  ("Y16", "configure keeps a relative floor below the new floor", [("    if (relUs_ < minUs_) relUs_ = minUs_;\n", "")]),
  ("Y20", "E06 window path needs 3 evaluations", [("if (osWin_ >= 2u) tripOverspeed(e06v_);", "if (osWin_ >= 3u) tripOverspeed(e06v_);")]),
  ("Y23", "fast E07 only from 95 % of the limit", [("lastValid_ >= 0.85f * maxRpm_) {", "lastValid_ >= 0.95f * maxRpm_) {")]),
  ("Y24", "hug window 10 % instead of 15 %", [("if (best * 100u > 15u * (uint64_t)T || mid) allHug = false;", "if (best * 100u > 10u * (uint64_t)T || mid) allHug = false;")]),
  ("Y25", "hug window 25 % instead of 15 %", [("if (best * 100u > 15u * (uint64_t)T || mid) allHug = false;", "if (best * 100u > 25u * (uint64_t)T || mid) allHug = false;")]),
  ("Y26", "rest check also while the starter drives", [("if (state_ == VALID && !fuelOn && !driveOn) {", "if (state_ == VALID && !fuelOn) { (void)driveOn;")]),
  ("Y27", "fast-path arming 0.75", [("fastArmed_ = e06v_ >= 0.85f * maxRpm_;", "fastArmed_ = e06v_ >= 0.75f * maxRpm_;")]),
  ("Y28", "trust kept from an episode up to 40 s old", [("const bool anchor = haveAnchor_ && (uint32_t)(nowMs - lastValidMs_) <= RELOCK_MS && period_ > 0u;", "const bool anchor = haveAnchor_ && (uint32_t)(nowMs - lastValidMs_) <= 20u * RELOCK_MS && period_ > 0u;")]),
  ("Y29", "W08 first only after the gap", [("(!w08Have_ || (uint32_t)(nowMs - w08LastMs_)", "(w08Have_ && (uint32_t)(nowMs - w08LastMs_)")]),
  ("Y30", "qualification needs 1 s", [("QUAL_MS = 2000,", "QUAL_MS = 1000,")]),
  ("Y31", "W07 after 1 s of fuel", [("W07_FUEL_MS = 3000,", "W07_FUEL_MS = 1000,")]),
  ("Y20H", "hug window 20 % instead of 15 %", [("if (best * 100u > 15u * (uint64_t)T || mid) allHug = false;", "if (best * 100u > 20u * (uint64_t)T || mid) allHug = false;")]),
  ("V_MID", "mid-period exclusion 35..65 % instead of 30..70 %", [("const bool mid = ph >= 300u && ph <= 700u;", "const bool mid = ph >= 350u && ph <= 650u;")]),
  ("V_NW20", "ppr-1 near window at least 20 % (instead of 12 %)", [("if (nearX < 12ull * T) nearX = 12ull * T;", "if (nearX < 20ull * T) nearX = 20ull * T;")]),
  ("V_PAIR0", "no higher self-consistent candidate", [("      if (ea.ok && ea.v <= PLAUSIBLE_MAX_RPM) { cand = ea.v; candOnA = true; }\n      if (eb.ok && eb.v > cand && eb.v <= PLAUSIBLE_MAX_RPM) { cand = eb.v; candOnA = false; }\n", "")]),
  # pair candidate, re-lock on the window median, floor-aware ppr-1 near window
  ("P01", "pair candidate disabled", [("pair = ep.ok && ep.v <= PLAUSIBLE_MAX_RPM;", "pair = false && ep.ok && ep.v <= PLAUSIBLE_MAX_RPM;")]),
  ("P02", "pair without the alternation check", [("    if (a * 100u < b * 115u && b * 100u < a * 115u) return e;                 // not alternating\n", "    (void)a; (void)b;\n")]),
  ("P03", "pair sums not checked for consistency", [("      if (err * 100u > 15u * (uint64_t)m) return e;\n", "      (void)err;\n")]),
  ("P04", "pair sums within 40 %", [("      if (err * 100u > 15u * (uint64_t)m) return e;\n", "      if (err * 100u > 40u * (uint64_t)m) return e;\n")]),
  ("P05", "pair without the freshness check", [("    if (2ull * sinceLastOf(buf, cnt, nowUs) > 3ull * m) return e;              // fresh: <= 3 mean intervals\n", "")]),
  ("P06", "pair value one pulse per sum (half)", [("e.v = toRpm(2u * ACQ_N, sum, ppr_);", "e.v = toRpm(ACQ_N, sum, ppr_);")]),
  ("P07", "pair also for chatter", [("if (shape_ != SH_CHATTER && (ppr_ == 2u || cand <= 0.0f)) {", "if ((ppr_ == 2u || cand <= 0.0f)) {")]),
  ("P08", "pair at ppr 1 also with a self-consistent train", [("if (shape_ != SH_CHATTER && (ppr_ == 2u || cand <= 0.0f)) {", "if (shape_ != SH_CHATTER && (ppr_ >= 1u || cand <= 0.0f)) {")]),
  ("P09", "pair only at ppr 2", [("if (shape_ != SH_CHATTER && (ppr_ == 2u || cand <= 0.0f)) {", "if (shape_ != SH_CHATTER && ppr_ == 2u) {")]),
  ("P10", "fast path on single intervals for the pair candidate", [("fastOnA_ = candOnA; fastPair_ = candPair;", "fastOnA_ = candOnA; fastPair_ = candPair && false;")]),
  ("P11", "pair candidate not reported ambiguous", [("bool ambig = (shape_ == SH_AMBIG || pair) && cand > 0.0f;", "bool ambig = shape_ == SH_AMBIG && cand > 0.0f;")]),
  ("P12", "pair candidate VALID", [("candPair = true; if (ppr_ == 2u) pairV = ep.v; }", "candPair = true; if (ppr_ == 2u) pairV = ep.v; e = ep; }")]),
  ("R01", "re-lock on the window median disabled", [("        if (!e.ok && anchor) e = fitRelock(d, n, sinceLast, nowMs);   // step check below still applies\n", "")]),
  ("R02", "re-lock on the window median outside the step envelope", [("    if (!plausibleStep((float)(60000000.0 / ((double)m * (double)ppr_)), lastValid_, nowMs - lastValidMs_)) return e;\n", "    (void)nowMs;\n")]),
  ("R03", "re-lock on the window median needs no singles", [("if (m == 0u || f.good * 100u < 80u * n || f.singles * 2u < n || f.sumK == 0u", "if (m == 0u || f.good * 100u < 80u * n || f.sumK == 0u")]),
  ("R04", "re-lock on the window median before the anchored rule", [("        if (anchor) e = fitAnchor(d, n, sinceLast, period_);  // else on the window median), else acquisition; the\n        if (!e.ok && anchor) e = fitRelock(d, n, sinceLast, nowMs);   // step check below still applies\n",
                                                                     "        if (anchor) e = fitRelock(d, n, sinceLast, nowMs);\n        if (!e.ok && anchor) e = fitAnchor(d, n, sinceLast, period_);\n")]),
  ("R05", "step check skipped after a re-lock", [("    if (cand > 0.0f && refLive) {", "    if (cand > 0.0f && refLive && !(e.ok && anchor)) {")]),
  ("W01", "ppr-1 near window 12 % only (floor not considered)", [("      uint64_t nearX = 100ull * (2u * minUs_ + 10u);  // ppr-1 near window x 100\n", "      uint64_t nearX = 12ull * T;\n")]),
  ("W02", "ppr-1 near window not capped at 20 %", [("      if (nearX > 20ull * T) nearX = 20ull * T;\n", "")]),
  ("W03", "ppr-1 near window cap 30 %", [("if (nearX > 20ull * T) nearX = 20ull * T;", "if (nearX > 30ull * T) nearX = 30ull * T;")]),
  # pair occurrences against a reference set by VALID evaluations (second occurrence, hold, release, fact span)
  ("H01", "first pair occurrence establishes", [("      if (pairHyp_ == 0u) {\n        pairHyp_ = 1;", "      if (false) {\n        pairHyp_ = 1;")]),
  ("H02", "pair never established", [("      if (pairHyp_ == 0u) {\n        pairHyp_ = 1;", "      if (pairHyp_ < 2u) {\n        pairHyp_ = 1;")]),
  ("H03", "pair hold 100 ms", [("PAIR_HOLD_MS = 700,", "PAIR_HOLD_MS = 100,")]),
  ("H04", "pair hold 2000 ms", [("PAIR_HOLD_MS = 700,", "PAIR_HOLD_MS = 2000,")]),
  ("H05", "established pair never released", [("} else if (pairHyp_ == 2u && e.ok && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS &&", "} else if (false && pairHyp_ == 2u && e.ok && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS &&")]),
  ("H06", "released without waiting the hold", [("pairHyp_ == 2u && e.ok && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS &&", "pairHyp_ == 2u && e.ok &&")]),
  ("H07", "released without the agreement with the kept reference", [("if (k > 0.625f && k < 1.6f && plausibleStep(e.v, keptV_, nowMs - keptMs_)) {", "if (k > -1.0f) {")]),
  ("H08", "release agreement from 0.4 x of the kept reference", [("k > 0.625f && k < 1.6f && plausibleStep(e.v, keptV_", "k > 0.40f && k < 1.6f && plausibleStep(e.v, keptV_")]),
  ("H09", "release agreement without the plausible-step check", [("k > 0.625f && k < 1.6f && plausibleStep(e.v, keptV_, nowMs - keptMs_)", "k > 0.625f && k < 1.6f")]),
  ("H10", "release also without an established pair", [("} else if (pairHyp_ == 2u && e.ok && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS &&", "} else if (e.ok && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS &&")]),
  ("H11", "release whatever the occurrence span", [("> PAIR_HOLD_MS &&\n               (uint32_t)(pairOccMs_ - pairSinceMs_) < PAIR_FACT_MS) {", "> PAIR_HOLD_MS) {")]),
  ("H12", "contradiction at 20,000 RPM/s", [(CONTRA, CONTRA.replace(" : age);", " : age, STEP2X_RPM_PS);"))]),
  ("H13", "any extension keeps the reference VALID-derived", [("refValid_ = refValid_ && k > 0.625f && k < 1.6f;", "(void)k;")]),
  ("H14", "pair also contradicts a reference from ambiguous values", [("if (!(refLive && refValid_)) return false;", "if (!refLive) return false;")]),
  ("H15", "first occurrence extends the reference", [("else if (ambig_ && !upStep && !keepRef && e06v_", "else if (ambig_ && !upStep && (keepRef || !keepRef) && e06v_")]),
  ("H16", "E06 on the pair at the first occurrence", [("        cand = single; candOnA = singleOnA; candPair = false;\n", "        (void)single; (void)singleOnA;\n")]),
  ("H17", "halving of the kept reference not flagged", [("|| (kr >= 0.40f && kr <= 0.625f)", "|| (kr >= 0.40f && kr <= 0.0f)")]),
  ("H18", "single occurrence never expires", [("(pairHyp_ == 1u && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS)", "(pairHyp_ == 1u && false)")]),
  ("H19", "established pair kept after a VALID evaluation", [("refValid_ = true; if (pairHyp_ == 2u) pairHyp_ = 0; }", "refValid_ = true; }")]),
  ("H20", "fact span 2000 ms", [("PAIR_FACT_MS = 800,", "PAIR_FACT_MS = 2000,")]),
  ("H21", "fact span 300 ms", [("PAIR_FACT_MS = 800,", "PAIR_FACT_MS = 300,")]),
  # contradiction band, hypothesis bookkeeping and release (pair against a VALID reference)
  ("M01", "contradiction without the live-reference check", [("if (!(refLive && refValid_)) return false;", "(void)refLive; if (!refValid_) return false;")]),
  ("M02", "contradiction band from 1.3 x", [(BAND, "return k >= 1.3f && k <= 4.0f && ")]),
  ("M03", "contradiction band up to 2.5 x", [(BAND, "return k >= 1.6f && k <= 2.5f && ")]),
  ("M04", "contradiction band from 1.9 x", [(BAND, "return k >= 1.9f && k <= 4.0f && ")]),
  ("M05", "contradiction without the plausible-step check", [(CONTRA, "(age + 1u) > 0u;")]),
  ("M06", "first occurrence: E06 single on train a", [("cand = single; candOnA = singleOnA; candPair = false;", "cand = single; candOnA = true; (void)singleOnA; candPair = false;")]),
  ("M07", "hypothesis kept when the reference dies", [("if (pairHyp_ != 0u && (!refLive || (pairHyp_ == 1u &&", "if (pairHyp_ != 0u && ((pairHyp_ == 1u &&")]),
  ("M08", "established pair also expires after the hold", [("(pairHyp_ == 1u && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS)", "(pairHyp_ != 0u && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS)")]),
  ("M09", "while a hypothesis exists only contradicting pairs count", [("if (candPair && (pairHyp_ != 0u || contradicts(cand, refLive, nowMs))) {", "if (candPair && contradicts(cand, refLive, nowMs)) {")]),
  ("M10", "kept reference refreshed on every occurrence", [("if (pairHyp_ < 2u && refValid_) { keptV_ = refV_; keptMs_ = refMs_; }", "if (refValid_ || pairHyp_ >= 2u) { keptV_ = refV_; keptMs_ = refMs_; }")]),
  ("M11", "kept reference only at the first occurrence", [("if (pairHyp_ < 2u && refValid_) { keptV_ = refV_; keptMs_ = refMs_; }", "if (pairHyp_ == 0u && refValid_) { keptV_ = refV_; keptMs_ = refMs_; }")]),
  ("M12", "kept reference time = now", [("if (pairHyp_ < 2u && refValid_) { keptV_ = refV_; keptMs_ = refMs_; }", "if (pairHyp_ < 2u && refValid_) { keptV_ = refV_; keptMs_ = nowMs; }")]),
  ("M13", "occurrence time only from the first occurrence", [("      } else pairHyp_ = 2;\n      pairOccMs_ = nowMs;", "        pairOccMs_ = nowMs;\n      } else pairHyp_ = 2;")]),
  ("M14", "release agreement up to 2.5 x", [("if (k > 0.625f && k < 1.6f && plausibleStep(e.v, keptV_, nowMs - keptMs_))", "if (k > 0.625f && k < 2.5f && plausibleStep(e.v, keptV_, nowMs - keptMs_))")]),
  ("M15", "release keeps the reference at the pair value", [("{ pairHyp_ = 0; refV_ = e.v; refMs_ = nowMs; }", "{ pairHyp_ = 0; }")]),
  ("M16", "release does not refresh the reference time", [("{ pairHyp_ = 0; refV_ = e.v; refMs_ = nowMs; }", "{ pairHyp_ = 0; refV_ = e.v; }")]),
  ("M17", "kept-reference halving also at one occurrence", [("kr = (pairHyp_ == 2u && keptV_ > 0.0f) ? cand / keptV_ : 0.0f;", "kr = (pairHyp_ != 0u && keptV_ > 0.0f) ? cand / keptV_ : 0.0f;")]),
  ("M18", "kept-reference halving always (stale kept reference)", [("kr = (pairHyp_ == 2u && keptV_ > 0.0f) ? cand / keptV_ : 0.0f;", "kr = (keptV_ > 0.0f) ? cand / keptV_ : 0.0f;")]),
  ("M19", "VALID does not mark the reference VALID-derived", [("refOn_ = true; chain_ = true; refValid_ = true; if (pairHyp_ == 2u) pairHyp_ = 0; }", "refOn_ = true; chain_ = true; if (pairHyp_ == 2u) pairHyp_ = 0; }")]),
  ("M20", "VALID-derived continuation band 0.4..2.5", [("refValid_ = refValid_ && k > 0.625f && k < 1.6f;", "refValid_ = refValid_ && k > 0.4f && k < 2.5f;")]),
  ("M21", "VALID-derived continuation band 0.9..1.1", [("refValid_ = refValid_ && k > 0.625f && k < 1.6f;", "refValid_ = refValid_ && k > 0.9f && k < 1.1f;")]),
  ("M22", "hold 690 ms", [("PAIR_HOLD_MS = 700,", "PAIR_HOLD_MS = 690,")]),
  ("M23", "hold 900 ms", [("PAIR_HOLD_MS = 700,", "PAIR_HOLD_MS = 900,")]),
  ("M24", "fact span 1000 ms", [("PAIR_FACT_MS = 800,", "PAIR_FACT_MS = 1000,")]),
  ("M25", "fact span 600 ms", [("PAIR_FACT_MS = 800,", "PAIR_FACT_MS = 600,")]),
  # doubling band, ppr-1 doubled train, occurrences while established, ppr-2 pair value for E06 and its memory
  ("K01", "doubling judged with at most 200 ms", [("PAIR_AGE_MS = 250;", "PAIR_AGE_MS = 200;")]),
  ("K02", "doubling judged with at most 300 ms", [("PAIR_AGE_MS = 250;", "PAIR_AGE_MS = 300;")]),
  ("K03", "doubling judged with the full age", [("(k >= 1.8f && k <= 2.2f && age > PAIR_AGE_MS) ? PAIR_AGE_MS : age", "age")]),
  ("K04", "age capped for every ratio", [("(k >= 1.8f && k <= 2.2f && age > PAIR_AGE_MS) ? PAIR_AGE_MS : age", "(age > PAIR_AGE_MS) ? PAIR_AGE_MS : age")]),
  ("K05", "doubling band 1.7..2.3", [("k >= 1.8f && k <= 2.2f && age", "k >= 1.7f && k <= 2.3f && age")]),
  ("K06", "doubling band 1.9..2.1", [("k >= 1.8f && k <= 2.2f && age", "k >= 1.9f && k <= 2.1f && age")]),
  ("K07", "contradiction band up to 6 x", [(BAND, "return k >= 1.6f && k <= 6.0f && ")]),
  ("K08", "ppr-1 doubled train extends the reference", [("} else if (ppr_ == 1u && !e.ok && !candPair", "} else if (false && !e.ok && !candPair")]),
  ("K09", "doubled train kept out of the reference also at ppr 2", [("} else if (ppr_ == 1u && !e.ok && !candPair", "} else if (ppr_ >= 1u && !e.ok && !candPair")]),
  ("K10", "doubled train extends the reference while one occurrence is pending", [("cand > 0.0f && pairHyp_ < 2u && contradicts(cand, refLive, nowMs)) {", "cand > 0.0f && pairHyp_ == 0u && contradicts(cand, refLive, nowMs)) {")]),
  ("K11", "established pair: a measurement at ~2 x the kept reference is VALID", [("} else if (pairHyp_ == 2u && e.ok && keptV_ > 0.0f && e.v >= 1.6f * keptV_", "} else if (false && pairHyp_ == 2u && e.ok && keptV_ > 0.0f && e.v >= 1.6f * keptV_")]),
  ("K12", "established pair: occurrence from 2.2 x the kept reference", [("e.v >= 1.6f * keptV_ && e.v <= 2.5f * keptV_", "e.v >= 2.2f * keptV_ && e.v <= 2.5f * keptV_")]),
  ("K13", "established pair: occurrence up to 1.9 x the kept reference", [("e.v >= 1.6f * keptV_ && e.v <= 2.5f * keptV_", "e.v >= 1.6f * keptV_ && e.v <= 1.9f * keptV_")]),
  ("K14", "ppr 2: first-occurrence pair value ignored for E06", [("if (ppr_ == 2u) occV = cand;", "if (false) occV = cand;")]),
  ("K15", "ppr 2: first occurrence arms the fast path from 0.97 x", [("if (occV >= 0.85f * maxRpm_ && occV > e06v_)", "if (occV >= 0.97f * maxRpm_ && occV > e06v_)")]),
  ("K16", "ppr 2: first occurrence, fast path on the single train", [("e06v_ = occV; fastOnA_ = true; fastMul_ = 1.0f; fastPair_ = true; }", "e06v_ = occV; }")]),
  ("K17", "first-occurrence pair value for E06 also at ppr 1", [("if (ppr_ == 2u) occV = cand;", "occV = cand;")]),
  ("K18", "pair memory 1000 ms", [("if (osPair_ && (uint32_t)(nowMs - osPairMs_) > LOSS_MS) osPair_ = false;", "if (osPair_ && (uint32_t)(nowMs - osPairMs_) > 1000u) osPair_ = false;")]),
  ("K19", "pair memory 2000 ms", [("if (osPair_ && (uint32_t)(nowMs - osPairMs_) > LOSS_MS) osPair_ = false;", "if (osPair_ && (uint32_t)(nowMs - osPairMs_) > 2000u) osPair_ = false;")]),
  ("K20", "pair memory never expires", [("    if (osPair_ && (uint32_t)(nowMs - osPairMs_) > LOSS_MS) osPair_ = false;\n", "")]),
  ("K21", "pair memory timer not wrap-safe", [("if (osPair_ && (uint32_t)(nowMs - osPairMs_) > LOSS_MS) osPair_ = false;", "if (osPair_ && nowMs > osPairMs_ + LOSS_MS) osPair_ = false;")]),
  ("K22", "pair memory also at ppr 1", [("if (ppr_ == 2u) pairV = ep.v;", "pairV = ep.v;")]),
  ("K23", "pair memory kept when fuel goes off", [(RESET_OFF, "lostFast_ = 0; osWin_ = 0; osFast_ = 0; fuel3s_ = false; }")]),
  ("K24", "pair memory not gated by fuelOn", [("if (fuelOn && pairV > maxRpm_) {", "if (pairV > maxRpm_) {"), (RESET_OFF, "lostFast_ = 0; osWin_ = 0; osFast_ = 0; fuel3s_ = false; }")]),
  ("K25", "pair memory kept by clearTrips()", [("osFast_ = 0; osPair_ = false; lostRun_ = false;", "osFast_ = 0; lostRun_ = false;")]),
  # occurrences while a pair is established, the ppr-1 doubled train, first-occurrence E06 value
  ("B01", "established pair: an occurrence at ~2 x the kept reference does not renew the hold", [(OCC2, "      e.ok = false; ambig = true;\n")]),
  ("B02", "ppr-1 doubled train: no E06 value while it contradicts the reference", [(KEEP1, "      keepRef = true; cand = 0.0f;\n")]),
  ("B03", "established pair: an occurrence at ~2 x the kept reference is not ambiguous", [(OCC2, "      e.ok = false; pairOccMs_ = nowMs;\n")]),
  ("B04", "established pair: an occurrence at ~2 x the kept reference restarts the span", [(OCC2, "      e.ok = false; ambig = true; pairOccMs_ = nowMs; pairSinceMs_ = nowMs;\n")]),
  ("B05", "established pair: an occurrence at ~2 x the kept reference makes it a fact", [(OCC2, "      e.ok = false; ambig = true; pairOccMs_ = nowMs; pairSinceMs_ = nowMs - PAIR_FACT_MS;\n")]),
  ("B06", "ppr-1 doubled train refreshes the reference time", [(KEEP1, "      keepRef = true; refMs_ = nowMs;\n")]),
  ("B07", "ppr-1 doubled train counts as a pair occurrence", [(KEEP1, "      keepRef = true; if (pairHyp_ == 0u) { pairHyp_ = 1; pairSinceMs_ = nowMs; keptV_ = refV_; keptMs_ = refMs_; } pairOccMs_ = nowMs;\n")]),
  ("B08", "ppr 2: first-occurrence fast path keeps the previous multiplier", [(OCCV, OCCV.replace(" fastMul_ = 1.0f;", ""))]),
  ("B09", "ppr 2: pair memory also when a single train is higher", [(PAIRV, "        if (pair && ppr_ == 2u) pairV = ep.v;\n        if (pair && ep.v > cand) { cand = ep.v; candOnA = true; candPair = true; }\n")]),
  # ppr 1: a doubling of a reference set by VALID evaluations contradicts it whatever its age
  ("J01", "ppr-1 doubling judged as a step (capped age)", [(DBL1, "")]),
  ("J02", "ppr-1 doubling band from 1.7 x", [(DBL1, DBL1.replace("k >= 1.8f", "k >= 1.7f"))]),
  ("J03", "ppr-1 doubling band from 1.9 x", [(DBL1, DBL1.replace("k >= 1.8f", "k >= 1.9f"))]),
  ("J04", "ppr-1 doubling band up to 2.1 x", [(DBL1, DBL1.replace("k <= 2.2f", "k <= 2.1f"))]),
  ("J05", "ppr-1 doubling band up to 2.3 x", [(DBL1, DBL1.replace("k <= 2.2f", "k <= 2.3f"))]),
  ("J06", "doubling contradicts whatever the age also at ppr 2", [(DBL1, DBL1.replace("ppr_ == 1u && ", ""))]),
  ("J07", "doubling contradicts whatever the age at ppr 2 instead of ppr 1", [(DBL1, DBL1.replace("ppr_ == 1u", "ppr_ == 2u"))]),
  # E07 timing: a qualified engine under continuing noise is cut within 2.0 s after the crossing (P18aq); the fast
  # rule trips at the 2nd evaluation (P07c); the loss run is 1.5 s from its first LOST / NO_SIGNAL evaluation and one
  # VALID evaluation starts it again (P07d)
  ("L01", "E07 loss run 2.0 s instead of 1.5 s", [("else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;", "else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS + 500u) lossTrip_ = true;")]),
  ("L02", "fast E07 on the 4th non-VALID evaluation", [("if (lostFast_ >= 2u) lossTrip_ = true;", "if (lostFast_ >= 4u) lossTrip_ = true;")]),
  ("L03", "fast E07 on the 3rd non-VALID evaluation", [("if (lostFast_ >= 2u) lossTrip_ = true;", "if (lostFast_ >= 3u) lossTrip_ = true;")]),
  ("L04", "E07 loss run 1.6 s instead of 1.5 s", [("else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;", "else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS + 100u) lossTrip_ = true;")]),
  ("L05", "E07 loss run 1.4 s instead of 1.5 s", [("else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;", "else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS - 100u) lossTrip_ = true;")]),
  ("L06", "E07 loss run starts at the first non-VALID evaluation (STALE counted)", [("if (qualified_ && (state_ == LOST_NOISY || state_ == NO_SIGNAL)) {", "if (qualified_ && state_ != VALID) {")]),
  ("L07", "E07 loss run ends only after two consecutive VALID evaluations",
   [("  bool started_, fuelPrev_, fuel3s_, qualified_, qualRun_, lostRun_, overspeed_, lossTrip_;\n", "  bool started_, fuelPrev_, fuel3s_, qualified_, qualRun_, lostRun_, overspeed_, lossTrip_;\n  uint8_t okRun_ = 0;\n"),
    ("      if (qualified_ && (state_ == LOST_NOISY || state_ == NO_SIGNAL)) {\n", "      if (qualified_ && (state_ == LOST_NOISY || state_ == NO_SIGNAL)) {\n        okRun_ = 0;\n"),
    ("      } else lostRun_ = false;\n", "      } else { if (state_ == VALID) { if (okRun_ < 255u) okRun_++; } if (state_ != VALID || okRun_ >= 2u) lostRun_ = false; }\n")]),
  ("L08", "fast E07 only from 86 % of the limit", [("lastValid_ >= 0.85f * maxRpm_) {", "lastValid_ >= 0.86f * maxRpm_) {")]),
  ("L09", "fast E07 from 84 % of the limit", [("lastValid_ >= 0.85f * maxRpm_) {", "lastValid_ >= 0.84f * maxRpm_) {")]),
  ("L10", "evaluation every 101 ms instead of 100 ms", [("const bool doEval = (uint32_t)(nowMs - lastEvalMs_) >= EVAL_MS;", "const bool doEval = (uint32_t)(nowMs - lastEvalMs_) > EVAL_MS;")]),
  ("L11", "E07 loss run 1.599 s instead of 1.5 s", [("else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;", "else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS + 99u) lossTrip_ = true;")]),
  ("L12", "E07 loss run trips at 1.5 s (>= instead of >)", [("else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;", "else if ((uint32_t)(nowMs - lostSinceMs_) >= LOSS_MS) lossTrip_ = true;")]),
  ("L13", "fast E07 count kept over non-VALID evaluations that do not count", [("      } else lostFast_ = 0;\n", "      } else if (state_ == VALID) lostFast_ = 0;\n")]),
]

# Survivors accepted after analysis (no policy requirement distinguishes them; reason printed with the result).
ACCEPTED = {
  "V_S1": "only inside the <= 300 ms STALE hold; the value still passes the step, plausibility and trust checks",
  "P02": "the pair value is the mean pulse rate of its 9 intervals (2 pulses per neighbour sum): on a non-alternating train with "
         "consistent sums it equals the train's own rate, so such a (jittery) train is only reported PAIR/AMBIG with its true "
         "rate as the E06 value instead of NOISY (P17a: never an over-read)",
  "R03": "with >= 80 % of the window explained as 1..4 multiples of its median, >= 30 % are singles of it anyway; the value "
         "must still lie in the plausible-step envelope of the last VALID and pass the step check",
  "R04": "both rules need >= 50 % single intervals (+-15 %) and >= 80 % explained; when both fit, the window median is a "
         "single of the last period and both values are the mean of nearly the same intervals",
  "H09": "the release comes >= 700 ms after the last occurrence, so the kept reference is >= 800 ms old: 0.625..1.6 x of it "
         "is then inside the 150,000 RPM/s envelope up to a reference of ~200k RPM; the check only guards higher limits",
  "M06": "at ppr 1 the single train of a first occurrence is empty (the pair is only computed without a self-consistent "
         "train); at ppr 2 the fast path is armed by the pair value (train a, sums) whenever it is >= 85 % of the limit, "
         "and below that the E06 value is lower still (the single train is below the pair value; x 2 after a halving it is "
         "at most 1.25 x the reference, the pair >= 1.6 x), so the fast path is not armed and the train it names is unused",
  "M12": "keptMs_ is used only by the release check, which comes > 700 ms after the last occurrence: with either time the "
         "age is > 700 ms, and 0.625..1.6 x of the kept reference is then inside the 150,000 RPM/s envelope up to a "
         "reference of ~180k RPM (as H09)",
  "M14": "a measurement 1.6..2.5 x the kept reference is taken as another occurrence by the rule just before the release "
         "(keptV_ > 0 whenever a pair is established: the first occurrence needs a reference set by VALID "
         "evaluations), so the release never sees that range",
  "M16": "the released measurement passes the step check (ratio 1 to the new reference) and is VALID in the same "
         "evaluation, which sets refMs_ = now anyway",
  "K25": "the sketch calls clearTrips() only with fuel off ('ack' is refused while fuel is on), and every update() with "
         "fuel off clears the pair memory already",
  "B08": "the multiplier differs from 1 only when the single train of the same evaluation is a halving (x 2); the mutant "
         "then doubles the fast-path value of the pair sums: an earlier E06, never a later one",
  "B09": "the pair value is also kept when a single train is higher; it only trips when it is above the limit, and then the "
         "higher single train, which is the E06 value of that evaluation, is above the limit as well: an earlier E06, "
         "never a later one",
  "H19": "while a pair is established the reference is the pair value: a VALID evaluation needs a single train outside "
         "0.4..0.625 x of it and of the kept reference that did not release the pair; the next pair would then establish "
         "at once instead of after a second occurrence (no case in the burst, pair or random-signal tests reaches it)",
  "L13": "the count is then reset in fewer cases, so it is never lower than before: E07 comes at the same evaluation or "
         "earlier, never later. It differs only when a non-VALID evaluation that does not count (no edges arriving) lies "
         "between two that count; no row has that sequence",
}

TESTS = {f: open(os.path.join(HERE, f)).read() for f in ("sim.h", "edges.h", "rpm_tests.cpp", "policy_tests.cpp")}   # read once

def tree(dst, text):
  os.makedirs(os.path.join(dst, "tests/host/rpm"))
  os.makedirs(os.path.join(dst, "PROJECT_CURRENT/Firmware/ECU_ManualV1"))
  for f, body in TESTS.items():
    with open(os.path.join(dst, "tests/host/rpm", f), "w") as fh: fh.write(body)
  with open(os.path.join(dst, "PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h"), "w") as fh: fh.write(text)

def failing(out):
  ids = [l.split()[0] for l in out.splitlines() if len(l.split()) > 1 and l.split()[1] == "FAIL"]
  return ids

LIMIT = int(os.environ.get("MUTATE_TIMEOUT", "600"))
ALL = os.environ.get("MUTATE_ALL", "") == "1"
TIMING = set()   # check ids whose result depends on host speed (none: A02 counts loop work, C01 is not run here)
RUN_ENV = dict(os.environ, RPM_POLICY_SKIP_INFO="1")   # policy_tests skips its INFO-only groups (no row there can FAIL)

def run(mid, desc, edits, src, limit=LIMIT):
  try: return run1(mid, desc, edits, src, limit)
  finally: shutil.rmtree(os.path.join(TMP, mid), ignore_errors=True)

def run1(mid, desc, edits, src, limit):
  text = src
  for old, new in edits:
    if text.count(old) != 1: return (mid, desc, "INVALID", "edit matches %d times" % text.count(old))
    text = text.replace(old, new)
  d = os.path.join(TMP, mid); tree(d, text)
  t = os.path.join(d, "tests/host/rpm")
  flags = ["-std=gnu++17", "-O2", "-Wall", "-Wextra", "-Werror", "-Wshadow", "-pthread"]
  for p in ("policy_tests", "rpm_tests"):
    r = subprocess.run([CXX] + flags + ["-o", os.path.join(t, p), os.path.join(t, p + ".cpp")], capture_output=True, text=True)
    if r.returncode: return (mid, desc, "INVALID", "build: " + (r.stderr.strip().splitlines() or ["?"])[0][:120])
  killers, open_ = [], []
  for p in ("policy_tests", "rpm_tests"):
    if killers and not ALL: break
    try:
      r = subprocess.run([os.path.join(t, p), "1"], capture_output=True, text=True, timeout=limit, env=RUN_ENV)
      ids = failing(r.stdout)
      if r.returncode and not ids: ids = ["%s exit %d" % (p, r.returncode)]
      killers += [i for i in ids if i not in TIMING]
      open_ += [i + " (timing)" for i in ids if i in TIMING]
    except subprocess.TimeoutExpired:
      open_.append(p + " time limit %d s" % limit)
  if killers: return (mid, desc, "KILLED", " ".join(killers))
  if open_: return (mid, desc, "INCONCLUSIVE", " ".join(open_))
  return (mid, desc, "SURVIVED", "")

src = open(HEADER).read()
sel = sys.argv[1:]
todo = [m for m in M if not sel or m[0] in sel]
base = run("BASE", "unmodified header", [], src)
if base[2] != "SURVIVED":
  print("baseline does not pass: %s" % base[3]); sys.exit(2)
jobs = max(1, int(os.environ.get("MUTATE_JOBS", "0")) or os.cpu_count() or 1)
with cf.ThreadPoolExecutor(jobs) as ex:
  res = list(ex.map(lambda m: run(m[0], m[1], m[2], src), todo))
edits = {m[0]: m[2] for m in todo}
for i, (mid, desc, st, why) in enumerate(res):          # undecided runs again, one at a time, 3 x the time limit
  if st == "INCONCLUSIVE":
    r = run(mid, desc, edits[mid], src, 3 * LIMIT)
    res[i] = (mid, desc, r[2], r[3] + " (re-run alone; first run: %s)" % why)
res = [(m, d, "ACCEPTED", ACCEPTED[m]) if st == "SURVIVED" and m in ACCEPTED else (m, d, st, w) for m, d, st, w in res]
print("%-7s %-12s %-62s %s" % ("ID", "RESULT", "MUTANT", "FAILING CHECKS"))
for mid, desc, st, why in res: print("%-7s %-12s %-62s %s" % (mid, st, desc, why))
n = {x: sum(1 for r in res if r[2] == x) for x in ("KILLED", "SURVIVED", "ACCEPTED", "INVALID", "INCONCLUSIVE")}
print("\n%d mutants: %d killed, %d survived, %d accepted survivors, %d invalid, %d inconclusive" % (len(res), n["KILLED"], n["SURVIVED"], n["ACCEPTED"], n["INVALID"], n["INCONCLUSIVE"]))
sys.exit(1 if n["SURVIVED"] or n["INVALID"] or n["INCONCLUSIVE"] else 0)
PYEOF
exit "$rc"
