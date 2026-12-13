// Host tests for PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h (see run.sh).
//  R01..R12  RPM regression scenarios (ramp, reset, dropout, start, crank, PWM spikes, dead sensor, coast-down,
//            excursion, starter-field harmonic), checked against RpmV2
//  V1..V4    field-derived scenarios (startramp, fieldnoise, weakcrank, broadband comparator noise at idle)
//  A01..     additional checks (noise/fast path, edge storm, E06 sweep, wraps, dropout timing, E07/W07, accuracy,
//            clamp rule, polarity, ppr 2, power-up, statistics reset, blackout, sparse noise)
//  K02       phantom tone at rest: shown but untrusted
//  INFO rows document known limits (they never fail the run).
#include "sim.h"

#include <atomic>
#include <cstdarg>
#include <mutex>
#include <string>
#include <thread>

enum Status { PASS, FAIL, INFO };
struct Check { std::string id, name; Status st; std::string detail; };
struct TestOut { std::vector<Check> checks; std::vector<std::string> notes; };

static std::string fmt(const char* f, ...) {
  char buf[512];
  va_list ap; va_start(ap, f); vsnprintf(buf, sizeof buf, f, ap); va_end(ap);
  return buf;
}
static void check(TestOut& o, const std::string& id, const std::string& name, bool ok, const std::string& d) {
  o.checks.push_back({id, name, ok ? PASS : FAIL, d});
}
static void info(TestOut& o, const std::string& id, const std::string& name, const std::string& d) {
  o.checks.push_back({id, name, INFO, d});
}
static Ctl fuelOn(double) { Ctl k; k.fuel = true; return k; }
static Ctl allOff(double) { return Ctl(); }

// ------------------------------------------------------------------------------------------------------------
// R01/R02: ramp 10k -> 200k at 30k RPM/s on fuel, limit 152k (ppr 1 and 2)
static void tRamp(TestOut& o) {
  for (int ppr : {1, 2}) {
    RpmV2 r; r.configure((uint8_t)ppr, 40, 152000.0f, true);
    SigCfg c; c.ppr = ppr;
    const double T1 = 1.0 + 190000.0 / 30000.0, tCross = 1.0 + 142000.0 / 30000.0;
    auto rpmOf = [&](double t) { return rampv(t, 1.0, T1, 10000, 200000); };
    Result R = simulate(r, c, T1 + 3.0, rpmOf, fuelOn);
    const double atTrip = R.firstE06 >= 0 ? rpmOf(R.firstE06) : 0;
    check(o, ppr == 1 ? "R01" : "R01b", fmt("over-speed trip at 152k, ramp 30k RPM/s to 200k (ppr %d)", ppr),
          R.firstE06 >= 0 && atTrip <= 152000 * 1.03 && atTrip >= 152000,
          fmt("trip at true %.0f, %.0f ms after crossing, E06 RPM=%.0f", atTrip, (R.firstE06 - tCross) * 1e3, R.e06Rpm));
    int n = 0, nv = 0, bad = 0;
    for (const Row& w : R.rows) if (w.truth >= 100000) { n++; if (w.st == RpmV2::VALID) { nv++; if (w.rpm <= 0.9 * w.truth) bad++; } }
    check(o, ppr == 1 ? "R02" : "R02b", fmt("reading tracks 100k..200k, >90 %% of true (ppr %d)", ppr),
          bad == 0 && nv >= 0.9 * n, fmt("VALID %d/%d rows, low %d", nv, n, bad));
  }
}

// R03: statistics reset and full reset at 100k
static void tReset(TestOut& o) {
  const double tAt = 0.5 + 90000.0 / 30000.0, tR = 4.5;
  auto rpmOf = [&](double t) { return rampv(t, 0.5, tAt, 10000, 100000); };
  {
    RpmV2 r; SigCfg c; bool done = false; uint32_t pulsesAfter = 0;
    Result R = simulate(r, c, tR + 3.0, rpmOf, fuelOn, [&](double t, RpmV2& x) {
      if (!done && t >= tR) { done = true; x.resetStats(); }
      if (t >= tR + 2.0 - 1e-9 && t < tR + 2.0005) pulsesAfter = x.pulseCount();
    });
    const bool ok = allRows(R, [&](const Row& w) { return w.t < tR || (w.st == RpmV2::VALID && within(w.rpm, 100000, 0.02)); });
    check(o, "R03", "resetStats() at 100k: validity untouched, value kept", ok && within(pulsesAfter, 2.0 * 100000 / 60, 0.02),
          fmt("all rows after reset VALID within 2 %%; pulses counted in 2 s after reset %u (expect %.0f)", pulsesAfter, 2.0 * 100000 / 60));
  }
  {
    RpmV2 r; SigCfg c; bool done = false;
    Result R = simulate(r, c, tR + 3.0, rpmOf, fuelOn, [&](double t, RpmV2& x) { if (!done && t >= tR) { done = true; x.reset(); } });
    double back = -1;
    for (const Row& w : R.rows) if (w.t > tR && w.st == RpmV2::VALID) { back = w.t - tR; break; }
    check(o, "R03b", "reset() at 100k (config change/reboot): re-acquires", back >= 0 && back <= 0.25 && R.rows.back().st == RpmV2::VALID &&
          within(R.rows.back().rpm, 100000, 0.02), fmt("VALID again %.0f ms after reset, end %.0f", back * 1e3, R.rows.back().rpm));
  }
}

// R04/R05: 1.5 s dropout at 60k
static void tDropout15(TestOut& o) {
  RpmV2 r; SigCfg c;
  const double tAt = 0.5 + 50000.0 / 30000.0, tD = tAt + 1.0, d = 1.5;
  auto rpmOf = [&](double t) { return rampv(t, 0.5, tAt, 10000, 60000); };
  Result R = simulate(r, c, tD + d + 2.0, rpmOf, [&](double t) { Ctl k; k.fuel = true; k.sensor = !(t >= tD && t < tD + d); return k; });
  const Row& L = R.rows.back();
  check(o, "R04", "recovers after 1.5 s signal dropout at 60k", L.st == RpmV2::VALID && within(L.rpm, 60000, 0.02), fmt("end %.0f", L.rpm));
  const bool flagged = allRows(R, [&](const Row& w) { return !(w.t >= tD + 0.45 && w.t < tD + d) || (w.st != RpmV2::VALID && w.rpm == 0.0f); });
  check(o, "R05", "signal loss flagged during the dropout (not VALID, rpm 0)", flagged, "rows tD+0.45 s .. end of dropout");
}

// R06: fast starter-assisted start (crank 6k, 30k RPM/s, cut 30k, idle 45k)
static Result startRun(double rate, double sigma, double fc, unsigned seed, double rampOffS) {
  RpmV2 r; SigCfg c; c.sigma = sigma; c.noiseFc = fc; c.seed = seed;
  const double crank = 6000, cut = 30000, idle = 45000, tLo = 3.0;
  const double tCut = tLo + (cut - crank) / rate, tIdle = tLo + (idle - crank) / rate;
  auto rpmOf = [&](double t) { return t < tLo ? rampv(t, 0, 1.5, 0, crank) : std::min(idle, crank + (t - tLo) * rate); };
  return simulate(r, c, tIdle + 4.0, rpmOf, [&](double t) {
    Ctl k; k.starterField = t < tCut + rampOffS; k.fuel = t >= tLo; return k; });
}
static void tStart(TestOut& o) {
  Result R = startRun(30000, 0, 2500, 1, 0.0);
  const Row& L = R.rows.back();
  check(o, "R06", "30k RPM/s starter-assisted spool reads idle 45k at the end", L.st == RpmV2::VALID && within(L.rpm, 45000, 0.03),
        fmt("end %.0f", L.rpm));
}

// R07/R08: cranking 4k @1500 us, stall at 12 s
static void tCrank(TestOut& o) {
  RpmV2 r; SigCfg c; const double tEv = 12.0, crank = 4000;
  auto rpmOf = [&](double t) { return t >= tEv ? std::max(0.0, crank - crank * (t - tEv) / 0.2) : rampv(t, 0, 1, 0, crank); };
  Result R = simulate(r, c, tEv + 6.0, rpmOf, [&](double t) { Ctl k; k.starterField = !(t >= tEv + 0.2); return k; });
  const int over = countRows(R, [&](const Row& w) {
    return w.t > 0.3 && w.t < 11.9 && w.st == RpmV2::VALID && w.rpm > 1.3 * std::max(w.truth, 500.0); });
  check(o, "R07", "cranking 4k: no VALID value > 1.3x truth", over == 0, fmt("%d rows over", over));
  const bool ok = allRows(R, [&](const Row& w) { return w.t < 12.7 || w.st != RpmV2::VALID || w.rpm < 800; });
  check(o, "R08", "starter stall (PWM unchanged): <800 or not VALID from +0.7 s", ok, fmt("end state %d rpm %.0f", (int)R.rows.back().st, R.rows.back().rpm));
}

// R09: ESC PWM spikes 5 % at 16 kHz while cranking 4k (fw-rpm-4)
static void tPwmSpikes(TestOut& o) {
  RpmV2 r; SigCfg c; c.pwmAmp = 0.05; c.sigma = 0.05; c.noiseFc = 1200;
  Result R = simulate(r, c, 12.0, [](double t) { return rampv(t, 0, 1, 0, 4000); }, [](double) { Ctl k; k.starterField = true; return k; });
  int n = 0, nv = 0, bad = 0;
  for (const Row& w : R.rows) if (w.t > 6) { n++; if (w.st == RpmV2::VALID) { nv++; if (!within(w.rpm, 4000, 0.05)) bad++; } }
  check(o, "R09", "ESC PWM spikes (5 %, 16 kHz): VALID within 5 % of 4k, >80 % VALID", bad == 0 && nv > 0.8 * n,
        fmt("VALID %d/%d, off %d", nv, n, bad));
}

// R10: dead sensor (noise only) at 60k for 6 s
static void tDeadSensor(TestOut& o) {
  RpmV2 r; SigCfg c; c.sigma = 0.05; c.noiseFc = 1200;
  const double tAt = 0.5 + 50000.0 / 30000.0, tD = tAt + 1.0, d = 6.0;
  Result R = simulate(r, c, tD + d + 1.0, [&](double t) { return rampv(t, 0.5, tAt, 10000, 60000); },
                      [&](double t) { Ctl k; k.fuel = true; k.sensor = !(t >= tD && t < tD + d); return k; });
  const int bad = countRows(R, [&](const Row& w) { return w.t >= 3.7 && w.t <= 9.0 && w.st == RpmV2::VALID; });
  const int lost = countRows(R, [&](const Row& w) { return w.t >= 3.7 && w.t <= 9.0 && w.st == RpmV2::LOST_NOISY; });
  check(o, "R10", "dead sensor (noise only) flagged as lost", bad == 0, fmt("VALID rows %d, LOST_NOISY rows %d", bad, lost));
}

// R11: coast-down into low-rate rest noise (~280 edges/s)
static void tCoast(TestOut& o) {
  RpmV2 r; SigCfg c; c.sigma = 0.05; c.noiseFc = 500;
  const double tri = 0.2 + 5000.0 / 30000.0, tOff = tri + 1.0, tStop = tOff + 15000.0 / 3000.0;
  Result R = simulate(r, c, tStop + 6.0, [&](double t) {
    return t < tOff ? rampv(t, 0.2, tri, 10000, 15000) : std::max(0.0, 15000 - (t - tOff) * 3000); },
    [&](double t) { Ctl k; k.fuel = t < tOff; return k; });
  const bool ok = allRows(R, [](const Row& w) { return w.t <= 8.5 || w.st != RpmV2::VALID || w.rpm < 500; });
  check(o, "R11", "stopped engine after coast-down: <500 or not VALID", ok, fmt("end state %d", (int)R.rows.back().st));
}

// R12: excursion 100k -> 145k -> 100k (limit 160k)
static void tExcursion(TestOut& o) {
  RpmV2 r; SigCfg c;
  const double tri = 0.2 + 90000.0 / 30000.0, t1 = tri + 1.0, t2 = t1 + 45000.0 / 30000.0, t3 = t2 + 1.0, t4 = t3 + 45000.0 / 30000.0;
  Result R = simulate(r, c, t4 + 4.0, [&](double t) {
    return t < tri ? rampv(t, 0.2, tri, 10000, 100000) : (t < t2 ? rampv(t, t1, t2, 100000, 145000) : rampv(t, t3, t4, 145000, 100000)); }, fuelOn);
  const Row& L = R.rows.back();
  int peakValid = countRows(R, [&](const Row& w) { return w.t > t2 + 0.2 && w.t < t3 && w.st == RpmV2::VALID && within(w.rpm, 145000, 0.01); });
  check(o, "R12", "reading back after a 145k excursion, no trip below the limit",
        L.st == RpmV2::VALID && within(L.rpm, 100000, 0.02) && R.firstE06 < 0 && peakValid >= 70,
        fmt("end %.0f, VALID at 145k %d/80 rows, E06 %s", L.rpm, peakValid, R.firstE06 < 0 ? "none" : "TRIPPED"));
}

// K01 (INFO): strong starter field N=7 aS=1.5 - timing cannot tell it from the shaft
static void tHarmonicLimit(TestOut& o) {
  RpmV2 r; SigCfg c; c.N = 7; c.aS = 1.5; c.sigma = 0.05; c.noiseFc = 1200;
  Result R = simulate(r, c, 12.0, [](double t) { return rampv(t, 0, 1, 0, 4000); }, [](double) { Ctl k; k.starterField = true; return k; });
  int n = 0, nv = 0, wrong = 0; double mx = 0;
  for (const Row& w : R.rows) if (w.t > 6) { n++; if (w.st == RpmV2::VALID) { nv++; if (!within(w.rpm, 4000, 0.2)) { wrong++; mx = std::max(mx, (double)w.rpm); } } }
  info(o, "K01", "[known limit] starter field N=7 aS=1.5 at 4k crank",
       fmt("VALID %d/%d rows, wrong %d (max %.0f) - needs starter-off check / hardware fix", nv, n, wrong, mx));
}

// ------------------------------------------------------------------------------------------------------------
// V1 startramp: starter-assisted spools at 10k..30k RPM/s, starter field kept 1 s after the cut (ramp-down)
static void tStartRamp(TestOut& o) {
  struct Case { double rate, sigma, fc; } cases[] = {{10000, 0, 2500}, {17000, 0, 2500}, {18000, 0, 2500}, {20000, 0, 2500},
                                                     {30000, 0, 2500}, {12000, 0.05, 4000}, {17000, 0.05, 4000}, {20000, 0.05, 4000}};
  std::string d; bool ok = true;
  for (const Case& k : cases) {
    Result R = startRun(k.rate, k.sigma, k.fc, 3, 1.0);
    const Row& L = R.rows.back();
    const bool g = L.st == RpmV2::VALID && within(L.rpm, 45000, 0.03);
    ok = ok && g;
    d += fmt("%s%.0fk%s:%.0f", d.empty() ? "" : " ", k.rate / 1000, k.sigma > 0 ? "n" : "", L.rpm);
  }
  check(o, "V1", "startramp 10..30k RPM/s (+noise fc4000): reads 45k at idle", ok, d);
}

// V2 fieldnoise: sensor absent, pump on, 3.4-4.1k random rising edges/s
static void tFieldNoise(TestOut& o) {
  std::string d; bool ok = true; double rateMin = 1e9, rateMax = 0;
  for (double fc : {5000.0, 5500.0, 6000.0}) {
    for (unsigned seed : {1u, 2u}) {
      RpmV2 r; r.configure(1, 40, 152000.0f, true);
      SigCfg c; c.sigma = 0.05; c.noiseFc = fc; c.seed = seed;
      Result R = simulate(r, c, 40.0, [](double) { return 0.0; }, [](double) { Ctl k; k.fuel = true; k.sensor = false; return k; });
      const double rate = R.rising / R.T;
      rateMin = std::min(rateMin, rate); rateMax = std::max(rateMax, rate);
      const int valid = countRows(R, [](const Row& w) { return w.st == RpmV2::VALID; });
      const int armed = countRows(R, [](const Row& w) { return w.fast > 0; });
      const bool g = valid == 0 && armed == 0 && R.firstE06 < 0 && R.firstE07 < 0 && !R.w07.empty();
      ok = ok && g;
      if (!g) d += fmt("[fc%.0f s%u: VALID %d armed %d E06 %.2f E07 %.2f W07 %zu] ", fc, seed, valid, armed, R.firstE06, R.firstE07, R.w07.size());
    }
  }
  check(o, "V2", "fieldnoise 3.4-4.1k edges/s, pump on, 6 x 40 s: no VALID, fast path never armed, no trip",
        ok && rateMin >= 3200 && rateMax <= 4400, d + fmt("rising edges/s %.0f..%.0f; W07 warnings emitted", rateMin, rateMax));
  o.notes.push_back(fmt("V2 fieldnoise: rising edges/s %.0f..%.0f (CHANGE edges x2), 240 s exposure: 0 VALID, 0 trips", rateMin, rateMax));
}

// V3 weakcrank: weak cranking signal + field-rate noise, pump on
static void tWeakCrank(TestOut& o) {
  std::string d; bool ok = true;
  for (double amp : {0.1, 0.2, 0.3}) {
    RpmV2 r; SigCfg c; c.sigma = 0.05 / amp; c.noiseFc = 5000;
    Result R = simulate(r, c, 15.0, [](double t) { return rampv(t, 0, 1.0, 0, 5000); }, [](double) { Ctl k; k.fuel = true; return k; });
    const int valid = countRows(R, [](const Row& w) { return w.st == RpmV2::VALID; });
    // wrong = not the shaft speed of the last 250 ms (8-period average + 100 ms hold lag a 150 %/s crank ramp; a clean
    // signal shows the same lag)
    const int wrong = countRows(R, [](const Row& w) {
      if (w.st != RpmV2::VALID) return false;
      for (double l = 0; l <= 0.25; l += 0.01) if (within(w.rpm, rampv(w.t - l, 0, 1.0, 0, 5000), 0.15)) return false;
      return true;
    });
    ok = ok && wrong == 0 && R.firstE06 < 0 && R.firstE07 < 0;
    d += fmt("amp%.1f: VALID %d/%zu wrong %d; ", amp, valid, R.rows.size(), wrong);
  }
  check(o, "V3", "weakcrank 5k (amp 0.1-0.3, noise fc5000): no trip, no wrong VALID", ok, d);
}

// V4 broadband comparator noise (corner 100 kHz) at idle 42k, ppr 1 floor 40, start with the starter, fuel from 1 s:
// regression baseline of the VALID share (sigma 0.2: every row; sigma 0.3: at least 100/120/120 of 150 rows for
// seeds 1/2/3), never a wrong VALID, no trip, qualified
static void broadband(TestOut& o, const char* id, double sigma, const int (&minValid)[3]) {
  std::string d; bool ok = true;
  for (unsigned seed : {1u, 2u, 3u}) {
    RpmV2 r; r.configure(1, 40, 160000.0f, true);
    SigCfg c; c.sigma = sigma; c.noiseFc = 100000; c.seed = seed; c.hyst = 0.01;
    Result R = simulate(r, c, 6.0,
                        [](double t) { return t < 1 ? 5000 + 5000 * t : t < 3 ? rampv(t, 1, 3, 10000, 42000) : 42000.0; },
                        [](double t) { Ctl k; k.fuel = t >= 1.0; k.drive = t < 1.5; return k; });
    int valid = 0, n = 0, wrong = 0;
    for (const Row& w : R.rows) {
      if (w.t < 3.5 || w.t >= 5.0) continue;
      n++;
      if (w.st == RpmV2::VALID) { valid++; if (std::fabs(w.rpm - w.truth) > 0.05 * w.truth) wrong++; }
    }
    const bool g = n == 150 && valid >= minValid[seed - 1] && wrong == 0 && R.firstE06 < 0 && R.firstE07 < 0 && R.firstQual > 0;
    ok = ok && g;
    d += fmt("seed %u: VALID %d/%d (baseline %d) wrong %d qualified %.2f; ", seed, valid, n, minValid[seed - 1], wrong, R.firstQual);
  }
  check(o, id, fmt("broadband comparator noise (100 kHz, sigma %.1f) at idle 42k: VALID share not below the baseline, never wrong, no trip", sigma), ok, d);
}
static void tBroadband02(TestOut& o) { static const int b[3] = {150, 150, 150}; broadband(o, "V4a", 0.2, b); }
static void tBroadband03(TestOut& o) { static const int b[3] = {100, 120, 120}; broadband(o, "V4b", 0.3, b); }

// ------------------------------------------------------------------------------------------------------------
// A01 fast path is armed only from VALID near the limit (synthetic edges)
static void tFastArming(TestOut& o) {
  // (a) LOST state + a burst of 12 perfectly regular pulses at 200k RPM (300 us) -> must not trip
  {
    RpmV2 r; r.configure(1, 40, 152000.0f, true);
    uint32_t t = 0; bool lvl = false; std::mt19937 rng(7); std::uniform_int_distribution<uint32_t> gap(45, 400);
    uint32_t nextMs = 0; bool tripped = false; int validEv = 0;
    for (int ms = 0; ms < 3000; ms++) {
      const uint32_t end = (uint32_t)ms * 1000u + 1000u;
      const bool burst = (ms % 100) >= 50 && (ms % 100) < 90;        // 40 ms regular burst between evaluations
      while (t < end) {
        t += burst ? 150u : gap(rng);
        lvl = !lvl; r.onEdge(lvl, t);
      }
      r.update(nextMs, end, true); nextMs++;
      if (r.overspeedTrip()) tripped = true;
      if (r.state() == RpmV2::VALID) validEv++;
    }
    check(o, "A01a", "fast path not armed while not VALID (noise + regular 200k bursts)", !tripped && validEv == 0,
          fmt("trip %d, VALID ms %d", (int)tripped, validEv));
  }
  // (b) positive control: VALID at 150k (>= 85 % of 152k), then a sudden 160k segment -> fast trip within ~30-40 ms
  {
    RpmV2 r; r.configure(1, 40, 152000.0f, true);
    uint32_t t = 0; bool lvl = false; int tripMs = -1;
    for (int ms = 0; ms < 2000; ms++) {
      const uint32_t end = (uint32_t)ms * 1000u + 1000u;
      const uint32_t half = ms < 1500 ? 200u : 187u;                // 150k -> 160.4k
      while (t + half <= end) { t += half; lvl = !lvl; r.onEdge(lvl, t); }
      r.update((uint32_t)ms + 1u, end, true);
      if (r.overspeedTrip() && tripMs < 0) tripMs = ms;
    }
    check(o, "A01b", "fast path trips from VALID >= 85 % of the limit", tripMs >= 1500 && tripMs <= 1545,
          fmt("trip %d ms after the step (E06 RPM %.0f)", tripMs - 1500, r.tripRpm()));
  }
}

// A02 edge storm 50k edges/s (periodic and random), floors 20/40 us, ppr 1/2. The cost of update() is checked as loop
// work (RPMV2_COST: records copied and scanned, intervals, sort steps), independent of host speed and load; the host
// CPU time is information only. Structural bound of one call: snapshot 256 + trains 3 x 256 (twice when the fast path
// runs) + relative floor ~1,700 + classify ~2,800 + fits and medians ~2,900 = about 9,500 units.
static constexpr uint64_t UPDATE_COST_BUDGET = 12000;
static void tStorm(TestOut& o) {
  std::string d; bool ok = true; double worstNs = 0; uint64_t worstCost = 0;
  for (bool periodic : {true, false}) for (uint32_t floorUs : {20u, 40u}) for (int ppr : {1, 2}) {
    RpmV2 r; r.configure((uint8_t)ppr, floorUs, 250000.0f, true);
    SigCfg c; c.stormEdgesPerSec = 50000; c.stormPeriodic = periodic; c.seed = 11;
    Result R = simulate(r, c, 3.0, [](double) { return 0.0; }, [](double) { Ctl k; k.fuel = true; k.sensor = false; k.storm = true; return k; },
                        nullptr, true);
    const int valid = countRows(R, [](const Row& w) { return w.st == RpmV2::VALID; });
    worstNs = std::max(worstNs, R.maxUpdateNs);
    worstCost = std::max(worstCost, R.maxUpdateCost);
    const bool g = valid == 0 && R.firstE06 < 0 && R.csErrors == 0;
    ok = ok && g;
    if (!g) d += fmt("[%s f%u p%d VALID %d E06 %.2f] ", periodic ? "per" : "rnd", floorUs, ppr, valid, R.firstE06);
    o.notes.push_back(fmt("A02 storm %s floor %u ppr %d: ISR calls %ld in 3 s, REDGE %u, state %s, max update() %llu units, %.1f us host CPU",
                          periodic ? "periodic" : "random", floorUs, ppr, R.isrCalls, R.rows.back().edgesPs,
                          r.sigName(), (unsigned long long)R.maxUpdateCost, R.maxUpdateNs / 1000));
  }
  check(o, "A02", fmt("edge storm 50k edges/s: never VALID, no trip, update() loop work <= %llu units", (unsigned long long)UPDATE_COST_BUDGET),
        ok && worstCost > 0 && worstCost <= UPDATE_COST_BUDGET,
        d + fmt("max update() %llu units (host CPU %.1f us, information only)", (unsigned long long)worstCost, worstNs / 1000));
}

// A03 E06 reachability sweep: limit x ppr, ramp through the limit / steady 3 % below
static void tE06Sweep(TestOut& o) {
  std::string d; bool ok = true; double worstDelay = 0; int n = 0;
  for (double L : {5000.0, 20000.0, 60000.0, 120000.0, 160000.0, 250000.0}) for (int ppr : {1, 2}) {
    {
      RpmV2 r; r.configure((uint8_t)ppr, 40, (float)L, true);
      SigCfg c; c.ppr = ppr; c.sigma = 0.02; c.noiseFc = 2500; c.seed = 5;
      const double rate = std::min(30000.0, 0.3 * L), t0 = 1.5, t1 = t0 + 0.4 * L / rate, tCross = t0 + 0.2 * L / rate;
      Result R = simulate(r, c, t1 + 1.0, [&](double t) { return rampv(t, t0, t1, 0.8 * L, 1.2 * L); }, fuelOn);
      const double delay = R.firstE06 - tCross;
      const bool g = R.firstE06 >= 0 && delay >= 0 && delay <= 0.30;
      ok = ok && g; n++;
      worstDelay = std::max(worstDelay, delay);
      o.notes.push_back(fmt("A03 limit %6.0f ppr %d ramp %5.0f RPM/s: trip %3.0f ms after crossing (E06 RPM=%.0f)", L, ppr, rate, delay * 1e3, R.e06Rpm));
      if (!g) d += fmt("[L%.0f p%d trip %.3f] ", L, ppr, delay);
    }
    {
      RpmV2 r; r.configure((uint8_t)ppr, 40, (float)L, true);
      SigCfg c; c.ppr = ppr; c.sigma = 0.05; c.noiseFc = 1200; c.seed = 6;
      Result R = simulate(r, c, 6.0, [&](double) { return 0.97 * L; }, fuelOn);
      int nn = 0, nv = 0;
      for (const Row& w : R.rows) if (w.t >= 1.0) { nn++; if (w.st == RpmV2::VALID) nv++; }
      const bool g = R.firstE06 < 0 && nv >= 0.9 * nn;
      ok = ok && g;
      if (!g) d += fmt("[L%.0f p%d 0.97L: E06 %.2f VALID %d/%d] ", L, ppr, R.firstE06, nv, nn);
    }
  }
  check(o, "A03", "E06 sweep limit {5k..250k} x ppr {1,2}: trip <= 300 ms after crossing, none at 0.97 x limit", ok,
        d + fmt("%d ramps, worst delay %.0f ms", n, worstDelay * 1e3));
}

// A04 micros() and millis() wrap during a run
static void tWrap(TestOut& o) {
  {
    RpmV2 r; SigCfg c;
    c.bootUs = 0xFFFFFFFFu - 3000000u + 1u;      // micros wraps at t = 3.0 s
    c.bootMs = 0xFFFFFFFFu - 5000u + 1u;         // millis wraps at t = 5.0 s
    const double tL = 6.0, tB = 9.0;
    Result R = simulate(r, c, 11.0, [](double t) { return rampv(t, 0, 1.0, 10000, 45000); },
                        [&](double t) { Ctl k; k.fuel = true; k.sensor = !(t >= tL && t < tB); return k; });
    const bool steady = allRows(R, [&](const Row& w) { return w.t < 1.5 || w.t >= tL || (w.st == RpmV2::VALID && within(w.rpm, 45000, 0.01)); });
    const bool e07 = R.firstE07 >= tL + 1.6 && R.firstE07 <= tL + 2.1;
    const bool back = R.rows.back().st == RpmV2::VALID && within(R.rows.back().rpm, 45000, 0.01);
    check(o, "A04a", "micros wrap (3 s) + millis wrap (5 s): tracking, qualification, E07 timing, recovery",
          steady && R.firstQual > 2.5 && R.firstQual < 3.5 && e07 && back && R.firstE06 < 0,
          fmt("qualified at %.2f s, E07 at %.2f s (loss at %.1f), end %.0f", R.firstQual, R.firstE07, tL, R.rows.back().rpm));
  }
  {
    RpmV2 r; r.configure(2, 40, 152000.0f, true); SigCfg c; c.ppr = 2;
    const double tCross = 1.0 + 142000.0 / 30000.0;           // ramp 10k -> 180k at 30k RPM/s from t = 1 s
    c.bootUs = 0xFFFFFFFFu - (uint32_t)(tCross * 1e6) + 1u;   // micros wraps exactly when the true RPM crosses the limit
    auto rpmOf = [&](double t) { return rampv(t, 1.0, 1.0 + 170000.0 / 30000.0, 10000, 180000); };
    const double cross = tCross;
    Result R = simulate(r, c, 8.0, rpmOf, fuelOn);
    const double atTrip = R.firstE06 >= 0 ? rpmOf(R.firstE06) : 0;
    check(o, "A04b", "over-speed ramp with the micros wrap at the limit crossing (ppr 2)", R.firstE06 >= 0 && atTrip >= 152000 && atTrip <= 152000 * 1.03,
          fmt("trip at true %.0f (crossing near t=%.2f)", atTrip, cross));
  }
  {
    // pulses at 60k for 1 s, then silence for 2^32 us + 1 s: old pulses must never look fresh again
    RpmV2 r; uint32_t t = 0; bool lvl = false; bool validLate = false, wasValid = false;
    uint32_t ms = 0;
    for (; ms < 1000; ms++) { while (t + 500u <= ms * 1000u + 1000u) { t += 500u; lvl = !lvl; r.onEdge(lvl, t); } r.update(ms + 1u, ms * 1000u + 1000u, false); }
    wasValid = r.state() == RpmV2::VALID;
    const uint64_t endUs = 1000000ull + 4294967296ull + 1000000ull;
    for (uint64_t us = 1000000ull + 10000ull; us <= endUs; us += 10000ull) {
      r.update((uint32_t)(us / 1000ull), (uint32_t)us, true);
      if (us > 1600000ull && (r.state() == RpmV2::VALID || r.state() == RpmV2::STALE)) validLate = true;
    }
    check(o, "A04c", "silence for 71.6 min (one micros period): stale pulses never reused", wasValid && !validLate,
          fmt("VALID before %d, VALID/STALE after silence %d", (int)wasValid, (int)validLate));
  }
}

// A05 dropout at speed: STALE then LOST/NONE within the specified times, recovery
static void tDropoutTiming(TestOut& o) {
  struct Case { double rpm; double sigma; } cases[] = {{60000, 0}, {152000, 0}, {60000, 0.05}, {5000, 0}};
  std::string d; bool ok = true;
  for (const Case& k : cases) {
    RpmV2 r; r.configure(1, 40, 250000.0f, true); SigCfg c; c.sigma = k.sigma; c.noiseFc = 1200;
    const double tD = 2.0, dd = 1.0;
    Result R = simulate(r, c, tD + dd + 1.0, [&](double) { return k.rpm; },
                        [&](double t) { Ctl x; x.fuel = true; x.sensor = !(t >= tD && t < tD + dd); return x; });
    double tNV = -1, tStale = -1, tLost = -1, tBack = -1; float held = 0; bool heldOk = true; RpmV2::State first = RpmV2::VALID;
    for (const Row& w : R.rows) {
      if (w.t < tD) continue;
      if (tNV < 0 && w.st != RpmV2::VALID) { tNV = w.t; first = w.st; }
      if (tStale < 0 && w.st == RpmV2::STALE) { tStale = w.t; held = w.rpm; }
      if (w.st == RpmV2::STALE && (w.rpm > held + 1 || w.rpm <= 0)) heldOk = false;
      if (tLost < 0 && (w.st == RpmV2::LOST_NOISY || w.st == RpmV2::NO_SIGNAL)) tLost = w.t;
      if (tLost >= 0 && w.t < tD + dd && (w.st == RpmV2::VALID || w.st == RpmV2::STALE || w.rpm != 0 || w.frpm != 0)) heldOk = false;
      if (tBack < 0 && w.t >= tD + dd && w.st == RpmV2::VALID) tBack = w.t;
    }
    // quiet loss: pulses stop -> STALE first (hold <= 300 ms); noisy loss: noise pulses keep arriving -> LOST at once is allowed
    const double nvBy = 0.10 + 3.0 * 60.0 / k.rpm + 0.011;
    const bool staleOk = k.sigma > 0 ? (first == RpmV2::LOST_NOISY || (first == RpmV2::STALE && tLost - tStale <= 0.301))
                                     : (first == RpmV2::STALE && tLost - tStale <= 0.301);
    const bool g = tNV >= tD && tNV - tD <= nvBy && staleOk && tLost >= tNV && tLost - tD <= nvBy + 0.301 && heldOk &&
                   tBack >= 0 && tBack - (tD + dd) <= 0.11 + 10.0 * 60.0 / k.rpm && within(R.rows.back().rpm, k.rpm, 0.01);
    ok = ok && g;
    d += fmt("%.0fk%s: %s +%.0f ms, %s +%.0f ms, back +%.0f ms; ", k.rpm / 1000, k.sigma > 0 ? " noisy" : "",
             first == RpmV2::STALE ? "STALE" : "LOST", (tNV - tD) * 1e3, k.sigma > 0 ? "LOST" : "NONE", (tLost - tD) * 1e3,
             (tBack - tD - dd) * 1e3);
  }
  check(o, "A05", "dropout: not VALID <= 100 ms + 3 periods; quiet: STALE <= 300 ms then NONE; noisy: LOST; rpm 0; recovery", ok, d);
  o.notes.push_back("A05 " + d);
}

// A06 E07 qualification / loss / W07
static void tE07(TestOut& o) {
  auto run = [](double rpm, double tLoss, double dLoss, std::function<bool(double)> fuel, double T, HookFn hook = nullptr) {
    RpmV2 r; SigCfg c;
    return simulate(r, c, T, [&](double t) { return rampv(t, 0, 1.0, 0, rpm); },
                    [&](double t) { Ctl k; k.fuel = fuel(t); k.sensor = !(t >= tLoss && t < tLoss + dLoss); return k; }, hook);
  };
  auto always = [](double) { return true; };
  {
    Result R = run(45000, 6.0, 100, always, 10.0);
    check(o, "A06a", "qualified (VALID >= 30k for 2 s on fuel) + signal loss -> E07 after LOST > 1.5 s",
          R.firstQual > 2.0 && R.firstQual < 3.5 && R.firstE07 >= 6.0 + 1.8 && R.firstE07 <= 6.0 + 2.1 && R.w07.empty(),
          fmt("qualified %.2f s, E07 %.2f s (loss 6.0 s), W07 %zu", R.firstQual, R.firstE07, R.w07.size()));
  }
  {
    Result R = run(20000, 5.0, 100, always, 16.0);
    bool spaced = true; for (size_t i = 1; i < R.w07.size(); i++) if (R.w07[i] - R.w07[i - 1] < 4.999) spaced = false;
    check(o, "A06b", "never qualified (20k) + loss: no E07, only W07 (max once per 5 s)",
          R.firstE07 < 0 && R.firstQual < 0 && R.w07.size() >= 2 && R.w07[0] >= 5.0 && R.w07[0] <= 5.5 && spaced,
          fmt("W07 at %s", [&] { std::string s; for (double x : R.w07) s += fmt("%.1f ", x); return s; }().c_str()));
  }
  {
    RpmV2 r; SigCfg c;
    Result R = simulate(r, c, 14.0, [](double) { return 0.0; }, [](double) { Ctl k; k.fuel = true; return k; });
    check(o, "A06c", "fuel on, no signal at all: W07 after > 3 s, every 5 s, no E07",
          R.firstE07 < 0 && R.w07.size() == 3 && R.w07[0] > 3.0 && R.w07[0] <= 3.2,
          fmt("W07 at %s", [&] { std::string s; for (double x : R.w07) s += fmt("%.1f ", x); return s; }().c_str()));
  }
  {
    bool qualAfter = true;
    Result R = run(45000, 5.5, 100, [](double t) { return !(t >= 5.0 && t < 5.05); }, 10.0,
                   [&](double t, RpmV2& x) { if (t >= 5.03 && t < 5.5 && x.engineQualified()) qualAfter = false; });
    check(o, "A06d", "qualification cleared when fuel goes off (50 ms), loss 0.45 s later: no E07",
          R.firstQual > 0 && qualAfter && R.firstE07 < 0 && !R.w07.empty(), fmt("qualified %.2f, E07 %.2f, W07 %zu", R.firstQual, R.firstE07, R.w07.size()));
  }
  {
    RpmV2 r; SigCfg c;
    Result R = simulate(r, c, 10.0, [](double t) { return t < 3.0 ? rampv(t, 0, 1, 0, 20000) : rampv(t, 3.0, 3.3, 20000, 35000); },
                        [](double t) { Ctl k; k.fuel = true; k.sensor = t < 5.0; return k; });
    check(o, "A06e", "VALID >= 30k for < 2 s then loss: not qualified, no E07", R.firstQual < 0 && R.firstE07 < 0,
          fmt("qualified %.2f, E07 %.2f", R.firstQual, R.firstE07));
  }
  {
    Result R1 = run(45000, 5.0, 1.0, always, 9.0);
    Result R2 = run(45000, 5.0, 2.5, always, 9.0);
    check(o, "A06f", "qualified: 1.0 s dropout -> no E07; 2.5 s dropout -> E07",
          R1.firstE07 < 0 && R1.rows.back().st == RpmV2::VALID && R2.firstE07 > 6.8 && R2.firstE07 < 7.2,
          fmt("1.0 s: E07 %.2f; 2.5 s: E07 %.2f", R1.firstE07, R2.firstE07));
  }
  {
    bool cleared = false, retrip = false;
    Result R = run(45000, 6.0, 4.0, [](double t) { return t < 8.5; }, 12.0, [&](double t, RpmV2& x) {
      if (t >= 9.0 && t < 9.0005) { x.clearTrips(); cleared = !x.rpmLostTrip() && !x.overspeedTrip() && !x.engineQualified(); }
      if (t > 9.0005 && (x.rpmLostTrip() || x.overspeedTrip())) retrip = true; });
    check(o, "A06g", "clearTrips() after fuel off: trip and qualification cleared, no re-trip after the signal returns",
          R.firstE07 > 0 && cleared && !retrip && R.rows.back().st == RpmV2::VALID, fmt("E07 %.2f, cleared %d", R.firstE07, (int)cleared));
  }
}

// A07 accuracy: bias and SD of rpm() at 5k/42k/100k/152k
static void tAccuracy(TestOut& o) {
  std::string d; bool ok = true;
  for (double sigma : {0.0, 0.05}) for (double rpm : {5000.0, 42000.0, 100000.0, 152000.0}) {
    RpmV2 r; r.configure(1, 40, 250000.0f, true); SigCfg c; c.sigma = sigma; c.noiseFc = 1200; c.seed = 9;
    Result R = simulate(r, c, 7.0, [&](double) { return rpm; }, fuelOn);
    double s = 0, s2 = 0, fs = 0, fs2 = 0; int n = 0, nv = 0;
    for (size_t i = 0; i < R.rows.size(); i += 10) {
      const Row& w = R.rows[i];
      if (w.t < 2.0) continue;
      n++;
      if (w.st != RpmV2::VALID) continue;
      nv++; const double e = w.rpm - rpm, ef = w.frpm - rpm; s += e; s2 += e * e; fs += ef; fs2 += ef * ef;
    }
    const double m = nv ? s / nv : 0, sd = nv ? std::sqrt(std::max(0.0, s2 / nv - m * m)) : 0;
    const double mf = nv ? fs / nv : 0, sdf = nv ? std::sqrt(std::max(0.0, fs2 / nv - mf * mf)) : 0;
    const bool g = nv >= 0.95 * n && std::fabs(m) <= 0.002 * rpm && sd <= 0.003 * rpm;
    ok = ok && g;
    o.notes.push_back(fmt("A07 %6.0f RPM sigma %.2f: rpm bias %+7.1f sd %6.1f (%.3f %%) | FRPM bias %+7.1f sd %6.1f | VALID %d/%d",
                          rpm, sigma, m, sd, 100 * sd / rpm, mf, sdf, nv, n));
    if (!g) d += fmt("[%.0f s%.2f bias %.1f sd %.1f VALID %d/%d] ", rpm, sigma, m, sd, nv, n);
  }
  check(o, "A07", "accuracy 5k/42k/100k/152k (noise 0 / 0.05): |bias| <= 0.2 %, SD <= 0.3 %, >= 95 % VALID", ok, d + "numbers in notes");
}

// A08 minimum pulse width clamp rule + config sanitising
static void tClamp(TestOut& o) {
  bool ok = true; std::string d;
  for (int L = 5000; L <= 250000; L += 5000) for (int ppr : {1, 2}) for (uint32_t req : {1u, 20u, 40u, 97u, 150u, 250u, 1000u}) {
    RpmV2 r; r.configure((uint8_t)ppr, req, (float)L, true);
    const double cap = 0.30 * 60e6 / (L * 1.15 * ppr);
    const uint32_t rq = req < 20 ? 20 : (req > 250 ? 250 : req);
    const uint32_t expect = rq <= (uint32_t)cap ? rq : (uint32_t)cap;
    if (r.minPulseUs() != expect || r.minPulseUs() > cap || r.minPulseClamped() != (rq > (uint32_t)cap) || r.requestedMinPulseUs() != rq) {
      ok = false; d += fmt("[L%d p%d r%u -> %u] ", L, ppr, req, r.minPulseUs());
    }
  }
  RpmV2 a; a.configure(3, 40, NAN, true); RpmV2 b; b.configure(0, 40, 1e9f, true); RpmV2 c2; c2.configure(2, 40, -5.0f, false);
  RpmV2 e; e.configure(1, 40, INFINITY, true);
  const bool san = a.ppr() == 1 && a.maxRpm() == 160000.0f && b.ppr() == 1 && b.maxRpm() == 250000.0f && c2.ppr() == 2 &&
                   c2.maxRpm() == 5000.0f && !c2.risingEdge() && e.maxRpm() == 250000.0f;
  RpmV2 f; f.configure(1, 250, 160000.0f, true);
  check(o, "A08a", "clamp: floor = min(clamp(req,20,250), 0.30*60e6/(L*1.15*ppr)) for every L/ppr/req; NaN/inf/ppr sanitised",
        ok && san && f.minPulseUs() == 97 && f.minPulseClamped(), d + fmt("L160k ppr1 req 250 -> %u us", f.minPulseUs()));
  // functional: requested 250 us at 160k, 35 % duty signal ramped through the limit still trips
  {
    RpmV2 r; r.configure(1, 250, 160000.0f, true);
    SigCfg c; c.thr = std::sin(0.15 * M_PI);       // duty 35 %
    Result R = simulate(r, c, 6.0, [](double t) { return rampv(t, 1.0, 5.0, 100000, 200000); }, fuelOn);
    const double atTrip = R.firstE06 >= 0 ? 100000 + (R.firstE06 - 1.0) * 25000 : 0;
    check(o, "A08b", "requested 250 us is clamped (97 us): 35 % duty ramp through 160k still trips", R.firstE06 >= 0 && atTrip <= 160000 * 1.03,
          fmt("trip at true %.0f", atTrip));
  }
  // changing the limit while VALID (set maxrpm while live) does not reset the measurement
  {
    RpmV2 r; SigCfg c; bool stayed = true;
    simulate(r, c, 3.0, [](double) { return 60000.0; }, fuelOn, [&](double t, RpmV2& x) {
      if (t >= 1.5 && t < 1.5005) x.configure(1, 40, 120000.0f, true);
      if (t >= 1.5 && x.state() != RpmV2::VALID) stayed = false; });
    check(o, "A08c", "configure() with a new limit only (live maxrpm change) keeps VALID", stayed && r.maxRpm() == 120000.0f, "");
  }
}

// A09 polarity
static void tPolarity(TestOut& o) {
  struct Case { bool invert, rising; double thr; } cases[] = {
    {false, true, 0}, {false, false, 0}, {true, false, 0}, {true, true, 0}, {false, true, 0.588}, {false, false, 0.588}};
  std::string d; bool ok = true;
  for (const Case& k : cases) {
    RpmV2 r; r.configure(1, 40, 160000.0f, k.rising);
    SigCfg c; c.invert = k.invert; c.thr = k.thr; c.sigma = 0.02;
    Result R = simulate(r, c, 3.0, [](double) { return 42000.0; }, fuelOn);
    const bool g = allRows(R, [](const Row& w) { return w.t < 0.5 || (w.st == RpmV2::VALID && within(w.rpm, 42000, 0.005)); });
    ok = ok && g;
    d += fmt("%s/%s/duty%.0f:%.0f ", k.invert ? "inv" : "pin", k.rising ? "R" : "F", k.thr > 0 ? 30.0 : 50.0, R.rows.back().rpm);
  }
  {
    RpmV2 r; SigCfg c; double back = -1; bool resetSeen = false;
    simulate(r, c, 3.0, [](double) { return 42000.0; }, fuelOn, [&](double t, RpmV2& x) {
      if (t >= 1.5 && t < 1.5005) { x.configure(1, 40, 160000.0f, false); resetSeen = x.state() == RpmV2::NO_SIGNAL && x.rpm() == 0; }
      if (t > 1.5005 && back < 0 && x.state() == RpmV2::VALID) back = t - 1.5; });
    ok = ok && resetSeen && back > 0 && back <= 0.25;
    d += fmt("| edge change: reset %d, VALID again +%.0f ms", (int)resetSeen, back * 1e3);
  }
  check(o, "A09", "both polarities (normal/inverted pin, 50/30 % duty) at 42k; edge change resets and re-acquires", ok, d);
}

// A10 ppr 2
static void tPpr2(TestOut& o) {
  std::string d; bool ok = true;
  for (double rpm : {42000.0, 152000.0}) {
    RpmV2 r; r.configure(2, 40, 160000.0f, true); SigCfg c; c.ppr = 2; c.sigma = 0.02;
    Result R = simulate(r, c, 3.0, [&](double) { return rpm; }, fuelOn);
    const bool g = allRows(R, [&](const Row& w) { return w.t < 0.5 || (w.st == RpmV2::VALID && within(w.rpm, rpm, 0.005)); });
    ok = ok && g; d += fmt("%.0f->%.0f ", rpm, R.rows.back().rpm);
  }
  RpmV2 r; r.configure(1, 40, 250000.0f, true); SigCfg c; c.ppr = 2;
  Result R = simulate(r, c, 2.0, [](double) { return 42000.0; }, allOff);
  const bool twice = R.rows.back().st == RpmV2::VALID && within(R.rows.back().rpm, 84000, 0.005);
  check(o, "A10", "ppr 2 signal + ppr 2 config reads true RPM (ppr 1 config reads 2x)", ok && twice, d + fmt("| ppr1 cfg: %.0f", R.rows.back().rpm));
}

// A11 power-up before any data
static void tPowerUp(TestOut& o) {
  RpmV2 r;
  bool ok = r.state() == RpmV2::NO_SIGNAL && r.rpm() == 0 && r.rpmSmoothed() == 0 && r.rpmRaw() == 0 && r.quality() == 0 &&
            std::string(r.sigName()) == "NONE" && std::string(r.noiseName()) == "NO_SIGNAL" && !r.overspeedTrip() &&
            !r.rpmLostTrip() && !r.engineQualified() && !r.takeW07() && r.ppr() == 1 && r.minPulseUs() == 40 && r.maxRpm() == 160000.0f;
  SigCfg c;
  Result R = simulate(r, c, 5.0, [](double) { return 0.0; }, allOff);
  ok = ok && allRows(R, [](const Row& w) { return w.st == RpmV2::NO_SIGNAL && w.rpm == 0; }) && R.w07.empty() && R.firstE06 < 0;
  check(o, "A11", "power-up: NO_SIGNAL/NONE, 0 RPM, no trip, no W07 with fuel off, defaults 1/40us/160k", ok, "");
}

// A11b reboot while the shaft turns: the ISR runs for 2 s before the first update(); the first rates are rates
static void tLateStart(TestOut& o) {
  RpmV2 r; uint32_t us = 0; bool lvl = false;
  auto feedUntil = [&](uint32_t endUs) { while (us + 500u <= endUs) { us += 500u; lvl = !lvl; r.onEdge(lvl, us); } };
  feedUntil(2000000u);                                       // 2 s of 60,000 RPM (ppr 1) before loop() starts
  uint32_t firstEdges = 0; float firstRaw = 0; int evals = 0; bool good = true;
  for (uint32_t ms = 2000; ms <= 3000; ms++) {
    feedUntil(ms * 1000u);
    r.update(ms, ms * 1000u, false);
    if (ms > 2000 && (ms - 2000) % 100 == 0) {
      evals++;
      if (evals == 1) { firstEdges = r.edgesPerSec(); firstRaw = r.rpmRaw(); }
      if (r.state() != RpmV2::VALID || !within(r.rpm(), 60000, 0.002) || !within(r.edgesPerSec(), 2000, 0.02)) good = false;
    }
  }
  check(o, "A11b", "ISR running 2 s before the first update(): first edge rate not inflated, VALID from the 1st eval",
        good && evals == 10, fmt("1st eval: REDGE %u RRPM %.0f, end %.0f", firstEdges, firstRaw, r.rpm()));
}

// A12 statistics reset never corrupts validity + counters
static void tStats(TestOut& o) {
  RpmV2 r; SigCfg c; uint32_t p = 0, e = 0, s = 0; bool valid = true;
  simulate(r, c, 4.0, [](double) { return 100000.0; }, fuelOn, [&](double t, RpmV2& x) {
    for (double tr : {1.0, 1.3, 1.31, 2.0}) if (t >= tr && t < tr + 0.0005) x.resetStats();
    if (t > 1.0 && x.state() != RpmV2::VALID) valid = false;
    if (t >= 3.0 && t < 3.0005) { p = x.pulseCount(); e = x.edgeCount(); s = x.shortRunCount(); } });
  const double expP = 1.0 * 100000 / 60;
  check(o, "A12", "resetStats() x4 while VALID: state never leaves VALID, counters restart",
        valid && within(p, expP, 0.02) && within(e, 2 * expP, 0.02) && s == 0, fmt("1 s after reset: pulses %u edges %u short %u", p, e, s));
}

// A13 critical sections balanced, never nested, <= 1 per update(); ISR never inside
static void tCritical(TestOut& o) {
  RpmV2 r; SigCfg c; c.sigma = 0.05; c.noiseFc = 1200;
  g_cs = CsProbe();
  long updates = 0;
  Result R = simulate(r, c, 3.0, [](double) { return 60000.0; }, fuelOn, [&](double, RpmV2&) { updates++; });
  check(o, "A13", "critical sections: balanced, depth <= 1, <= 1 per update(), ISR never inside",
        R.csErrors == 0 && g_cs.depth == 0 && g_cs.maxDepth == 1 && g_cs.enters <= updates,
        fmt("%ld enters for %ld update() calls", g_cs.enters, updates));
}

// A14 interrupt blackout (flash write): coalesced edges, no wrong value, recovery
static void tBlackout(TestOut& o) {
  std::string d; bool ok = true;
  for (double len : {0.030, 0.200}) {
    RpmV2 r; SigCfg c;
    Result R = simulate(r, c, 5.0, [](double) { return 60000.0; }, [&](double t) { Ctl k; k.fuel = true; k.irqMasked = t >= 3.0 && t < 3.0 + len; return k; });
    double back = -1;
    for (const Row& w : R.rows) if (w.t >= 3.0 + len - 1e-9 && w.st == RpmV2::VALID) { back = std::max(0.0, w.t - 3.0 - len); break; }
    const bool g = allRows(R, [](const Row& w) { return w.st != RpmV2::VALID || within(w.rpm, 60000, 0.01); }) && back >= 0 && back <= 0.2 &&
                   R.firstE06 < 0;
    ok = ok && g; d += fmt("%.0f ms: VALID again +%.0f ms; ", len * 1e3, back * 1e3);
  }
  check(o, "A14", "interrupt blackout 30/200 ms at 60k: no wrong VALID value, recovery <= 200 ms", ok, d);
}

// A15 sparse random pulses at rest (field: 15 % of rest windows have 1-9 edges per 100 ms)
static void tSparse(TestOut& o) {
  std::string d; bool ok = true;
  for (double rate : {10.0, 30.0, 60.0, 90.0, 200.0}) for (double w : {500.0, 3000.0}) {
    RpmV2 r; SigCfg c; c.sparseRate = rate; c.sparseWidthUs = w; c.seed = 21;
    Result R = simulate(r, c, 30.0, [](double) { return 0.0; }, [](double) { Ctl k; k.fuel = true; k.sensor = false; return k; });
    const int valid = countRows(R, [](const Row& x) { return x.st == RpmV2::VALID; });
    ok = ok && valid == 0 && R.firstE06 < 0;
    if (valid) d += fmt("[%.0f/s %.0fus VALID %d] ", rate, w, valid);
  }
  check(o, "A15", "sparse random pulses 10..200/s at rest, pump on, 10 x 30 s: never VALID", ok, d);
}

// K02/K02b periodic tone 2.7 kHz at rest (comparator oscillation)
static void tTone(TestOut& o) {
  // A tone acquired above the trust ceiling is shown (VALID) but UNTRUSTED: no rotation proof, no E07 qualification,
  // W07 not suppressed, W08 every 5 s with fuel on; E06 still counts it (ppr 1: 162k > 160k -> fuel cut).
  for (int ppr : {1, 2}) {
    RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true); SigCfg c; c.toneHz = 2700; c.toneAmp = 0.3; c.sigma = 0.02;
    int rot = 0, trusted = 0, clean = 0; std::vector<double> w08;
    Result R = simulate(r, c, 12.0, [](double) { return 0.0; }, [](double) { Ctl k; k.fuel = true; k.sensor = false; return k; },
                        [&](double t, RpmV2& x) {
                          if (x.takeW08()) w08.push_back(t);
                          if (x.state() == RpmV2::VALID) { rot += x.rotationProven(); trusted += x.trusted(); clean += std::string(x.noiseName()) == "CLEAN"; }
                        });
    const int valid = countRows(R, [](const Row& w) { return w.st == RpmV2::VALID; });
    bool spaced = w08.size() >= 2; for (size_t i = 1; i < w08.size(); i++) if (w08[i] - w08[i - 1] < 4.99) spaced = false;
    const bool e06ok = ppr == 1 ? R.firstE06 >= 0 : R.firstE06 < 0;
    check(o, ppr == 1 ? "K02" : "K02b", fmt("2.7 kHz tone at rest, ppr %d, pump on, limit 160k: VALID but UNTRUSTED (no rotation proof, no qualification, W07, W08 per 5 s), E06 %s",
                                            ppr, ppr == 1 ? "trips (162k)" : "none (81k)"),
          valid > 0 && rot == 0 && trusted == 0 && clean == 0 && R.firstQual < 0 && R.w07.size() >= 2 && spaced && e06ok,
          fmt("VALID %d/%zu rows at %.0f RPM, trusted %d, rotation %d, CLEAN %d, qualified %s, W07 %zu, W08 %zu, E06 %s",
              valid, R.rows.size(), R.rows.back().rpm, trusted, rot, clean, R.firstQual >= 0 ? "Y" : "N", R.w07.size(), w08.size(),
              R.firstE06 >= 0 ? fmt("at %.2f s", R.firstE06).c_str() : "none"));
  }
}

// ------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv) {
  struct T { const char* name; void (*fn)(TestOut&); };
  const T tests[] = {
    {"ramp", tRamp}, {"reset", tReset}, {"dropout15", tDropout15}, {"start", tStart}, {"crank", tCrank},
    {"pwm", tPwmSpikes}, {"dead", tDeadSensor}, {"coast", tCoast}, {"excursion", tExcursion}, {"harmonic", tHarmonicLimit},
    {"startramp", tStartRamp}, {"fieldnoise", tFieldNoise}, {"weakcrank", tWeakCrank}, {"broadband02", tBroadband02}, {"broadband03", tBroadband03},
    {"fastarm", tFastArming}, {"storm", tStorm}, {"e06sweep", tE06Sweep}, {"wrap", tWrap}, {"dropout", tDropoutTiming},
    {"e07", tE07}, {"accuracy", tAccuracy}, {"clamp", tClamp}, {"polarity", tPolarity}, {"ppr2", tPpr2},
    {"powerup", tPowerUp}, {"latestart", tLateStart}, {"stats", tStats}, {"critical", tCritical}, {"blackout", tBlackout}, {"sparse", tSparse},
    {"tone", tTone},
  };
  const size_t nT = sizeof tests / sizeof tests[0];
  std::vector<TestOut> outs(nT);
  std::vector<double> secs(nT);
  std::atomic<size_t> next{0};
  unsigned nth = std::max(1u, std::thread::hardware_concurrency());
  if (argc > 1) nth = (unsigned)std::max(1, atoi(argv[1]));
  std::vector<std::thread> pool;
  for (unsigned i = 0; i < nth; i++) pool.emplace_back([&] {
    for (size_t k; (k = next++) < nT;) {
      const auto a = std::chrono::steady_clock::now();
      tests[k].fn(outs[k]);
      secs[k] = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
    }
  });
  for (auto& th : pool) th.join();

  int pass = 0, fail = 0, inf = 0;
  printf("%-5s %-4s %-100s %s\n", "ID", "RES", "CHECK", "DETAIL");
  for (size_t k = 0; k < nT; k++) for (const Check& c : outs[k].checks) {
    const char* s = c.st == PASS ? "PASS" : c.st == FAIL ? "FAIL" : "INFO";
    (c.st == PASS ? pass : c.st == FAIL ? fail : inf)++;
    printf("%-5s %-4s %-100s %s\n", c.id.c_str(), s, c.name.c_str(), c.detail.c_str());
  }
  printf("\nMeasured:\n");
  for (size_t k = 0; k < nT; k++) for (const std::string& n : outs[k].notes) printf("  %s\n", n.c_str());
  printf("\nTest CPU time:");
  for (size_t k = 0; k < nT; k++) printf(" %s=%.1fs", tests[k].name, secs[k]);
  printf("\n\nRESULT: %d PASS, %d FAIL, %d INFO\n", pass, fail, inf);
  return fail ? 1 : 0;
}
