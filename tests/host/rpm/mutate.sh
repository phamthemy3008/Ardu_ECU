#!/usr/bin/env bash
# Mutation check for RpmV2.h (not run by run.sh; takes several minutes).
# Each mutant is one seeded defect (exact text edits of the header). For every mutant the host tests (rpm_tests and
# policy_tests) are rebuilt against the mutated header in a temporary directory and run; a mutant is KILLED when a
# test fails (or times out), SURVIVED when everything passes, INVALID when the edit no longer matches or does not build.
# Usage: tests/host/rpm/mutate.sh [mutant-id ...]      (default: all)
# Exit status: 1 if any mutant not listed in ACCEPTED SURVIVED, or any is INVALID; 2 if the unmodified header fails.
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
RESET_OFF = "lostFast_ = 0; osWin_ = 0; osFast_ = 0; fuel3s_ = false; }"
# id, description, [(old, new), ...]   (every old text must occur exactly once)
M = [
  # reviewers' surviving mutants, adapted to this header
  ("F3", "fast path not gated by fuelOn (all gates)", [("if (!(fuelOn && fastArmed_)) { osFast_ = 0; return; }", "(void)fuelOn; if (!(fastArmed_)) { osFast_ = 0; return; }"),
                                                       ("if (fuelOn && fastArmed_) buildTrains(nowUs, 0u, false);", "if (fastArmed_) buildTrains(nowUs, 0u, false);"),
                                                       (RESET_OFF, "lostFast_ = 0; osWin_ = 0; fuel3s_ = false; }")]),
  ("W2", "window path not gated by fuelOn (both gates)", [("if (fuelOn && e06v_ > 0.0f) {", "if (e06v_ > 0.0f) {"),
                                                          (RESET_OFF, "lostFast_ = 0; osFast_ = 0; fuel3s_ = false; }")]),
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
  ("N08", "down-step (0.4..0.625 x) not flagged", [("if (ratio >= 0.40f && ratio <= 0.625f) {", "if (ratio >= 0.40f && ratio <= 0.0f) {")]),
  ("N09", "E06 not on the higher candidate", [("    else if (!stormed && cand > 0.0f) {\n      e06v_ = mul * cand;", "    else if (false && !stormed && cand > 0.0f) {\n      e06v_ = mul * cand;")]),
  ("N10", "no x2 after a halving", [("{ e.ok = false; ambig = true; mul = 2.0f; shape_ = SH_STEP; }", "{ e.ok = false; ambig = true; mul = 1.0f; shape_ = SH_STEP; }")]),
  ("N11", "fast E07 rule disabled", [("if (lostFast_ >= 2u) lossTrip_ = true;", "if (lostFast_ >= 200u) lossTrip_ = true;")]),
  ("N12", "fast E07 on a single evaluation", [("if (lostFast_ >= 2u) lossTrip_ = true;", "if (lostFast_ >= 1u) lossTrip_ = true;")]),
  ("N13", "fast E07 from 30 % of the limit", [("lastValid_ >= 0.85f * maxRpm_) {", "lastValid_ >= 0.30f * maxRpm_) {")]),
  ("N14", "storm guard disabled", [("STORM_EDGES_PS = 60000;", "STORM_EDGES_PS = 6000000;")]),
  ("N15", "storm guard at 20k edges/s", [("STORM_EDGES_PS = 60000;", "STORM_EDGES_PS = 20000;")]),
  ("N16", "interrupt never re-enabled after a storm", [("    if (irqOff_) { RPMV2_IRQ_ENABLE(); irqOff_ = false; }\n", "    if (false) { RPMV2_IRQ_ENABLE(); irqOff_ = false; }\n")]),
  ("N17", "no neutral hold for the qualification run", [("} else if (!(state_ != VALID && edgesGo && qualRun_ && (uint32_t)(nowMs - qualLastMs_) <= HOLD_MS)) qualRun_ = false;", "} else qualRun_ = false;")]),
  ("N18", "no neutral hold for the E06 window count", [("} else if (!(fuelOn && edgesGo && osWin_ && (uint32_t)(nowMs - osWinMs_) <= HOLD_MS)) osWin_ = 0;", "} else osWin_ = 0;")]),
  ("N19", "DUTY rule disabled", [("if (fa.good * 100u >= 80u * nA) return SH_DUTY;", "if (fa.good * 100u >= 800u * nA) return SH_DUTY;")]),
  ("N20", "re-lock disabled", [("const bool anchor = haveAnchor_ &&", "const bool anchor = false && haveAnchor_ &&")]),
  ("N21", "trust kept without the plausibility check", [("const bool fresh = !(anchor && plausibleStep(e.v, lastValid_, nowMs - lastValidMs_));", "const bool fresh = !anchor;")]),
  ("N22", "implausible ~2x up-step accepted", [("else if (e.ok && ratio >= 1.6f && ratio <= 2.5f &&", "else if (e.ok && ratio >= 1.6f && ratio <= 0.0f &&")]),
  ("N23", "ambiguous evaluations never extend the step reference", [("else if (ambig_ && !upStep && e06v_ > 0.0f && (chain_ || !refLive)) {", "else if (ambig_ && !upStep && e06v_ < 0.0f && (chain_ || !refLive)) {")]),
  ("N24", "ppr-1 width alternation ignored", [("return a * 10u >= b * 13u || b * 10u >= a * 13u;", "return a * 10u >= b * 130u && b * 10u >= a * 130u;")]),
  ("N25", "relative floor not capped by the run lengths", [("        rel = capRuns(act, nAct < 32u ? nAct : 32u, minLen, rel);\n        rel = capRuns(ina, nIna < 32u ? nIna : 32u, minLen, rel);\n", "        (void)minLen; (void)act; (void)ina;\n")]),
  ("N26", "relative floor from the median instead of the 80th percentile", [("uint32_t rel = d[(4u * n) / 5u] / 5u;", "uint32_t rel = d[n / 2u] / 5u;")]),
  ("N27", "fast path ignores the x2 multiplier", [("rpmFast_ = fastMul_ * (float)(60000000.0", "rpmFast_ = (float)(60000000.0")]),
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
]

# Survivors accepted after analysis (no policy requirement distinguishes them; reason printed with the result).
ACCEPTED = {
  "V_S1": "only inside the <= 300 ms STALE hold; the value still passes the step, plausibility and trust checks",
}

def tree(dst, text):
  os.makedirs(os.path.join(dst, "tests/host/rpm"))
  os.makedirs(os.path.join(dst, "PROJECT_CURRENT/Firmware/ECU_ManualV1"))
  for f in ("sim.h", "edges.h", "rpm_tests.cpp", "policy_tests.cpp"):
    shutil.copy(os.path.join(HERE, f), os.path.join(dst, "tests/host/rpm", f))
  with open(os.path.join(dst, "PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h"), "w") as fh: fh.write(text)

def failing(out):
  ids = [l.split()[0] for l in out.splitlines() if len(l.split()) > 1 and l.split()[1] == "FAIL"]
  return ids

def run(mid, desc, edits, src):
  try: return run1(mid, desc, edits, src)
  finally: shutil.rmtree(os.path.join(TMP, mid), ignore_errors=True)

def run1(mid, desc, edits, src):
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
  killers = []
  for p in ("policy_tests", "rpm_tests"):
    try:
      r = subprocess.run([os.path.join(t, p), "1"], capture_output=True, text=True, timeout=600)
      ids = failing(r.stdout)
      if r.returncode and not ids: ids = ["%s exit %d" % (p, r.returncode)]
      killers += ids
    except subprocess.TimeoutExpired:
      killers.append(p + " timeout")
  return (mid, desc, "KILLED" if killers else "SURVIVED", " ".join(killers))

src = open(HEADER).read()
sel = sys.argv[1:]
todo = [m for m in M if not sel or m[0] in sel]
base = run("BASE", "unmodified header", [], src)
if base[2] != "SURVIVED":
  print("baseline does not pass: %s" % base[3]); sys.exit(2)
jobs = max(1, os.cpu_count() or 1)
with cf.ThreadPoolExecutor(jobs) as ex:
  res = list(ex.map(lambda m: run(m[0], m[1], m[2], src), todo))
res = [(m, d, "ACCEPTED", ACCEPTED[m]) if st == "SURVIVED" and m in ACCEPTED else (m, d, st, w) for m, d, st, w in res]
print("%-6s %-9s %-62s %s" % ("ID", "RESULT", "MUTANT", "FAILING CHECKS"))
for mid, desc, st, why in res: print("%-6s %-9s %-62s %s" % (mid, st, desc, why))
n = {x: sum(1 for r in res if r[2] == x) for x in ("KILLED", "SURVIVED", "ACCEPTED", "INVALID")}
print("\n%d mutants: %d killed, %d survived, %d accepted survivors, %d invalid" % (len(res), n["KILLED"], n["SURVIVED"], n["ACCEPTED"], n["INVALID"]))
sys.exit(1 if n["SURVIVED"] or n["INVALID"] else 0)
PYEOF
exit "$rc"
