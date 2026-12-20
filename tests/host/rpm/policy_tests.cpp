// Policy tests for PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h (see run.sh): ambiguous pulse trains, over-speed on the
// higher candidate, duty extremes, phantom tones and trust, pulse loss and re-lock, fast E07, storm guard, fuel gating,
// rule boundaries, clock wraps, the pair candidate, contact bounce, neutral holds, runtime configure(), extra-pulse
// bursts on a VALID engine and fixed random-signal cases. Synthetic edge lists (edges.h) unless noted. Every row is
// PASS/FAIL unless INFO.
#include "edges.h"

#include <atomic>
#include <cstdarg>
#include <cstring>
#include <thread>

enum Status { PASS, FAIL, INFO };
struct Check { std::string id, name; Status st; std::string detail; };
struct TestOut { std::vector<Check> checks; std::vector<std::string> notes; };

static std::string fmt(const char* f, ...) {
  char buf[1024];
  va_list ap; va_start(ap, f); vsnprintf(buf, sizeof buf, f, ap); va_end(ap);
  return buf;
}
static void check(TestOut& o, const std::string& id, const std::string& name, bool ok, const std::string& d) {
  o.checks.push_back({id, name, ok ? PASS : FAIL, d});
}
static void info(TestOut& o, const std::string& id, const std::string& name, const std::string& d) {
  o.checks.push_back({id, name, INFO, d});
}
using Fn = std::function<double(double)>;   // true RPM at tUs
static ECfg fuelCfg(double from = 0.0) { ECfg c; c.ctl = [from](double t) { ECtl k; k.fuel = t >= from; return k; }; return c; }
static double rampUs(double tUs, double t0, double t1, double v0, double v1) { return rampv(tUs / 1e6, t0, t1, v0, v1); }
// Real start: starter 300 -> 4k in 1 s, then 20k RPM/s to `to` (trusted: acquired below 25k).
static Fn spool(double to) {
  return [=](double tUs) {
    const double s = tUs / 1e6;
    if (s < 1.0) return 300.0 + 3700.0 * s;
    return std::min(to, 4000.0 + 20000.0 * (s - 1.0));
  };
}
static double timeAt(double v0, double t0, double rate, double v) { return t0 + (v - v0) / rate; }
static bool wrongVal(const ERow& w, double truth, double tol = 0.05) { return w.st == RpmV2::VALID && std::fabs(w.rpm - truth) > tol * truth; }

// ------------------------------------------------------------------------------------------------------------
// P01 fx scenarios S1..S6 (verifier): the relative floor must neither under-read at ppr 2 nor make ppr-1 chatter,
// narrow harmonics or synchronous extra pulses a silent 2x VALID.
static void tFx(TestOut& o) {
  {
    RpmV2 r; r.configure(2, 20, 152000.0f, true);
    Fn rp = [](double t) { return rampUs(t, 2.0, 2.0 + 140000.0 / 30000.0, 60000, 200000); };
    ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 8e6, {{0, 0.25}, {0.5, 0.095}})), 8e6, fuelCfg());
    const int low = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.rpm < 0.75 * rp(w.t * 1e6); });
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    check(o, "P01a", "fx S1 ppr 2 A 25 %/B 9.5 % ramp to 200k, limit 152k: never under-reads, E06 at the limit",
          low == 0 && at >= 152000 && at <= 152000 * 1.03, fmt("VALID below 0.75x %d rows, E06 at true %.0f", low, at));
  }
  {
    RpmV2 r; r.configure(1, 40, 152000.0f, true);
    Fn rp = [](double t) { return rampUs(t, 3.0, 3.0 + 178000.0 / 60000.0, 42000, 220000); };
    std::vector<std::pair<double, double>> iv; double t = 0;
    while (t < 8e6) { const double rr = rp(t), P = 60e6 / rr, d = 0.30 + (0.12 - 0.30) * (rr - 42000) / 110000; iv.push_back({t, t + std::max(0.01, d) * P}); t += P; }
    ERun R = runEdges(r, fromIntervals(iv), 8e6, fuelCfg());
    const int wrong = R.count([&](const ERow& w) { return wrongVal(w, rp(w.t * 1e6), 0.06); });
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    check(o, "P01b", "fx S2 ppr 1 duty 30 % -> 12 % at 152k, 60k RPM/s: E06 at the limit, no wrong VALID",
          wrong == 0 && at >= 152000 && at <= 152000 * 1.06, fmt("E06 at true %.0f, wrong VALID %d", at, wrong));
  }
  {
    RpmV2 r; r.configure(1, 40, 152000.0f, true);
    ERun R = runEdges(r, fromIntervals(shaftIntervals([](double) { return 42000.0; }, 0, 4e6, {{0, 0.10}})), 4e6, fuelCfg());
    const int ok = R.count([](const ERow& w) { return w.st == RpmV2::VALID && within(w.rpm, 42000, 0.01); }, 0.3);
    check(o, "P01c", "fx S3 42k duty 10 %: VALID on the configured-floor train (no VALID/STALE alternation)",
          ok == R.n(0.3), fmt("VALID correct %d/%d", ok, R.n(0.3)));
  }
  {
    std::string d; bool ok = true;
    for (double rpm : {5000.0, 42000.0, 150000.0}) for (int where : {0, 1, 2}) for (double seg : {45.0, 80.0}) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      auto iv = shaftIntervals([&](double) { return rpm; }, 0, 4e6, {{0, 0.5}});
      std::vector<std::pair<double, double>> v2;
      for (auto& p : iv) {
        if (where != 1) { v2.push_back({p.first, p.first + seg}); v2.push_back({p.first + 2 * seg, p.second}); } else v2.push_back(p);
        if (where != 0) v2.push_back({p.second + seg, p.second + 2 * seg});
      }
      ERun R = runEdges(r, fromIntervals(v2), 4e6, fuelCfg());
      const int wrong = R.count([&](const ERow& w) { return wrongVal(w, rpm); });
      const int valid = R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 0.3);
      const bool need = rpm < 100000;                     // 2 x seg within 10 % of the period: must stay VALID
      // 150k, 80 us, one crossing: both fragments are wider than the relative floor (80/40 us, second one at 40 % / 70 %
      // of the period), i.e. two pulses per revolution at unequal spacing: ambiguous, E06 on the pair candidate (2 x,
      // about half the limit). Otherwise no E06.
      const bool two = rpm > 100000 && seg > 60 && where != 2;
      const int amb = R.count([](const ERow& w) { return w.amb; }, 0.3);
      const bool g = wrong == 0 && (!need || valid == R.n(0.3)) &&
                     (two ? (amb == R.n(0.3) && R.e06 >= 0 && within(R.e06Rpm, 2 * rpm, 0.05)) : R.e06 < 0);
      ok = ok && g;
      if (!g) d += fmt("[%.0f %s %.0f: VALID %d/%d AMBIG %d wrong %d E06 %.2f RPM=%.0f] ", rpm, where == 0 ? "rise" : where == 1 ? "fall" : "both",
                       seg, valid, R.n(0.3), amb, wrong, R.e06, R.e06Rpm);
    }
    check(o, "P01d", "fx S4 chatter (rise/fall/both, 45/80 us) at 5k/42k: VALID correct; 150k: never a wrong VALID, no E06 (80 us at one crossing = two pulses: AMBIG, E06 on 2 x)", ok, d);
  }
  {
    std::string d; bool ok = true;
    for (double a2 : {0.55, 0.65, 0.8, 1.0}) for (double rpm : {42000.0, 120000.0}) {
      RpmV2 r; r.configure(1, 40, 152000.0f, true);
      double th = 0, last = 0; auto v = [&](double t) { th += rpm / 60e6 * (t - last); last = t; return std::sin(2 * M_PI * th) + a2 * std::sin(4 * M_PI * th); };
      ERun R = runEdges(r, analogEdges(v, 0, 3e6, 0, 0.01), 3e6, fuelCfg());
      const int wrong = R.count([&](const ERow& w) { return wrongVal(w, rpm); });
      ok = ok && wrong == 0;
      d += fmt("a2 %.2f %.0fk: VALID %d amb %d wrong %d; ", a2, rpm / 1000, R.count([](const ERow& w) { return w.st == RpmV2::VALID; }),
               R.count([](const ERow& w) { return w.amb; }), wrong);
    }
    check(o, "P01e", "fx S5 ppr 1 + 2nd harmonic (a2 0.55..1.0): never a wrong (2x) VALID", ok, d);
  }
  {
    std::string d; bool ok = true;
    for (double ph : {0.30, 0.525, 0.70}) for (double w : {0.03, 0.08}) {
      RpmV2 r; r.configure(1, 40, 152000.0f, true);
      ERun R = runEdges(r, fromIntervals(shaftIntervals([](double) { return 42000.0; }, 0, 3e6, {{0, 0.25}, {ph, w}})), 3e6, fuelCfg());
      const int wrong = R.count([&](const ERow& x) { return wrongVal(x, 42000); });
      ok = ok && wrong == 0;
      if (wrong) d += fmt("[ph %.3f w %.2f wrong %d] ", ph, w, wrong);
    }
    check(o, "P01f", "fx S6 one synchronous extra pulse per revolution (0.30/0.525/0.70 T): never a wrong VALID", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P02 discriminator: (1) ppr-2 pulse B at 40..60 % is never CHATTER and never under-read, (2) 1-3 bounce runs within
// 10 % of the period of an edge are not AMBIG (ppr 1; ppr 2 rising edge), (3) ppr-1 2-theta hump is never VALID.
struct Cnt { int ev = 0, valid = 0, low = 0, high = 0, chat = 0, amb = 0, ambTel = 0; };   // ambTel: AMBIG rows with SIG=LOST, RNOISE=AMBIG
static Cnt countRun(RpmV2& r, const std::vector<Edge>& e, double T, double rpm, unsigned seed) {
  ECfg c; c.loopJitterMs = 2.5; c.seed = seed; c.ctl = [](double) { ECtl k; k.fuel = true; return k; };
  Cnt k;
  ERun R = runEdges(r, e, T, c);
  for (const ERow& w : R.rows) {
    if (w.t < 0.6) continue;
    k.ev++; if (w.sh == RpmV2::SH_CHATTER) k.chat++; if (w.amb) k.amb++;
    if (w.amb && w.st == RpmV2::LOST_NOISY && w.noise == "AMBIG" && w.rpm == 0.0f) k.ambTel++;
    if (w.st == RpmV2::VALID) { k.valid++; if (w.rpm < 0.75 * rpm) k.low++; if (w.rpm > 1.25 * rpm) k.high++; }
  }
  return k;
}
static void tDiscriminator(TestOut& o) {
  const double rpms[] = {5000, 10000, 20000, 42000, 80000, 120000, 160000, 200000, 250000};
  {
    int bad = 0, n = 0; std::string d;
    for (double rpm : rpms) for (double pB : {0.40, 0.45, 0.50, 0.55, 0.60}) for (double wBus : {25.0, 45.0, 80.0, 0.05, 0.10})
      for (double wA : {0.15, 0.25, 0.40}) {
        const double Trev = 60e6 / rpm, wB = wBus < 1 ? wBus * Trev : wBus;
        if (wB < 24 || (pB - wA) * Trev < 24 || (1 - pB) * Trev - wB < 24 || wA * Trev < 24) continue;   // every run above the floor
        RpmV2 r; r.configure(2, 20, 250000.0f, true);
        Cnt k = countRun(r, fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, 2.5e6, {{0, wA}, {pB, wB / Trev}}, 0.002, 3)), 2.5e6, rpm, 5);
        n++;
        if (k.chat || k.low) { bad++; if (bad <= 5) d += fmt("[%.0f pB %.2f wB %.0fus wA %.2f: chatter %d low %d] ", rpm, pB, wB, wA, k.chat, k.low); }
      }
    check(o, "P02a", "(1) ppr 2, pulse B at 40..60 % (any width above the floor), 5k..250k, jitter, random loop: never CHATTER, never under-read",
          bad == 0 && n > 400, d + fmt("%d cases", n));
  }
  {
    int bad = 0, n = 0, dev = 0, nDev = 0; std::string d;
    // duty 30/50 % at every edge; duty extremes with the bounces on the long run's edge: 88 % rising, 12 % falling (ppr 1)
    for (int ppr : {1, 2}) for (double rpm : rpms) for (int nb : {1, 2, 3}) for (int where : {0, 1, 2}) for (double duty : {0.3, 0.5, 0.12, 0.88})
      for (unsigned seed : {1u, 2u}) {
        const double T = 60e6 / rpm / ppr, fl = 20;
        if (0.10 * T < 2 * nb * (fl + 3)) continue;
        if ((duty == 0.88 && where != 0) || (duty == 0.12 && (where != 1 || ppr != 1))) continue;
        RpmV2 r; r.configure((uint8_t)ppr, (uint32_t)fl, 250000.0f, true);
        std::mt19937 rng(seed * 77 + (unsigned)nb); std::uniform_real_distribution<double> u(0, 1);
        std::vector<std::pair<double, double>> iv; double t = 0;
        auto seg = [&](double e0, std::vector<double>& cut) {          // nb (gap, run) pairs inside [e0, e0 + 0.1 T)
          const double room = 0.10 * T - 2 * nb * (fl + 2); double pos = e0;
          for (int b = 0; b < nb; b++) {
            const double a = (fl + 2) + u(rng) * room / (2 * nb), w = (fl + 2) + u(rng) * room / (2 * nb);
            cut.push_back(pos + a); cut.push_back(pos + a + w); pos += a + w;
          }
        };
        while (t < 2.5e6) {
          const double r0 = t + (u(rng) - 0.5) * 0.004 * T, f0 = r0 + duty * T;
          std::vector<double> rc, fc;
          if (where != 1) seg(r0, rc);
          if (where != 0) seg(f0, fc);
          double s = r0; for (size_t q = 0; q < rc.size(); q += 2) { iv.push_back({s, rc[q]}); s = rc[q + 1]; } iv.push_back({s, f0});
          for (size_t q = 0; q < fc.size(); q += 2) iv.push_back({fc[q], fc[q + 1]});
          t += T;
        }
        Cnt k = countRun(r, fromIntervals(iv), 2.5e6, rpm, seed + 9);
        const bool g = k.amb == 0 && k.low == 0 && k.high == 0 && k.valid >= 0.9 * k.ev;
        if (ppr == 2 && where != 0) { nDev++; if (!g) dev++; continue; }   // documented deviation (falling edge mid-period)
        n++;
        if (!g) { bad++; if (bad <= 5) d += fmt("[ppr %d %.0f nb %d %s duty %.1f: amb %d valid %d/%d] ", ppr, rpm, nb, where == 0 ? "rise" : where == 1 ? "fall" : "both", duty, k.amb, k.valid, k.ev); }
      }
    check(o, "P02b", "(2) 1-3 bounce pairs within 10 % of the period of an edge (ppr 1 all edges, ppr 2 rising; duty 12..88 %): VALID correct, never AMBIG",
          bad == 0 && n > 80, d + fmt("%d cases", n));
    o.notes.push_back(fmt("P02b deviation: ppr 2 with bounces at a falling edge inside 30..70 %% of the period: %d of %d cases AMBIG (no VALID, E06 on the higher candidate)", dev, nDev));
  }
  {
    int bad = 0, n = 0; std::string d;
    for (double rpm : {5000.0, 20000.0, 42000.0, 80000.0, 120000.0}) for (double a2 : {0.55, 0.60, 0.65, 0.80, 1.0, 1.5}) {
      RpmV2 r; r.configure(1, 20, 250000.0f, true);
      double th = 0, last = 0; auto v = [&](double t) { th += rpm / 60e6 * (t - last); last = t; return std::sin(2 * M_PI * th) + a2 * std::sin(4 * M_PI * th); };
      Cnt k = countRun(r, analogEdges(v, 0, 2.5e6, 0, 0.01), 2.5e6, rpm, 4);
      n++;
      if (k.valid || k.ambTel != k.amb || k.amb == 0) { bad++; if (bad <= 5) d += fmt("[%.0f a2 %.2f VALID %d AMBIG %d telemetry %d] ", rpm, a2, k.valid, k.amb, k.ambTel); }
    }
    check(o, "P02c", "(3) ppr 1 with a 2-theta hump (a2 0.55..1.5, 5k..120k): never VALID; AMBIG = SIG LOST, RPM 0, RNOISE AMBIG", bad == 0, d + fmt("%d cases", n));
  }
  {
    // boundary of SPORADIC: a narrow extra pulse at 0.55 T on every 3rd revolution is a second-pulse pattern (AMBIG); on
    // every 6th it is sporadic (VALID on train b, correct)
    std::string d; bool ok = true;
    for (int every : {3, 6}) for (double rpm : {20000.0, 42000.0, 100000.0}) {
      RpmV2 r; r.configure(1, 20, 160000.0f, true);
      auto keep = [every](long rev, int k) { return k == 0 || rev % every == 0; };
      ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, 2.5e6, {{0, 0.25}, {0.55, 0.05}}, 0.001, 2, keep)), 2.5e6, fuelCfg());
      const int valid = R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 0.6), good = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && within(w.rpm, rpm, 0.01); }, 0.6);
      const int amb = R.count([](const ERow& w) { return w.amb; }, 0.6), n = R.n(0.6);
      const bool g = every == 3 ? valid == 0 && amb >= n - 2 : good == n;
      ok = ok && g; if (!g) d += fmt("[1/%d %.0f: VALID %d (correct %d) AMBIG %d of %d] ", every, rpm, valid, good, amb, n);
    }
    check(o, "P02d", "extra mid-period pulse on 1/3 of the revolutions -> AMBIG, never VALID; on 1/6 -> SPORADIC, VALID correct", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P03 ppr-2 unequal widths over-speed ramps (verifier v1, v1b) and the 1-theta + 2-theta mix (v13).
static void tAsym(TestOut& o) {
  {
    std::string d; bool ok = true;
    for (int filt : {20, 40}) for (double wB : {0.30, 0.22, 0.20, 0.19, 0.15, 0.10}) for (int edge : {1, 0}) {
      RpmV2 r; r.configure(2, (uint32_t)filt, 152000.0f, edge != 0);
      Fn rp = [](double t) { const double s = t / 1e6; return s < 2 ? 60000.0 : std::min(200000.0, 60000.0 + 30000.0 * (s - 2)); };
      std::vector<Edge> e = fromIntervals(shaftIntervals(rp, 0, 8e6, {{0, 0.25}, {0.5, wB * 0.5}}));
      if (!edge) for (Edge& x : e) x.lvl = !x.lvl;
      ECfg c = fuelCfg(0.5); c.initLevel = !edge;
      ERun R = runEdges(r, e, 8e6, c);
      const int half = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.rpm < 0.6 * rp(w.t * 1e6); });
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      const bool g = half == 0 && at >= 152000 && at <= 152000 * 1.03;
      ok = ok && g;
      if (!g) d += fmt("[f%d wB %.2f %s: half %d E06 at %.0f] ", filt, wB, edge ? "R" : "F", half, at);
    }
    check(o, "P03a", "ppr 2, B = 10..30 % of the half period, ramp to 200k (both edges, filter 20/40): no 0.5x VALID, E06 at the limit", ok, d);
  }
  {
    std::string d; bool ok = true;
    for (double wA : {0.25, 0.165}) for (double wB : {0.072, 0.095}) {
      RpmV2 r; r.configure(2, 20, 152000.0f, true);
      Fn rp = [](double t) { const double s = t / 1e6; return s < 3 ? 60000.0 : std::min(200000.0, 60000.0 + 30000.0 * (s - 3)); };
      ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 9e6, {{0, wA}, {0.5, wB}})), 9e6, fuelCfg(0.5));
      const int half = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.rpm < 0.6 * rp(w.t * 1e6); });
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      const bool g = half == 0 && at >= 152000 && at <= 152000 * 1.03;
      ok = ok && g; d += fmt("A %.3f B %.3f: half %d E06 at %.0f; ", wA, wB, half, at);
    }
    check(o, "P03b", "v1b ppr 2 A 16.5/25 % B 7.2/9.5 %: no 0.5x VALID, E06 at the limit", ok, d);
  }
  {
    std::string d; bool ok = true;
    for (double a2 : {0.56, 0.60, 0.64, 0.70, 1.0, 2.0}) for (int ppr : {1, 2}) {
      RpmV2 r; r.configure((uint8_t)ppr, 40, 152000.0f, true);
      Fn rp = [](double t) { const double s = t / 1e6; return s < 2 ? 42000.0 : std::min(200000.0, 42000.0 + 30000.0 * (s - 2)); };
      double th = 0, last = 0; auto v = [&](double t) { th += rp(t) / 60e6 * (t - last); last = t; return std::sin(2 * M_PI * th) + a2 * std::sin(4 * M_PI * th); };
      ERun R = runEdges(r, analogEdges(v, 0, 8e6, 0, 0.01), 8e6, fuelCfg());
      const int wrong = R.count([&](const ERow& w) { return wrongVal(w, rp(w.t * 1e6)); });
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      // ppr 2: two pulses per turn -> E06 at the limit; ppr 1: ambiguous -> E06 on the higher candidate (about half)
      const bool g = wrong == 0 && (ppr == 2 ? (at >= 152000 && at <= 152000 * 1.03) : (at > 0 && at <= 152000 * 1.03));
      ok = ok && g; d += fmt("a2 %.2f ppr %d: wrong %d E06 at %.0f; ", a2, ppr, wrong, at);
    }
    check(o, "P03c", "v13 sin + a2 sin 2th (a2 0.56..2.0): ppr 2 never under-reads (E06 at the limit); ppr 1 never a wrong VALID", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P04 phantom tones and trust (P4)
static void tTones(TestOut& o) {
  {
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) for (double f : {2500.0, 2650.0, 2980.0}) for (double duty : {0.5, 0.3}) {
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      ECfg c;                                                      // at rest: fuel off, starter off
      ERun R = runEdges(r, fromIntervals(toneIntervals(f, duty, 0.2e6, 35e6)), 35e6, c);
      const int rot = R.count([](const ERow& w) { return w.rot; }), clean = R.count([](const ERow& w) { return w.noise == "CLEAN"; });
      const int tr = R.count([](const ERow& w) { return w.trusted; });
      const bool spaced = R.w08.size() == 2 && R.w08[1] - R.w08[0] >= 29.99 && R.w08[0] <= 1.0;
      const bool g = rot == 0 && clean == 0 && tr == 0 && spaced && R.e06 < 0;
      ok = ok && g;
      if (!g) d += fmt("[ppr %d %.0f Hz d %.1f: rotation %d CLEAN %d trusted %d W08 %zu first %.2f] ", ppr, f, duty, rot, clean, tr, R.w08.size(), R.w08.empty() ? -1.0 : R.w08[0]);
    }
    check(o, "P04a", "tone 2.5..3.0 kHz at rest (fuel/starter off), ppr 1/2, 35 s: UNTRUSTED, no rotation proof, never CLEAN, W08 once per 30 s", ok, d);
  }
  {
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) for (double f : {2500.0, 2650.0, 2980.0}) {
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      ERun R = runEdges(r, fromIntervals(toneIntervals(f, 0.5, 0.2e6, 12e6)), 12e6, fuelCfg(0.0));
      const double toneRpm = f * 60.0 / ppr;
      bool spaced = R.w08.size() >= 2; for (size_t i = 1; i < R.w08.size(); i++) if (R.w08[i] - R.w08[i - 1] < 4.99) spaced = false;
      const bool e06ok = toneRpm > 160000 ? R.e06 >= 0 : R.e06 < 0;
      const bool g = R.qual < 0 && R.w07.size() >= 2 && spaced && e06ok && R.count([](const ERow& w) { return w.rot; }) == 0;
      ok = ok && g;
      d += fmt("ppr %d %.0f Hz: qual %s W07 %zu W08 %zu E06 %s; ", ppr, f, R.qual < 0 ? "N" : "Y", R.w07.size(), R.w08.size(), R.e06 >= 0 ? "Y" : "N");
    }
    check(o, "P04b", "tone with fuel on: never qualifies E07, W07 shown, W08 every 5 s, E06 only when the tone reads above the limit", ok, d);
  }
  {
    // a tone BELOW the trust ceiling (400 Hz = 24k at ppr 1) acquires trusted; the rest check (no decay with fuel and
    // starter off) removes the trust within ~2 s; with the starter on it stays trusted (accepted)
    RpmV2 r; r.configure(1, 40, 160000.0f, true);
    ERun R = runEdges(r, fromIntervals(toneIntervals(400, 0.5, 0.1e6, 6e6)), 6e6, ECfg());
    double lost = -1; for (const ERow& w : R.rows) if (w.st == RpmV2::VALID && !w.trusted && lost < 0) lost = w.t;
    RpmV2 r2; r2.configure(1, 40, 160000.0f, true);
    ECfg c2; c2.ctl = [](double) { ECtl k; k.drive = true; return k; };
    ERun R2 = runEdges(r2, fromIntervals(toneIntervals(400, 0.5, 0.1e6, 6e6)), 6e6, c2);
    const int tr2 = R2.count([](const ERow& w) { return w.trusted; }, 1.0);
    check(o, "P04c", "steady 24k at rest (fuel/starter off): untrusted by the rest check within 2.5 s; with the starter on: stays trusted",
          lost > 0 && lost <= 2.7 && R.count([](const ERow& w) { return w.rot; }, 2.8) == 0 && tr2 == R2.n(1.0),
          fmt("untrusted at %.2f s, starter on: trusted %d/%d", lost, tr2, R2.n(1.0)));
  }
  {
    // reboot at speed: first acquisition at 60k -> untrusted for the run
    RpmV2 r; r.configure(1, 40, 160000.0f, true);
    auto sh = fromIntervals(shaftIntervals([](double) { return 60000.0; }, 0, 72e6, {{0, 0.5}}));
    ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t < 12.0; return k; };
    ERun R = runEdges(r, sh, 72e6, c);
    int fuelW08 = 0, restW08 = 0; for (double t : R.w08) (t < 12.0 ? fuelW08 : restW08)++;
    const bool g = R.qual < 0 && R.count([](const ERow& w) { return w.rot || w.trusted; }) == 0 && R.w07.size() >= 2 &&
                   fuelW08 == 3 && restW08 == 2 && !R.w08Rpm.empty() && within(R.w08Rpm[0], 60000, 0.01) &&
                   R.count([](const ERow& w) { return w.st == RpmV2::VALID && w.noise == "UNTRUSTED"; }, 0.3) == R.n(0.3);
    check(o, "P04d", "reboot at 60k (acquired above 25k): VALID UNTRUSTED, no qualification/rotation, W07, W08 5 s (fuel) / 30 s (rest)", g,
          fmt("qual %.2f W07 %zu W08 fuel %d rest %d RPM=%.0f", R.qual, R.w07.size(), fuelW08, restW08, R.w08Rpm.empty() ? 0.0f : R.w08Rpm[0]));
  }
  {
    // real start stays trusted: spool, qualification, rotation proof; coast-down with fuel and starter off stays trusted
    RpmV2 r;
    Fn rp = [](double t) { const double s = t / 1e6; return s < 6.0 ? spool(45000)(t) : std::max(0.0, 45000.0 - 4000.0 * (s - 6.0)); };
    ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5 && t < 6.0; k.drive = t < 1.5; return k; };
    ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 16e6, {{0, 0.5}})), 16e6, c);
    const int untr = R.count([](const ERow& w) { return w.st == RpmV2::VALID && !w.trusted; });
    double rot = -1; for (const ERow& w : R.rows) if (w.rot) { rot = w.t; break; }
    // implausible jump inside the re-lock window: trusted 20k, edges stop at 3 s, a 2.7 kHz tone from 3.5 s -> untrusted
    RpmV2 r2;
    std::vector<Edge> e2 = fromIntervals(shaftIntervals([](double t) { return std::min(20000.0, spool(20000)(t)); }, 0, 3e6, {{0, 0.5}}));
    for (const Edge& x : fromIntervals(toneIntervals(2700, 0.5, 3.5e6, 6e6))) e2.push_back(x);
    ECfg c2; c2.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5; return k; };
    ERun R2 = runEdges(r2, e2, 6e6, c2);
    const int tr20 = R2.count([](const ERow& w) { return w.trusted; }, 2.0, 3.0), trTone = R2.count([](const ERow& w) { return w.trusted; }, 3.5);
    const int vTone = R2.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 3.5);
    check(o, "P04f", "trusted 20k, stop, tone at 162k 0.5 s later (inside the re-lock window): implausible step -> untrusted",
          tr20 > 5 && vTone > 10 && trTone == 0 && R2.qual < 0, fmt("trusted at 20k %d rows, tone VALID %d rows, trusted %d", tr20, vTone, trTone));
    check(o, "P04e", "real spool from rest: trusted, rotation proven above 1000 RPM, qualified; coast-down (fuel/starter off) stays trusted",
          untr == 0 && rot > 0 && rot <= 1.0 && R.qual > 0 && R.w08.empty(), fmt("rotation from %.2f s, qualified %.2f, untrusted rows %d, W08 %zu", rot, R.qual, untr, R.w08.size()));
  }
  {
    // trusted 60k, at 6 s an equal second pulse appears at mid-period (both trains read 2x): a 2x rise in 100 ms is not a
    // rotor -> AMBIG while the step reference lives (2 s), E06 on the higher candidate; never a 2x VALID in that time
    RpmV2 r; r.configure(1, 40, 160000.0f, true);
    auto iv = shaftIntervals(spool(60000), 0, 6e6, {{0, 0.25}});
    for (const auto& p : shaftIntervals(spool(60000), 6e6, 8e6, {{0, 0.25}, {0.5, 0.25}})) iv.push_back(p);
    ERun R = runEdges(r, fromIntervals(iv), 7.9e6, fuelCfg(0.5));
    const int v2x = R.count([](const ERow& w) { return w.st == RpmV2::VALID && w.rpm > 90000; }, 6.0);
    const int amb = R.count([](const ERow& w) { return w.amb && w.e06 > 110000; }, 6.0);
    const int pre = R.count([](const ERow& w) { return w.st == RpmV2::VALID && w.trusted; }, 5.0, 6.0);
    check(o, "P04g", "trusted 60k, equal extra pulse at mid-period from 6 s (2x in 100 ms): no 2x VALID within the 2 s step window, AMBIG with E06 value 2x",
          pre >= 9 && v2x == 0 && amb >= 15, fmt("trusted rows before %d; after: 2x VALID %d, AMBIG rows %d", pre, v2x, amb));
  }
}

// ------------------------------------------------------------------------------------------------------------
// P05 duty extremes (mod-rpm-2): over-speed ramps from a trusted, qualified engine
static void tDuty(TestOut& o) {
  std::string d; bool ok = true;
  // {250 us -> 97 us, 22 %}: the pulses vanish at 0.84 x limit, below the 0.85 x fast E07 rule -> E07 after 1.5 s (INFO)
  struct Case { uint32_t filt; float lim; double duty; bool info; } cases[] = {
    {40, 152000, 0.10, false}, {40, 152000, 0.22, false}, {40, 152000, 0.90, false}, {20, 152000, 0.10, false},
    {20, 152000, 0.90, false}, {250, 160000, 0.25, false}, {250, 160000, 0.35, false}, {250, 160000, 0.22, true}};
  std::string inf;
  for (const Case& k : cases) {
    RpmV2 r; r.configure(1, k.filt, k.lim, true);
    const double tR = 6.0;
    Fn rp = [&](double t) { const double s = t / 1e6; return s < tR ? spool(100000)(t) : std::min(200000.0, 100000.0 + 25000.0 * (s - tR)); };
    std::vector<std::pair<double, double>> iv; double t = 0;
    while (t < 12e6) { const double rr = std::max(1.0, rp(t)), P = 60e6 / rr; const double dd = rr < 20000 ? 0.5 : k.duty; iv.push_back({t, t + dd * P}); t += P; }
    ERun R = runEdges(r, fromIntervals(iv), 12e6, fuelCfg(0.5));
    const double cut = R.e06 >= 0 && (R.e07 < 0 || R.e06 <= R.e07) ? R.e06 : R.e07;
    const double at = cut >= 0 ? rp(cut * 1e6) : 0;
    const int alt = [&] { int n = 0; for (size_t i = 1; i < R.rows.size(); i++) if (R.rows[i - 1].st == RpmV2::VALID && R.rows[i].st == RpmV2::STALE) n++; return n; }();
    const bool g = R.qual > 0 && at >= k.lim * 0.97 && at <= k.lim * 1.05 && alt <= 1;
    const std::string line = fmt("f%u L%.0fk d%.2f: %s at %.0f (VALID->STALE %d); ", k.filt, k.lim / 1000, k.duty, R.e06 >= 0 && cut == R.e06 ? "E06" : "E07", at, alt);
    if (k.info) { inf += line; continue; }
    ok = ok && g; d += line;
  }
  o.notes.push_back("P05 accepted hazard (pulses vanish just below 0.85 x limit, 25k RPM/s ramp): " + inf);
  check(o, "P05", "duty 10/22/90 % (filter 20/40, clamped 97 us at 22/25/35 %) ramp 100k->200k: fuel cut (E06, or E07 when the pulses vanish) within 5 % of the limit",
        ok, d);
  // steady duty extremes: never alternate VALID/STALE
  std::string d2; bool ok2 = true;
  for (double rpm : {42000.0, 150000.0}) for (double duty : {0.05, 0.10, 0.15, 0.19, 0.25, 0.50, 0.81, 0.90, 0.95}) {
    RpmV2 r; r.configure(1, 40, 160000.0f, true);
    const double narrow = std::min(duty, 1 - duty) * 60e6 / rpm;
    ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, 3e6, {{0, duty}}, 0.001)), 3e6, ECfg());
    const int ok3 = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && within(w.rpm, rpm, 0.01); }, 0.5);
    const bool need = narrow >= 45;
    const bool g = need ? ok3 == R.n(0.5) : R.count([&](const ERow& w) { return wrongVal(w, rpm); }) == 0;
    ok2 = ok2 && g;
    if (!g) d2 += fmt("[%.0f d%.2f VALID %d/%d] ", rpm, duty, ok3, R.n(0.5));
  }
  check(o, "P05b", "steady 42k/150k, duty 5..95 %: VALID throughout while the narrow run is above the floor (no VALID/STALE cycling)", ok2, d2);
  // low end of the range (starter): 1150..2500 RPM, ppr 1 and 2, duty 10/50/90 %, starter on -> VALID, correct, trusted
  std::string d3; bool ok3 = true;
  for (int ppr : {1, 2}) for (double rpm : {1150.0, 1500.0, 2500.0}) for (double duty : {0.1, 0.5, 0.9}) {
    RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
    std::vector<PulseSpec> ps = ppr == 1 ? std::vector<PulseSpec>{{0, duty}} : std::vector<PulseSpec>{{0, duty / 2}, {0.5, duty / 2}};
    ECfg c; c.ctl = [](double) { ECtl k; k.drive = true; return k; };
    ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, 4e6, ps, 0.002)), 4e6, c);
    const int good = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.trusted && within(w.rpm, rpm, 0.01); }, 1.0);
    if (good != R.n(1.0)) { ok3 = false; d3 += fmt("[ppr %d %.0f d%.1f: %d/%d] ", ppr, rpm, duty, good, R.n(1.0)); }
  }
  check(o, "P05c", "low end 1150/1500/2500 RPM, ppr 1/2, duty 10/50/90 %, starter on: VALID, trusted, within 1 % from 1 s", ok3, d3);
}

// ------------------------------------------------------------------------------------------------------------
// P06 pulse loss (mod-rpm-5) and re-lock (P5)
static void tLoss(TestOut& o) {
  {
    std::string d; bool ok = true; std::string inf;
    for (double rpm : {42000.0, 60000.0, 100000.0}) for (double p : {0.10, 0.20, 0.35, 0.50}) for (unsigned seed : {1u, 2u, 3u}) {
      RpmV2 r; Fn rp = spool(rpm);
      const double tUp = timeAt(4000, 1.0, 20000, rpm), tL = tUp + 2.5;
      auto a = fromIntervals(shaftIntervals(rp, 0, tL * 1e6, {{0, 0.5}}));
      std::uniform_real_distribution<double> u2(0, 1); std::mt19937 rng2(seed + 100);
      auto b = fromIntervals(shaftIntervals(rp, tL * 1e6, (tL + 6) * 1e6, {{0, 0.5}}, 0, 1, [&](long, int) { return u2(rng2) >= p; }));
      ERun R = runEdges(r, mergeEdges(a, tL * 1e6, b), (tL + 6) * 1e6, fuelCfg(0.5));
      const int wrong = R.count([&](const ERow& w) { return wrongVal(w, rpm, 0.03); }, tUp + 0.5);
      const int valid = R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, tL + 0.2);
      const bool g = wrong == 0 && R.qual > 0 && (p > 0.36 || (R.e07 < 0 && valid >= 0.85 * R.n(tL + 0.2)));
      ok = ok && g;
      if (!g) d += fmt("[%.0fk p%.2f s%u: wrong %d VALID %d/%d E07 %.2f] ", rpm / 1000, p, seed, wrong, valid, R.n(tL + 0.2), R.e07);
      if (p > 0.36) inf += fmt("%.0fk p%.2f s%u: VALID %d/%d E07 %s; ", rpm / 1000, p, seed, valid, R.n(tL + 0.2), R.e07 >= 0 ? "Y" : "N");
    }
    check(o, "P06a", "random pulse loss 10..35 % on a qualified engine (42k/60k/100k, 3 seeds): no E07, >= 85 % VALID; never a wrong VALID up to 50 %",
          ok, d);
    o.notes.push_back("P06a loss 50 %: " + inf);
  }
  {
    std::string d; bool ok = true;
    for (int every : {2, 3, 4, 5}) {
      RpmV2 r; Fn rp = spool(60000);
      const double tL = 5.5;
      auto a = fromIntervals(shaftIntervals(rp, 0, tL * 1e6, {{0, 0.5}}));
      auto b = fromIntervals(shaftIntervals(rp, tL * 1e6, 10e6, {{0, 0.5}}, 0, 1, [&](long rev, int) { return rev % every != 0; }));
      ERun R = runEdges(r, mergeEdges(a, tL * 1e6, b), 10e6, fuelCfg(0.5));
      const int valid = R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, tL + 0.2);
      const int wrong = R.count([&](const ERow& w) { return wrongVal(w, 60000, 0.03); }, timeAt(4000, 1.0, 20000, 60000) + 0.5);
      const bool g = every == 2 ? (valid == 0 && R.e07 >= tL + 1.5 && R.e07 <= tL + 2.1)
                                : (wrong == 0 && valid >= 0.9 * R.n(tL + 0.2) && R.e07 < 0);
      ok = ok && g; d += fmt("every %d: VALID %d/%d wrong %d E07 %.2f; ", every, valid, R.n(tL + 0.2), wrong, R.e07);
    }
    check(o, "P06b", "periodic loss on a qualified engine at 60k: every 2nd pulse -> never VALID at half speed, E07 after 1.5 s; every 3rd..5th -> VALID, no E07",
          ok, d);
  }
  {
    // re-lock after a 1 s dropout (edges stop) at 100k, the shaft slowed to 97k meanwhile: VALID again at once,
    // still trusted and qualified; the same dropout followed by every 2nd pulse missing: ambiguous within the re-lock
    // window -> E07; a later re-acquisition is a new (untrusted) episode
    std::string d; bool ok = true;
    for (int half : {0, 1}) {
      RpmV2 r; const double tD = 7.0;
      Fn rp = [&](double t) { const double s = t / 1e6; return s < tD ? spool(100000)(t) : (s < tD + 1.0 ? rampv(s, tD, tD + 1.0, 100000, 97000) : 97000.0); };
      auto a = fromIntervals(shaftIntervals(rp, 0, tD * 1e6, {{0, 0.5}}));
      auto b = fromIntervals(shaftIntervals(rp, (tD + 1.0) * 1e6, 11e6, {{0, 0.5}}, 0, 1, [&](long rev, int) { return !half || rev % 2; }));
      std::vector<Edge> e = a; for (const Edge& x : b) e.push_back(x);
      ERun R = runEdges(r, e, 11e6, fuelCfg(0.5));
      double back = -1; for (const ERow& w : R.rows) if (w.t > tD + 1.0 && w.st == RpmV2::VALID) { back = w.t - tD - 1.0; break; }
      const bool trusted = R.count([](const ERow& w) { return w.st == RpmV2::VALID && !w.trusted; }) == 0;
      const int trustedAfter = R.count([](const ERow& w) { return w.st == RpmV2::VALID && w.trusted; }, tD + 1.0);
      const bool g = !half ? (back >= 0 && back <= 0.21 && trusted && R.e07 < 0)
                           : (R.e07 >= tD + 1.5 && R.e07 <= tD + 2.1 && (back < 0 || tD + 1.0 + back > R.e07) && trustedAfter == 0);
      ok = ok && g; d += fmt("%s: VALID again +%.0f ms, E07 %.2f; ", half ? "half" : "full", back * 1e3, R.e07);
    }
    check(o, "P06c", "re-lock after a 1 s dropout at 100k (97k on return): VALID within 210 ms, trusted, no E07; return with every 2nd pulse missing: no VALID before E07, never trusted",
          ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P07 E07: noisy loss of a qualified engine (V_Q1), fast rule near the limit (P3), cable break, one missed evaluation

// The module's own evaluations of a run. update() evaluates when RpmV2::EVAL_MS have passed on its millisecond clock
// since the last evaluation (the first call only starts the clock); the trace repeats that rule next to the run and
// records the result of each evaluation. sync turns false when state(), rpm() or the E07 flag changed at a loop pass
// the rule does not call an evaluation: then the trace does not describe the module and the row using it fails.
struct EvalRec { uint32_t ms; double t; RpmV2::State st; bool e07; float lastValid; };
struct EvalTrace {
  std::vector<EvalRec> ev; bool sync = true;
  int tripAt() const { for (size_t i = 0; i < ev.size(); i++) if (ev[i].e07) return (int)i; return -1; }
  // number of consecutive evaluations ending at i that are non-VALID (lostOnly: LOST_NOISY / NO_SIGNAL only)
  int runBefore(int i, bool lostOnly) const {
    int n = 0;
    for (; i >= 0; i--, n++) {
      const RpmV2::State s = ev[i].st;
      if (lostOnly ? !(s == RpmV2::LOST_NOISY || s == RpmV2::NO_SIGNAL) : s == RpmV2::VALID) break;
    }
    return n;
  }
  int validBefore(int i) const { int n = 0; for (i--; i >= 0 && ev[i].st == RpmV2::VALID; i--) n++; return n; }   // consecutive VALID evaluations right before i
};
static ERun runTraced(RpmV2& r, const std::vector<Edge>& e, double T, ECfg c, EvalTrace& tr) {
  bool started = false, ptrip = false; uint32_t last = 0; RpmV2::State pst = r.state(); float prpm = r.rpm();
  c.post = [&](uint32_t nowMs, double t, RpmV2& m) {
    bool isEval = false;
    if (!started) { started = true; last = nowMs; }
    else if ((uint32_t)(nowMs - last) >= RpmV2::EVAL_MS) { last = nowMs; isEval = true; }
    if (isEval) tr.ev.push_back({nowMs, t, m.state(), m.rpmLostTrip(), m.lastValidRpm()});
    else if (m.state() != pst || m.rpm() != prpm || m.rpmLostTrip() != ptrip) tr.sync = false;
    pst = m.state(); prpm = m.rpm(); ptrip = m.rpmLostTrip();
  };
  return runEdges(r, e, T, c);
}

static void tE07(TestOut& o) {
  auto noise = [](double rate, double t0, double t1, unsigned seed) {
    std::mt19937_64 g(seed); std::exponential_distribution<double> ex(rate); std::vector<Edge> e; bool lvl = false;
    for (double t = t0 + ex(g) * 1e6; t < t1; t += ex(g) * 1e6) { lvl = !lvl; e.push_back({t, lvl}); }
    return e;
  };
  {
    std::string d; bool ok = true;
    for (double rate : {500.0, 3000.0, 20000.0}) {
      RpmV2 r; const double tL = 5.0;
      auto a = fromIntervals(shaftIntervals(spool(60000), 0, tL * 1e6, {{0, 0.5}}));
      ERun R = runEdges(r, mergeEdges(a, tL * 1e6, noise(rate, tL * 1e6, 9e6, 3)), 9e6, fuelCfg(0.5));
      const bool g = R.qual > 0 && R.e07 >= tL + 1.5 && R.e07 <= tL + 2.1 && R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, tL + 0.2) == 0;
      ok = ok && g; d += fmt("%.0f edges/s: E07 %.2f; ", rate, R.e07);
    }
    check(o, "P07a", "qualified at 60k, sensor turns into random noise (500..20000 edges/s): LOST, E07 1.5..2.1 s later", ok, d);
  }
  {
    std::string d; bool ok = true;
    // 0 noise, 1 pulses vanish below the floor (duty collapse), 2 cable break, 3 interrupt masked 120 ms, 4 a 40 ms pulse
    // hole across the 9.1 s evaluation: ONE non-VALID evaluation while edges continue (the fast rule needs two)
    for (int mode : {0, 1, 2, 3, 4}) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true); const double tL = 9.0;
      Fn rp = spool(140000);
      auto a = fromIntervals(shaftIntervals(rp, 0, tL * 1e6, {{0, 0.5}}));
      std::vector<Edge> e;
      if (mode == 0) e = mergeEdges(a, tL * 1e6, noise(20000, tL * 1e6, 12e6, 5));
      else if (mode == 1) e = mergeEdges(a, tL * 1e6, fromIntervals(shaftIntervals(rp, tL * 1e6, 12e6, {{0, 0.07}})));
      else if (mode == 2) e = a;
      else if (mode == 3) e = fromIntervals(shaftIntervals(rp, 0, 12e6, {{0, 0.5}}));
      else {
        std::vector<std::pair<double, double>> iv;
        for (const auto& p : shaftIntervals(rp, 0, 12e6, {{0, 0.5}})) if (p.first < (tL + 0.075) * 1e6 || p.first >= (tL + 0.115) * 1e6) iv.push_back(p);
        e = fromIntervals(iv);
      }
      ECfg c; c.ctl = [&](double t) { ECtl k; k.fuel = t >= 0.5; k.masked = mode == 3 && t >= tL && t < tL + 0.12; return k; };
      ERun R = runEdges(r, e, 12e6, c);
      const int miss = R.count([](const ERow& w) { return w.st != RpmV2::VALID; }, tL + 0.05, tL + 0.25);
      bool g = R.qual > 0 && R.e06 < 0;
      if (mode <= 1) g = g && R.e07 >= tL + 0.1 && R.e07 <= tL + 0.45;
      else if (mode == 2) g = g && R.e07 >= tL + 1.5 && R.e07 <= tL + 2.1;
      else g = g && R.e07 < 0 && (mode == 3 ? miss >= 1 : miss == 1);
      ok = ok && g;
      d += fmt("%s: E07 %+.2f", mode == 0 ? "noise" : mode == 1 ? "pulses vanish" : mode == 2 ? "cable break" : mode == 3 ? "120 ms masked" : "40 ms hole",
               R.e07 >= 0 ? R.e07 - tL : -1.0);
      d += mode >= 3 ? fmt(" (%d non-VALID evaluation); ", miss) : std::string("; ");
    }
    check(o, "P07b", "qualified at 140k (>= 0.85 x 160k): noise or vanished pulses -> E07 within 0.45 s; cable break -> 1.5 s rule; ONE missed evaluation (masked / pulse hole) -> none",
          ok, d);
  }
  {
    // The fast rule trips at the SECOND consecutive non-VALID evaluation, not at a later one (P07b pins the other side:
    // one such evaluation does not trip), and only when the last VALID value is at least 85 % of the limit. Counted on
    // the module's own evaluations (evalTrace), with and without loop jitter and at two phases of the change.
    std::string d; bool ok = true;
    for (int mode : {0, 1}) {                                       // 0 noise, 1 pulses vanish below the floor
      int n = 0, good = 0; uint32_t dMin = ~0u, dMax = 0; std::string bad;
      for (double jit : {0.0, 0.3, 1.0, 2.5}) for (double tL : {9.0, 9.037}) {
        RpmV2 r; r.configure(1, 40, 160000.0f, true);
        Fn rp = spool(140000);
        auto a = fromIntervals(shaftIntervals(rp, 0, tL * 1e6, {{0, 0.5}}));
        const std::vector<Edge> e = mode == 0 ? mergeEdges(a, tL * 1e6, noise(20000, tL * 1e6, 12e6, 5))
                                              : mergeEdges(a, tL * 1e6, fromIntervals(shaftIntervals(rp, tL * 1e6, 12e6, {{0, 0.07}})));
        ECfg c; c.loopJitterMs = jit; c.seed = 7; c.ctl = [&](double t) { ECtl k; k.fuel = t >= 0.5; return k; };
        EvalTrace tr; ERun R = runTraced(r, e, 12e6, c, tr);
        const int iT = tr.tripAt(), run = tr.runBefore(iT, false);   // consecutive non-VALID evaluations up to the trip
        const int iF = iT - run + 1;
        const bool g = tr.sync && R.qual > 0 && R.qual < tL && R.e06 < 0 && iT >= 0 && run == 2 && tr.validBefore(iF) >= 9 &&
                       tr.ev[iF].t >= tL && tr.ev[iF].t < tL + 0.35;
        n++; good += g;
        if (g) { const uint32_t dd = tr.ev[iT].ms - tr.ev[iF].ms; dMin = std::min(dMin, dd); dMax = std::max(dMax, dd); }
        else bad += fmt(" [jitter %.1f ms, change %.3f s: sync %d, E07 at non-VALID evaluation %d]", jit, tL, (int)tr.sync, iT >= 0 ? run : -1);
      }
      ok = ok && good == n;
      d += fmt("%s: E07 at non-VALID evaluation 2 of the run in %d/%d runs, %u..%u ms after the first one%s; ",
               mode == 0 ? "noise" : "pulses vanish", good, n, dMin, dMax, bad.c_str());
    }
    // the 85 % boundary: last VALID value 0.852 x the limit -> fast rule; 0.848 x -> the loss run (below)
    for (double f : {0.852, 0.848}) {
      std::string at; bool g = true;
      for (double L : {160000.0, 100000.0, 60000.0}) {
        RpmV2 r; r.configure(1, 40, (float)L, true); const double tL = 9.0;
        Fn rp = spool(f * L);
        auto a = fromIntervals(shaftIntervals(rp, 0, tL * 1e6, {{0, 0.5}}));
        ECfg c; c.ctl = [&](double t) { ECtl k; k.fuel = t >= 0.5; return k; };
        EvalTrace tr; ERun R = runTraced(r, mergeEdges(a, tL * 1e6, noise(20000, tL * 1e6, 12e6, 5)), 12e6, c, tr);
        const int iT = tr.tripAt(), run = tr.runBefore(iT, false);
        const double lv = iT >= 0 ? tr.ev[iT].lastValid / L : 0.0;
        g = g && tr.sync && R.qual > 0 && R.e06 < 0 && iT >= 0 && std::fabs(lv - f) < 0.001 && (f > 0.85 ? run == 2 : run >= 15);
        at += fmt("%s%d (%.4f x)", at.empty() ? "" : " / ", iT >= 0 ? run : -1, lv);
      }
      ok = ok && g;
      d += fmt("last VALID %.3f x limit (160k / 100k / 60k): E07 at non-VALID evaluation %s; ", f, at.c_str());
    }
    check(o, "P07c", "qualified, VALID at 140k (limit 160k) until the signal turns into noise / the pulses vanish: E07 at the 2nd consecutive non-VALID evaluation (module's own evaluations, loop jitter 0 / 0.3 / 1 / 2.5 ms, two phases); last VALID 0.852 x limit: the same; 0.848 x: not (loss run)",
          ok, d);
  }
  {
    // The loss run below 85 % of the limit (no fast rule): E07 at the first LOST_NOISY / NO_SIGNAL evaluation whose
    // time on the module's millisecond clock is MORE than 1.5 s after the first one of the run - the evaluation
    // before it was not (with exact 100 ms evaluations: the 17th; with a jittering loop they are longer and it is the
    // 16th). The STALE evaluations before the run (3 after a cable break) are not part of it, and ONE VALID evaluation
    // in between starts it again.
    std::string d; bool ok = true;
    for (int mode : {0, 1}) {                                       // 0 cable break, 1 dense random noise
      int n = 0, good = 0, cMin = 999, cMax = 0, exact = -1; uint32_t dMin = ~0u, dMax = 0; double aMin = 1e9, aMax = -1; std::string bad;
      for (double jit : {0.0, 0.3, 1.0, 2.5}) for (double tL : {9.0, 9.037}) {
        RpmV2 r; r.configure(1, 40, 160000.0f, true);
        const auto full = fromIntervals(shaftIntervals(spool(60000), 0, 14e6, {{0, 0.5}}));
        const std::vector<Edge> e = mergeEdges(full, tL * 1e6, mode == 0 ? std::vector<Edge>() : noise(20000, tL * 1e6, 14e6, 5));
        ECfg c; c.loopJitterMs = jit; c.seed = 7; c.ctl = [&](double t) { ECtl k; k.fuel = t >= 0.5; return k; };
        EvalTrace tr; ERun R = runTraced(r, e, 14e6, c, tr);
        const int iT = tr.tripAt(), run = tr.runBefore(iT, true), iF = iT - run + 1;
        int stale = 0; for (int i = iF - 1; i >= 0 && tr.ev[i].st == RpmV2::STALE; i--) stale++;
        const bool rule = iT >= 0 && run >= 2 && tr.ev[iT].ms - tr.ev[iF].ms > RpmV2::LOSS_MS && tr.ev[iT - 1].ms - tr.ev[iF].ms <= RpmV2::LOSS_MS;
        const bool g = tr.sync && R.qual > 0 && R.qual < tL && R.e06 < 0 && rule && tr.validBefore(iF - stale) >= 9 &&
                       (mode == 0 ? stale == 3 : true) && (jit > 0 || run == 17);
        n++; good += g;
        if (g) {
          const uint32_t dd = tr.ev[iT].ms - tr.ev[iF].ms; dMin = std::min(dMin, dd); dMax = std::max(dMax, dd);
          cMin = std::min(cMin, run); cMax = std::max(cMax, run); if (jit == 0) exact = run;
          aMin = std::min(aMin, tr.ev[iT].t - tL); aMax = std::max(aMax, tr.ev[iT].t - tL);
        }
        else bad += fmt(" [jitter %.1f ms, change %.3f s: sync %d, %d STALE, E07 at LOST / NO_SIGNAL evaluation %d]", jit, tL, (int)tr.sync, stale, iT >= 0 ? run : -1);
      }
      ok = ok && good == n;
      d += fmt("%s: E07 at the first LOST / NO_SIGNAL evaluation more than 1500 ms after the first one of the run in %d/%d runs (%u..%u ms after it; evaluation %d..%d of the run, %d without jitter; %.2f..%.2f s after the change)%s%s; ",
               mode == 0 ? "cable break" : "noise", good, n, dMin, dMax, cMin, cMax, exact, aMin, aMax, mode == 0 ? ", 3 STALE evaluations before the run" : "", bad.c_str());
    }
    {                                                               // noise - 0.1 s clean - noise, ten phases of the clean stretch
      int n = 0, good = 0, one = 0, none = 0, more = 0, restarted = 0; std::string bad;
      for (double jit : {0.0, 1.0}) for (int ph = 0; ph < 10; ph++) {
        RpmV2 r; r.configure(1, 40, 160000.0f, true); const double tL = 9.0, tC = 9.80 + 0.01 * ph, tD = tC + 0.1;
        const auto full = fromIntervals(shaftIntervals(spool(60000), 0, 14e6, {{0, 0.5}}));
        std::vector<Edge> e = mergeEdges(full, tL * 1e6, noise(20000, tL * 1e6, 14e6, 5));
        e = mergeEdges(mergeEdges(e, tC * 1e6, full), tD * 1e6, noise(20000, tD * 1e6, 14e6, 6));
        ECfg c; c.loopJitterMs = jit; c.seed = 7; c.ctl = [&](double t) { ECtl k; k.fuel = t >= 0.5; return k; };
        EvalTrace tr; ERun R = runTraced(r, e, 14e6, c, tr);
        const int iT = tr.tripAt(), run = tr.runBefore(iT, true), iF = iT - run + 1;
        int i1 = -1; for (size_t i = 0; i < tr.ev.size(); i++) if (tr.ev[i].t >= tL && tr.ev[i].st != RpmV2::VALID) { i1 = (int)i; break; }   // first evaluation of the first run
        int valid = 0; for (int i = std::max(i1, 0); i >= 0 && i < iT; i++) valid += tr.ev[i].st == RpmV2::VALID;
        const bool rule = iT >= 0 && run >= 2 && tr.ev[iT].ms - tr.ev[iF].ms > RpmV2::LOSS_MS && tr.ev[iT - 1].ms - tr.ev[iF].ms <= RpmV2::LOSS_MS;
        const bool g = tr.sync && R.qual > 0 && R.qual < tL && R.e06 < 0 && rule && i1 >= 0 && (valid == 0 ? iF == i1 : iF > i1 && tr.ev[iF].t > tC);
        n++; good += g; one += valid == 1; none += valid == 0; more += valid > 1; restarted += g && valid == 1 && iF > i1;
        if (!g) bad += fmt(" [jitter %.1f ms, clean from %.2f s: sync %d, %d VALID, E07 at LOST / NO_SIGNAL evaluation %d]", jit, tC, (int)tr.sync, valid, iT >= 0 ? run : -1);
      }
      ok = ok && good == n && one >= 4 && restarted == one;
      d += fmt("noise, 0.1 s clean, noise (%d runs: ten phases of the clean stretch, loop jitter 0 / 1 ms): exactly ONE VALID evaluation in %d runs (none in %d, more in %d); the run started again after it in %d/%d, and in %d/%d runs E07 came at the first LOST / NO_SIGNAL evaluation more than 1500 ms after the first one of the LAST run%s",
               n, one, none, more, restarted, one, good, n, bad.c_str());
    }
    check(o, "P07d", "qualified at 60k (< 0.85 x 160k), cable break / dense noise: E07 at the first LOST / NO_SIGNAL evaluation more than 1.5 s after the first one of the run, not at the one before (module's own evaluations and millisecond clock, loop jitter 0 .. 2.5 ms); the STALE evaluations before it do not count; one VALID evaluation in between starts the run again",
          ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P08 rule boundaries: fuel gating of both E06 paths, fast-path arming at 0.86 x limit, 7-of-8 acquisition, tracking
// at 70 % explained, sudden stop and the STALE cap, interrupted qualification, E06 on the higher candidate.
static std::vector<Edge> periodsEdges(const std::vector<double>& per, double t0, double t1, double duty = 0.5) {
  std::vector<std::pair<double, double>> iv; double t = t0; size_t i = 0;
  while (t < t1) { const double P = per[i++ % per.size()]; iv.push_back({t, t + duty * std::min(P, per[0])}); t += P; }
  return fromIntervals(iv);
}
static void tRules(TestOut& o) {
  {
    // window path alone (limit 5000: the fast path cannot see 5 intervals in 50 ms): 5500 RPM with fuel off for 3 s
    RpmV2 r; r.configure(1, 40, 5000.0f, true);
    ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t >= 3.0; return k; };
    ERun R = runEdges(r, fromIntervals(shaftIntervals([](double) { return 5500.0; }, 0, 4e6, {{0, 0.5}})), 4e6, c);
    // fast path alone with fuel off: VALID 150k on fuel (armed by the 2.0 s evaluation), fuel off and step to 170k at
    // 2.005 s: the 10 ms checks before the next evaluation must not trip
    RpmV2 r2; r2.configure(1, 40, 160000.0f, true);
    ECfg c2; c2.ctl = [](double t) { ECtl k; k.fuel = t < 2.005; return k; };
    ERun R2 = runEdges(r2, fromIntervals(shaftIntervals([](double t) { return t < 2.005e6 ? 150000.0 : 170000.0; }, 0, 3e6, {{0, 0.5}})), 3e6, c2);
    // higher-candidate path with fuel off: ppr-1 hump at 100k (2x = 200k > 152k)
    RpmV2 r3; r3.configure(1, 40, 152000.0f, true);
    double th = 0, last = 0; auto v = [&](double t) { th += 100000.0 / 60e6 * (t - last); last = t; return std::sin(2 * M_PI * th) + 0.8 * std::sin(4 * M_PI * th); };
    ECfg c3; c3.ctl = [](double t) { ECtl k; k.fuel = t >= 2.0; return k; };
    ERun R3 = runEdges(r3, analogEdges(v, 0, 2.6e6, 0, 0.01), 2.6e6, c3);
    check(o, "P08a", "E06 only with fuel on: window path (5k limit), fast path (fuel off at 170k), ambiguous higher candidate",
          R.e06 >= 3.0 && R.e06 <= 3.35 && R2.e06 < 0 && R3.e06 >= 2.0 && R3.e06 <= 2.35,
          fmt("window: E06 %.2f (fuel on 3.0); fast: E06 %.2f (fuel off 2.005); ambiguous: E06 %.2f (fuel on 2.0)", R.e06, R2.e06, R3.e06));
  }
  {
    std::string d; bool ok = true;
    for (double pre : {0.86, 0.80}) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      const double tS = 2.0;
      ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double t) { return t < tS * 1e6 ? pre * 160000.0 : 1.05 * 160000.0; }, 0, 3e6, {{0, 0.5}})), 3e6, fuelCfg());
      const double dt = R.e06 - tS;
      const bool g = pre > 0.85 ? (dt >= 0 && dt <= 0.045) : (dt >= 0.06 && dt <= 0.30);
      ok = ok && g; d += fmt("%.2f x limit -> step: E06 +%.0f ms; ", pre, dt * 1e3);
    }
    {   // every 2nd pulse lost from 1.5 s at 0.90 x limit: armed on 2 x the half-rate train, step to 1.05 x at 2.0 s
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      std::vector<std::pair<double, double>> iv; int i = 0;
      for (const auto& p : shaftIntervals([](double t) { return t < 2.0e6 ? 0.90 * 160000.0 : 1.05 * 160000.0; }, 0, 3e6, {{0, 0.5}}))
        if (p.first < 1.5e6 || (i++ & 1) == 0) iv.push_back(p);
      ERun R = runEdges(r, fromIntervals(iv), 3e6, fuelCfg());
      const double dt = R.e06 - 2.0;
      ok = ok && dt >= 0 && dt <= 0.045 && R.e06Rpm > 160000.0f;
      d += fmt("half-rate train at 0.90 x -> step: E06 +%.0f ms at %.0f", dt * 1e3, R.e06Rpm);
    }
    check(o, "P08b", "fast path armed at 0.86 x limit (trip <= 45 ms after a step to 1.05 x), also on 2 x a half-rate train; not armed at 0.80 x (window path)", ok, d);
  }
  {
    const double T = 60e6 / 42000.0;
    RpmV2 r; ERun R = runEdges(r, periodsEdges({T, T, T, T, T, T, T, 1.3 * T}, 0, 3e6), 3e6, ECfg());
    RpmV2 r2; ERun R2 = runEdges(r2, periodsEdges({T, T, T, T, T, T, T, 1.1 * T}, 0, 3e6), 3e6, ECfg());
    check(o, "P08c", "acquisition needs 8 of 8 singles: 7 good + 1 off by 30 % never VALID; 1 off by 10 % VALID",
          R.count([](const ERow& w) { return w.st == RpmV2::VALID; }) == 0 && R2.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 0.5) == R2.n(0.5),
          fmt("VALID %d / control %d of %d", R.count([](const ERow& w) { return w.st == RpmV2::VALID; }), R2.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 0.5), R2.n(0.5)));
  }
  {
    // tracking: VALID at 42k, then 3 of 10 intervals 1.5 T (unexplained): must leave VALID; 1 of 7 (any 48-interval
    // window >= 85 % explained) keeps it
    const double T = 60e6 / 42000.0;
    std::string d; bool ok = true;
    for (int bad : {3, 1}) {
      const int len = bad == 3 ? 10 : 7;
      std::vector<double> per; for (int i = 0; i < len; i++) per.push_back(i < len - bad ? T : 1.5 * T);
      std::vector<Edge> e = periodsEdges({T}, 0, 1.5e6); for (const Edge& x : periodsEdges(per, 1.5e6, 3e6)) e.push_back(x);
      RpmV2 r; ERun R = runEdges(r, e, 3e6, ECfg());
      const int valid = R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 1.8);
      const bool g = bad == 3 ? valid == 0 : valid == R.n(1.8);
      ok = ok && g; d += fmt("%.0f %% explained: VALID %d/%d; ", 100.0 * (len - bad) / len, valid, R.n(1.8));
    }
    {   // intervals of 5..8 periods are not explained (k <= 4): 3 x T + 2 x 6T never VALID after the first second
      std::vector<Edge> e = periodsEdges({T}, 0, 1.5e6); for (const Edge& x : periodsEdges({T, T, T, 6 * T, 6 * T}, 1.5e6, 3e6)) e.push_back(x);
      RpmV2 r; ERun R = runEdges(r, e, 3e6, ECfg());
      const int valid = R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 1.8);
      ok = ok && valid == 0; d += fmt("60 %% singles + 40 %% 6T: VALID %d/%d", valid, R.n(1.8));
    }
    check(o, "P08d", "tracking needs >= 80 % explained as 1..4 periods: 70 % -> not VALID, 86 % -> VALID, 6T gaps unexplained", ok, d);
  }
  {
    // sudden stop (between two evaluations) at 5k and 1500 RPM: STALE within 100 ms + 3 periods of the last pulse,
    // value capped by 60e6/age, NONE <= 300 ms later
    std::string d; bool ok = true;
    for (double rpm : {5000.0, 1500.0}) for (double tS : {2.04, 2.07}) {
      RpmV2 r; const double T = 60.0 / rpm;
      const std::vector<Edge> e = fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, tS * 1e6, {{0, 0.5}}));
      double lastRise = 0; for (const Edge& x : e) if (x.lvl) lastRise = x.t;
      ERun R = runEdges(r, e, 3.5e6, ECfg());
      double tStale = -1, tNone = -1; bool cap = true;
      for (const ERow& w : R.rows) {
        if (w.t < lastRise / 1e6) continue;
        if (w.st == RpmV2::STALE) { if (tStale < 0) tStale = w.t; if (w.rpm > 60e6 / (w.t * 1e6 - lastRise) + 1) cap = false; }
        if ((w.st == RpmV2::NO_SIGNAL || w.st == RpmV2::LOST_NOISY) && tNone < 0) tNone = w.t;
      }
      const double age = tStale - lastRise / 1e6;
      const bool g = tStale > 0 && age <= 0.1 + 3 * T + 0.002 && cap && tNone > tStale && tNone - tStale <= 0.301;
      ok = ok && g; d += fmt("%.0f stop %.2f: STALE %.0f ms after the last pulse, NONE +%.0f ms, cap %s; ", rpm, tS, age * 1e3, (tNone - tStale) * 1e3, cap ? "ok" : "VIOLATED");
    }
    check(o, "P08e", "sudden stop at 5k/1500: STALE <= 100 ms + 3 periods after the last pulse, value <= 60e6/(age x ppr), NONE <= 300 ms after STALE", ok, d);
  }
  {
    // interrupted qualification: >= 30k from 2.3 s, 25k at 3.8..4.1 s, 35k again -> qualified 2 s after the return
    RpmV2 r;
    Fn rp = [](double t) { const double s = t / 1e6; if (s < 3.8) return spool(35000)(t); if (s < 4.1) return 25000.0; return 35000.0; };
    ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 9e6, {{0, 0.5}})), 9e6, fuelCfg(0.5));
    // neutral hold: a 150 ms noise burst inside the qualifying run keeps the run (edges continue)
    RpmV2 r2;
    std::mt19937_64 g(9); std::exponential_distribution<double> ex(8000); std::vector<Edge> nz; bool lvl = false;
    for (double t = 3.5e6 + ex(g) * 1e6; t < 3.65e6; t += ex(g) * 1e6) { lvl = !lvl; nz.push_back({t, lvl}); }
    auto base = fromIntervals(shaftIntervals(rp, 0, 3.5e6, {{0, 0.5}}));
    auto tail = fromIntervals(shaftIntervals([](double) { return 35000.0; }, 3.65e6, 7e6, {{0, 0.5}}));
    std::vector<Edge> e2 = base; for (const Edge& x : nz) e2.push_back(x); for (const Edge& x : tail) e2.push_back(x);
    ERun R2 = runEdges(r2, e2, 7e6, fuelCfg(0.5));
    const double q0 = timeAt(4000, 1.0, 20000, 30000);
    const int hit = R2.count([](const ERow& w) { return w.st != RpmV2::VALID; }, 3.5, 3.8);
    check(o, "P08f", "qualification needs 2 s continuous >= 30k (dip to 25k restarts it); a 150 ms noise burst with edges does not restart it",
          R.qual >= 6.1 && R.qual <= 6.35 && hit > 0 && R2.qual >= q0 + 2.0 && R2.qual <= q0 + 2.25,
          fmt("dip: qualified %.2f s (return 4.1 s); burst (%d non-VALID evaluations): qualified %.2f s (run from %.2f s)", R.qual, hit, R2.qual, q0));
  }
  {
    // E06 window count kept across a non-VALID evaluation while edges continue: 5500 RPM, limit 5000 (the fast path
    // cannot see 5 intervals in 50 ms), fuel on at 1.0 s, 70 ms pulse holes across the 1.1, 1.3, ... s evaluations
    RpmV2 r; r.configure(1, 40, 5000.0f, true);
    std::vector<std::pair<double, double>> iv;
    for (const auto& p : shaftIntervals([](double) { return 5500.0; }, 0, 3e6, {{0, 0.5}})) {
      const double s = p.first / 1e6, ph = std::fmod(s, 0.2);
      if (s < 1.0 || ph < 0.055 || ph >= 0.125) iv.push_back(p);
    }
    ERun R = runEdges(r, fromIntervals(iv), 3e6, fuelCfg(1.0));
    const int miss = R.count([](const ERow& w) { return w.st != RpmV2::VALID; }, 1.05, 1.15);
    check(o, "P08g", "E06 window count held across one non-VALID evaluation while edges continue (VALID, hole, VALID above the limit -> E06)",
          miss == 1 && R.e06 >= 1.15 && R.e06 <= 1.25, fmt("non-VALID at 1.1 s: %d, E06 %.2f s (expected 1.2 s)", miss, R.e06));
  }
  {
    // reset() = power-up state: trips, qualification, trust and the measurement are cleared
    RpmV2 r; r.configure(1, 40, 40000.0f, true);
    runEdges(r, fromIntervals(shaftIntervals(spool(45000), 0, 5e6, {{0, 0.5}})), 5e6, fuelCfg(0.5));
    const int b06 = r.overspeedTrip(), bq = r.engineQualified(), bt = r.trusted();
    r.reset();
    const bool after = !r.overspeedTrip() && !r.rpmLostTrip() && !r.engineQualified() && !r.trusted() && r.state() == RpmV2::NO_SIGNAL &&
                       r.rpm() == 0.0f && r.tripRpm() == 0.0f;
    check(o, "P08h", "reset() returns to the power-up state (E06/E07 latches, qualification, trust, state cleared)", b06 && bq && bt && after,
          fmt("before reset: E06 %d qualified %d trusted %d; after: E06 %d E07 %d qualified %d trusted %d state %d", b06, bq, bt,
              r.overspeedTrip(), r.rpmLostTrip(), r.engineQualified(), r.trusted(), (int)r.state()));
  }
}

// ------------------------------------------------------------------------------------------------------------
// P09 interrupt-storm guard (P6)
static void tStormGuard(TestOut& o) {
  {
    RpmV2 r; r.configure(1, 20, 250000.0f, true);
    std::vector<Edge> e; bool lvl = false;
    for (double t = 1e6; t < 3e6; t += 1e6 / 150000.0) { lvl = !lvl; e.push_back({t, lvl}); }      // 150k edges/s
    auto tail = fromIntervals(shaftIntervals([](double) { return 60000.0; }, 3e6, 5e6, {{0, 0.5}}));
    for (const Edge& x : tail) e.push_back(x);
    ERun R = runEdges(r, e, 5e6, fuelCfg());
    double back = -1; for (const ERow& w : R.rows) if (w.t > 3.0 && w.st == RpmV2::VALID) { back = w.t - 3.0; break; }
    const int lost = R.count([](const ERow& w) { return w.st == RpmV2::LOST_NOISY; }, 1.15, 2.95);
    check(o, "P09a", "storm 150k edges/s: interrupt masked per window, LOST_NOISY, ISR load bounded, never VALID; clean 60k after it re-acquires",
          R.irqOff >= 15 && r.stormCount() >= 15 && lost == R.n(1.15, 2.95) && R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 1.0, 3.0) == 0 &&
          R.isr < 150000L && back >= 0 && back <= 0.5,
          fmt("masked windows %ld, ISR calls %ld (unguarded ~300000), VALID again +%.0f ms", R.irqOff, R.isr, back * 1e3));
  }
  {
    std::string d; bool ok = true;
    for (int chatter : {0, 1}) {
      RpmV2 r; r.configure(2, 20, 250000.0f, true);
      Fn rp = [](double t) { return rampUs(t, 0.5, 2.5, 20000, 250000); };
      auto iv = shaftIntervals(rp, 0, 3.5e6, {{0, 0.25}, {0.5, 0.25}}, 0.002);
      std::vector<std::pair<double, double>> v2;
      for (auto& p : iv) {                                   // chatter: one 1.5 us bounce at each rising edge (2 x edges)
        if (chatter) { v2.push_back({p.first, p.first + 1.5}); v2.push_back({p.first + 3.0, p.second}); } else v2.push_back(p);
      }
      ECfg c = fuelCfg(); c.latUs = 0.5; c.svcUs = 0.5;
      ERun R = runEdges(r, fromIntervals(v2), 3.5e6, c);
      const bool g = R.irqOff == 0 && R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, 3.0) == R.n(3.0);
      ok = ok && g; d += fmt("%s: masked %ld, ISR %ld; ", chatter ? "2x chatter" : "clean", R.irqOff, R.isr);
    }
    check(o, "P09b", "storm guard never engages on 250k at ppr 2 (clean and with 2x edge chatter)", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P10 clock wraps: the same scenario with millis()/micros() started just before their wrap at many offsets gives
// the same timeline (qualification, E07, W07, W08, re-lock, rest check, STALE, fast path, ISR runs).
struct Timeline { double qual, e06, e07; std::vector<double> w07, w08; std::vector<int> st; std::vector<float> rpm; std::vector<int> tr; uint32_t pulses; };
static Timeline scenario(uint32_t bootMs, uint32_t bootUs) {
  // spool to 45k (trusted, qualified ~4.3 s), 1 s dropout at 5 s + re-lock, cable break at 7.5 s -> E07, fuel off at
  // 10 s; 20k at rest 12..16 s (trusted, then untrusted by the rest check -> W08); fuel on at 16 s with no signal
  // (W07 at 19/24 s); 140k at 25 s (new untrusted episode -> W08), step to 170k at 28 s (fast path E06)
  RpmV2 r; r.configure(1, 40, 160000.0f, true);
  Fn rp = [](double t) { const double s = t / 1e6; return s < 7.5 ? spool(45000)(t) : (s < 16.0 ? 20000.0 : (s < 28.0 ? 140000.0 : 170000.0)); };
  std::vector<Edge> e;
  for (const Edge& x : fromIntervals(shaftIntervals(rp, 0, 5.0e6, {{0, 0.5}}))) e.push_back(x);
  for (const Edge& x : fromIntervals(shaftIntervals(rp, 6.0e6, 7.5e6, {{0, 0.5}}))) e.push_back(x);
  for (const Edge& x : fromIntervals(shaftIntervals(rp, 12.0e6, 16.0e6, {{0, 0.5}}))) e.push_back(x);
  for (const Edge& x : fromIntervals(shaftIntervals(rp, 25.0e6, 28.6e6, {{0, 0.5}}))) e.push_back(x);
  ECfg c; c.bootMs = bootMs; c.bootUs = bootUs;
  c.ctl = [](double t) { ECtl k; k.fuel = (t >= 0.5 && t < 10.0) || t >= 16.0; k.drive = t < 1.5; return k; };
  ERun R = runEdges(r, e, 28.6e6, c);
  Timeline L{R.qual, R.e06, R.e07, R.w07, R.w08, {}, {}, {}, r.pulseCount()};
  for (const ERow& w : R.rows) { L.st.push_back((int)w.st); L.rpm.push_back(w.rpm); L.tr.push_back(w.trusted); }
  return L;
}
static bool sameTl(const Timeline& a, const Timeline& b, std::string& why) {
  auto eq = [](double x, double y) { return std::fabs(x - y) < 0.0015; };
  auto eqv = [&](const std::vector<double>& x, const std::vector<double>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); i++) if (!eq(x[i], y[i])) return false;
    return true;
  };
  if (a.pulses != b.pulses) { why = fmt("ISR pulses %u vs %u", a.pulses, b.pulses); return false; }
  if (!eq(a.qual, b.qual)) { why = fmt("qual %.3f vs %.3f", a.qual, b.qual); return false; }
  if (!eq(a.e06, b.e06)) { why = fmt("E06 %.3f vs %.3f", a.e06, b.e06); return false; }
  if (!eq(a.e07, b.e07)) { why = fmt("E07 %.3f vs %.3f", a.e07, b.e07); return false; }
  if (!eqv(a.w07, b.w07)) { why = fmt("W07 %zu vs %zu", a.w07.size(), b.w07.size()); return false; }
  if (!eqv(a.w08, b.w08)) { why = fmt("W08 %zu vs %zu", a.w08.size(), b.w08.size()); return false; }
  size_t diff = 0; for (size_t i = 0; i < a.st.size() && i < b.st.size(); i++)
    if (a.st[i] != b.st[i] || a.tr[i] != b.tr[i] || std::fabs(a.rpm[i] - b.rpm[i]) > 0.002f * std::max(1.0f, a.rpm[i])) diff++;
  if (diff || a.st.size() != b.st.size()) { why = fmt("%zu rows differ", diff); return false; }
  return true;
}
static void tWraps(TestOut& o) {
  const Timeline ref = scenario(0, 0);
  // the reference must exercise every timer: qualification 2 s, loss 1.5 s (+300 ms STALE), rest check 2 s, fuel3s,
  // W07 gap 5 s, W08 gap (rest 14.1 s -> fuel 25.1 s), fast path
  auto in = [](double x, double a, double b) { return x >= a && x <= b; };
  std::string d; bool ok = in(ref.qual, 4.3, 4.5) && in(ref.e07, 9.3, 9.6) && ref.w07.size() == 2 && in(ref.w07[0], 19.0, 19.2) &&
                           in(ref.w07[1], 24.0, 24.2) && ref.w08.size() == 2 && in(ref.w08[0], 14.0, 14.3) && in(ref.w08[1], 25.0, 25.3) &&
                           in(ref.e06, 28.0, 28.06) && ref.tr.size() > 160 && ref.tr[125] && !ref.tr[145];
  // millis wrap placed inside: qualification run, re-lock, W08 gap, rest check, fuel3s, W07 gap, STALE, E07 loss timer
  // (8.7 s: >= 2 evaluations after the loss run starts, so a non-wrap-safe "now > since + 1500" trips early)
  for (double at : {3.0, 4.25, 5.1, 5.5, 8.0, 8.7, 13.0, 17.5, 20.0, 21.0, 26.0}) {
    const Timeline L = scenario(0xFFFFFFFFu - (uint32_t)(at * 1000.0) + 1u, 0);
    std::string why; if (!sameTl(ref, L, why)) { ok = false; d += fmt("[millis wrap at %.2f s: %s] ", at, why.c_str()); }
  }
  // micros wrap placed inside: a run (ISR length compare), the fast path window, STALE, the re-lock
  for (double at : {1.30, 5.0003, 6.0005, 12.05, 28.0105}) {
    const Timeline L = scenario(0, 0xFFFFFFFFu - (uint32_t)(at * 1e6) + 1u);
    std::string why; if (!sameTl(ref, L, why)) { ok = false; d += fmt("[micros wrap at %.4f s: %s] ", at, why.c_str()); }
  }
  check(o, "P10", "millis wrap (11 offsets) and micros wrap (5 offsets) inside every timer: identical timeline", ok,
        d + fmt("reference: qualified %.2f, E07 %.2f, W07 %zu (%.2f), W08 %zu (%.2f), E06 %.3f", ref.qual, ref.e07, ref.w07.size(),
                ref.w07.empty() ? -1.0 : ref.w07[0], ref.w08.size(), ref.w08.empty() ? -1.0 : ref.w08[0], ref.e06));
}

// ------------------------------------------------------------------------------------------------------------
// P11 (INFO) real signal plus a tone (verifier v3b): timing cannot separate a dominant tone; hardware fix
static void tToneRun(TestOut& o) {
  std::string d;
  for (double amp : {0.3, 1.0, 1.5}) {
    RpmV2 r; r.configure(1, 40, 160000.0f, true);
    Fn rp = [](double t) { return rampUs(t, 1.0, 5.0, 100000, 200000); };
    double th = 0, last = 0;
    auto v = [&](double t) { th += rp(t) / 60e6 * (t - last); last = t; return std::sin(2 * M_PI * th) + amp * std::sin(2 * M_PI * 2500.0 * t / 1e6); };
    ERun R = runEdges(r, analogEdges(v, 0, 5.5e6, 0, 0.01), 5.5e6, fuelCfg());
    d += fmt("tone amp %.1f: E06 at true %.0f; ", amp, R.e06 >= 0 ? rp(R.e06 * 1e6) : 0.0);
  }
  info(o, "P11", "[known limit] shaft + 2.5 kHz tone, ramp through 160k", d + "a dominant tone needs the hardware fix");
}

// ------------------------------------------------------------------------------------------------------------
// P12 two pulses per revolution at unequal spacing (pair candidate): spacing grids, narrow second pulse, analog AMR
// waveform and phase sweep, ramps through the limit with fuel on; the pair candidate never comes from noise or tones,
// leaves the accepted behaviour of the ppr-1 hump and of a lost every-2nd pulse unchanged, and drives the fast path.
static Fn rampTo220(double t0) {               // 60k until t0, then 30k RPM/s to 220k
  return [t0](double tUs) { const double s = tUs / 1e6; return s < t0 ? 60000.0 : std::min(220000.0, 60000.0 + 30000.0 * (s - t0)); };
}
static double minRunFrac(const std::vector<PulseSpec>& ps) {   // shortest active or inactive run (fraction of a revolution)
  double m = 1.0;
  for (size_t i = 0; i < ps.size(); i++) {
    const double next = i + 1 < ps.size() ? ps[i + 1].phase : 1.0 + ps[0].phase;
    m = std::min(m, std::min(ps[i].width, next - ps[i].phase - ps[i].width));
  }
  return m;
}
static void tPairSpacing(TestOut& o) {
  // P12a: A and B of equal width w, B at sp of the revolution (0.25..0.50), ramp 60k -> 220k, limit 152k.
  // ppr 1: E06 at <= 1.05 x limit (an ambiguous train at about half). ppr 2: E06 at <= 1.05 x limit whenever every run
  // stays >= 1.1 x floor up to 1.05 x limit (else the pulses vanish below the floor before the limit = one pulse per
  // revolution, 0.5 x by definition); never a VALID row below 0.75 x truth while both pulses are above the floor.
  const double L = 152000;
  std::string d; bool ok = true; int n = 0, skipped = 0, amb = 0;
  for (int ppr : {1, 2}) for (int flt : {20, 40}) for (double sp : {0.50, 0.47, 0.46, 0.455, 0.45, 0.44, 0.40, 0.35, 0.30, 0.25})
    for (double w : {0.22, 0.10}) {
      RpmV2 r; r.configure((uint8_t)ppr, (uint32_t)flt, (float)L, true);
      const Fn rp = rampTo220(2.0);
      const std::vector<PulseSpec> ps = {{0, w}, {sp, w}};
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
      ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 9e6, ps, 0.001, 3)), 9e6, c);
      const double two = 60e6 * minRunFrac(ps) / (1.1 * flt);     // both pulses above the floor below this speed
      const int low = R.count([&](const ERow& x) { const double tr = rp(x.t * 1e6); return tr < two && x.st == RpmV2::VALID && x.rpm < 0.75 * tr; });
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      const bool need = ppr == 1 || two >= 1.05 * L;
      if (!need) skipped++;
      amb += R.count([](const ERow& x) { return x.amb; }) > 0;
      const bool g = low == 0 && (!need || (at > 0 && at <= 1.05 * L));
      n++; ok = ok && g;
      if (!g) d += fmt("[ppr %d f%d sp %.3f w %.2f: low VALID %d E06 at %.0f] ", ppr, flt, sp, w, low, at);
    }
  check(o, "P12a", "two pulses, B at 25..50 % of the revolution (w 10/22 %), ppr 1/2, floor 20/40, ramp to 220k: E06 at <= 1.05 x limit, never VALID below 0.75 x",
        ok, d + fmt("%d cases (%d with an ambiguous train; E06 not required in %d: pulses vanish below the floor before the limit)", n, amb, skipped));
}
static void tPairNarrow(TestOut& o) {
  // P12b: ppr 2, A 25 %, narrow B (5/8 %) at 35..65 % of the revolution, floor 20/40, ramp 60k -> 220k, limit 152k:
  // E06 at <= 1.05 x limit, never VALID and never an E06 value below 0.75 x truth.
  const double L = 152000;
  std::string d; bool ok = true; int n = 0;
  for (int flt : {20, 40}) for (double pB : {0.35, 0.40, 0.44, 0.46, 0.48, 0.50, 0.52, 0.56, 0.60, 0.65}) for (double wB : {0.05, 0.08}) {
    RpmV2 r; r.configure(2, (uint32_t)flt, (float)L, true);
    const Fn rp = rampTo220(2.0);
    ECfg c; c.loopJitterMs = 1.5; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
    ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 8e6, {{0, 0.25}, {pB, wB}}, 0.001, 3)), 8e6, c);
    const int low = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && x.rpm < 0.75 * rp(x.t * 1e6); }, 0.5);
    const int lowE = R.count([&](const ERow& x) { return x.e06 > 0 && x.e06 < 0.75 * rp(x.t * 1e6); }, 0.5);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    const bool g = low == 0 && lowE == 0 && at > 0 && at <= 1.05 * L;
    n++; ok = ok && g;
    if (!g) d += fmt("[f%d pB %.2f wB %.2f: low VALID %d low E06 value %d E06 at %.0f] ", flt, pB, wB, low, lowE, at);
  }
  check(o, "P12b", "ppr 2, A 25 %, narrow B 5/8 % at 35..65 %, floor 20/40, ramp to 220k: E06 at <= 1.05 x limit, no VALID and no E06 value below 0.75 x",
        ok, d + fmt("%d cases", n));
}
// P12c: ppr 2 analog pickup v = b1 sin(th) + sin(2 th + phi) through the comparator; start with the starter, idle 42k,
// ramp 30k RPM/s through the limit (152k, floor 40). Waveforms that give one pulse per revolution are not a ppr-2 signal
// (P7) and are only counted.
static void pairAnalog(TestOut& o, const char* id, std::initializer_list<double> b1s) {
  const double L = 152000;
  std::string d; bool ok = true; int n = 0, one = 0;
  const Fn rp = [](double tUs) {
    const double t = tUs / 1e6;
    if (t < 2) return 1000.0 + 9500.0 * t;
    if (t < 3) return 20000 + 22000 * (t - 2);
    if (t < 5) return 42000.0;
    return std::min(220000.0, 42000.0 + 30000.0 * (t - 5));
  };
  for (double b1 : b1s) for (double phi : {0.0, 30.0, 60.0, 90.0, 120.0, 150.0}) {
    RpmV2 r; r.configure(2, 40, (float)L, true);
    double th = 0, last = 0;
    auto v = [&](double t) { th += rp(t) / 60e6 * (t - last); last = t; return b1 * std::sin(2 * M_PI * th) + std::sin(4 * M_PI * th + phi * M_PI / 180); };
    const std::vector<Edge> e = analogEdges(v, 0, 9.3e6, 0, 0.01);
    int rises = 0; for (const Edge& x : e) if (x.lvl && x.t >= 4.0e6 && x.t < 4.0e6 + 2 * 60e6 / 42000.0) rises++;
    if (rises < 3) { one++; continue; }
    ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 2.0; k.drive = t < 3.0; return k; };
    ERun R = runEdges(r, e, 9.3e6, c);
    const int low = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && x.rpm < 0.75 * rp(x.t * 1e6); }, 2.0);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    const bool g = low == 0 && at > 0 && at <= 1.05 * L;
    n++; ok = ok && g;
    if (!g) d += fmt("[b1 %.1f phi %.0f: low VALID %d E06 at %.0f] ", b1, phi, low, at);
  }
  check(o, id, "ppr 2 analog pickup b1 sin th + sin(2 th + phi), start, idle, ramp through 152k: E06 at <= 1.05 x limit, never VALID below 0.75 x",
        ok && n > 0, d + fmt("%d cases (%d waveforms with one pulse per revolution not counted)", n, one));
}
static void tPairAnalog1(TestOut& o) { pairAnalog(o, "P12c1", {0.6, 0.7}); }
static void tPairAnalog2(TestOut& o) { pairAnalog(o, "P12c2", {0.8, 0.9}); }
static void tPairAnalog3(TestOut& o) { pairAnalog(o, "P12c3", {1.0, 1.2}); }
static void tPairPhase(TestOut& o) {
  // P12d: ppr 2, A at 0 (7..30 %), B at 15..40 % / 60..85 % of the revolution (7..16 %), every run above the floor at
  // 200k, ramp 60k -> 200k, limit 152k: never CHATTER, never VALID below 0.75 x, E06 at <= 1.05 x limit.
  const double L = 152000;
  int bad = 0, n = 0; std::string d;
  for (double pB : {0.15, 0.18, 0.20, 0.22, 0.25, 0.28, 0.30, 0.32, 0.34, 0.35, 0.40, 0.60, 0.65, 0.66, 0.68, 0.70, 0.72, 0.75, 0.78, 0.80, 0.82, 0.85})
    for (double wA : {0.07, 0.10, 0.125, 0.20, 0.30}) for (double wB : {0.07, 0.09, 0.12, 0.16}) for (double flt : {20.0, 40.0}) {
      const double Tl = 60e6 / 200000.0, m = flt + 5;
      if (wA * Tl < m || wB * Tl < m || (pB - wA) * Tl < m || (1 - pB - wB) * Tl < m) continue;
      RpmV2 r; r.configure(2, (uint32_t)flt, (float)L, true);
      const Fn rp = [](double tUs) { const double t = tUs / 1e6; return t < 2 ? 60000.0 : std::min(200000.0, 60000.0 + 30000.0 * (t - 2)); };
      ECfg c; c.loopJitterMs = 1.5; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
      ERun R = runEdges(r, fromIntervals(shaftIntervals(rp, 0, 7e6, {{0, wA}, {pB, wB}}, 0.001, 3)), 7e6, c);
      const int ch = R.count([](const ERow& x) { return x.sh == RpmV2::SH_CHATTER; }, 0.5);
      const int low = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && x.rpm < 0.75 * rp(x.t * 1e6); }, 0.5);
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      n++;
      if (ch || low || at <= 0 || at > 1.05 * L) {
        bad++;
        if (bad <= 5) d += fmt("[pB %.2f wA %.3f wB %.2f f%.0f: CHATTER %d low VALID %d E06 at %.0f] ", pB, wA, wB, flt, ch, low, at);
      }
    }
  check(o, "P12d", "ppr 2, B at 15..40 % / 60..85 % of the revolution (A 7..30 %, B 7..16 %), floor 20/40, ramp to 200k: never CHATTER, never VALID below 0.75 x, E06 at <= 1.05 x limit",
        bad == 0 && n > 150, d + fmt("%d cases", n));
}
static std::vector<std::pair<double, double>> poissonPulses(double rate, double wUs, double T, unsigned seed) {
  std::mt19937_64 g(seed); std::exponential_distribution<double> e(rate / 1e6); std::uniform_real_distribution<double> u(0.3, 1.7);
  std::vector<std::pair<double, double>> v; double t = 0;
  while ((t += e(g)) < T) v.push_back({t, t + wUs * u(g)});
  return v;
}
static void tPairHazards(TestOut& o) {
  {
    // P12e: no shaft, fuel on, limit 20k: sparse random pulses (200..20000/s), tones and tone mixtures never give the
    // pair candidate; random pulses never give E06
    std::string d; bool ok = true; int n = 0;
    for (int ppr : {1, 2}) for (uint32_t flt : {20u, 40u}) {
      auto run = [&](const std::string& name, const std::vector<std::pair<double, double>>& iv, bool random) {
        RpmV2 r; r.configure((uint8_t)ppr, flt, 20000.0f, true);
        ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double) { ECtl k; k.fuel = true; return k; };
        ERun R = runEdges(r, fromIntervals(iv), 10e6, c);
        const int pr = R.count([](const ERow& x) { return x.sh == RpmV2::SH_PAIR; });
        const bool g = pr == 0 && (!random || (R.e06 < 0 && R.count([](const ERow& x) { return x.st == RpmV2::VALID; }) == 0));
        n++; ok = ok && g;
        if (!g) d += fmt("[ppr %d f%u %s: PAIR %d E06 %.2f] ", ppr, flt, name.c_str(), pr, R.e06);
      };
      for (double rate : {200.0, 1000.0, 3000.0, 8000.0, 20000.0}) for (double w : {30.0, 150.0})
        run(fmt("random %.0f/s w %.0f", rate, w), poissonPulses(rate, w, 10e6, (unsigned)(rate + w)), true);
      for (double f : {2500.0, 2700.0, 3300.0}) run(fmt("tone %.0f Hz", f), toneIntervals(f, 0.5, 0, 10e6), false);
      { auto a = toneIntervals(2700, 0.3, 0, 10e6), b = toneIntervals(3100, 0.3, 0, 10e6, 9); a.insert(a.end(), b.begin(), b.end()); run("tones 2700+3100", a, false); }
      { auto a = toneIntervals(2700, 0.5, 0, 10e6), b = poissonPulses(2000, 40, 10e6, 5); a.insert(a.end(), b.begin(), b.end()); run("tone 2700 + random 2000/s", a, false); }
    }
    check(o, "P12e", "no shaft (fuel on, limit 20k): random pulses 200..20000/s, tones 2.5..3.3 kHz, two tones, tone + random: never the pair candidate; random pulses: no VALID, no E06",
          ok, d + fmt("%d cases", n));
  }
  {
    // accepted behaviour unchanged: ppr-1 hump (two pulses per revolution, ambiguous) trips E06 at about half the limit
    std::string d; bool ok = true;
    for (double a2 : {0.56, 0.60, 0.64, 0.70, 1.0, 2.0}) {
      RpmV2 r; r.configure(1, 40, 152000.0f, true);
      const Fn rp = [](double t) { const double s = t / 1e6; return s < 2 ? 42000.0 : std::min(200000.0, 42000.0 + 30000.0 * (s - 2)); };
      double th = 0, last = 0; auto v = [&](double t) { th += rp(t) / 60e6 * (t - last); last = t; return std::sin(2 * M_PI * th) + a2 * std::sin(4 * M_PI * th); };
      ERun R = runEdges(r, analogEdges(v, 0, 4e6, 0, 0.01), 4e6, fuelCfg());
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      const bool g = at >= 0.48 * 152000 && at <= 0.55 * 152000 && R.e06Rpm > 152000.0f;
      ok = ok && g; d += fmt("a2 %.2f: E06 at true %.0f (%.0f); ", a2, at, R.e06Rpm);
    }
    check(o, "P12f", "ppr 1 + 2-theta hump (a2 0.56..2.0), ramp from 42k: E06 at 0.48..0.55 x limit on 2 x (ambiguous two-pulse train, unchanged)", ok, d);
  }
  {
    // a lost every-2nd pulse stays ambiguous with the E06 value on 2 x (ppr 1 and 2, qualified at 100k, from 6 s)
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) {
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      const std::vector<PulseSpec> ps = ppr == 1 ? std::vector<PulseSpec>{{0, 0.5}} : std::vector<PulseSpec>{{0, 0.25}, {0.5, 0.25}};
      long cnt = 0;
      std::vector<std::pair<double, double>> v2;
      for (const auto& p : shaftIntervals(spool(100000), 0, 9e6, ps)) if (p.first < 6e6 || (cnt++ & 1) == 0) v2.push_back(p);
      ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5; k.drive = t < 1.5; return k; };
      ERun R = runEdges(r, fromIntervals(v2), 9e6, c);
      const double end = R.e07 > 0 ? R.e07 : 9.0;
      const int n = R.n(6.15, end), amb = R.count([](const ERow& x) { return x.amb && within(x.e06, 100000, 0.05); }, 6.15, end);
      const int half = R.count([](const ERow& x) { return x.st == RpmV2::VALID && x.rpm < 75000; }, 6.0);
      const bool g = R.qual > 0 && n >= 10 && amb == n && half == 0 && R.e07 >= 7.5 && R.e07 <= 8.1;
      ok = ok && g; d += fmt("ppr %d: AMBIG with E06 value 2 x %d/%d, half-speed VALID %d, E07 %.2f; ", ppr, amb, n, half, R.e07);
    }
    check(o, "P12g", "qualified 100k, every 2nd pulse lost (ppr 1/2): AMBIG with the E06 value on 2 x (= truth), never VALID at half speed, E07 after 1.5 s", ok, d);
  }
  {
    // fast path on the pair candidate: 0.90 x limit (ppr 2: true speed; ppr 1: 0.45 x, value 2 x), step to 1.08 x
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) for (int flt : {20, 40}) {
      const double L = 152000, a = ppr == 2 ? 0.90 * L : 0.45 * L, b = ppr == 2 ? 1.08 * L : 0.54 * L;
      RpmV2 r; r.configure((uint8_t)ppr, (uint32_t)flt, (float)L, true);
      ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double t) { return t < 2.005e6 ? a : b; }, 0, 3e6, {{0, 0.22}, {0.40, 0.22}}, 0.001, 3)), 3e6, fuelCfg());
      const double dt = R.e06 - 2.005;
      const bool g = R.e06 >= 2.005 && dt <= 0.045 && R.e06Rpm > (float)L;
      ok = ok && g; d += fmt("ppr %d f%d: E06 +%.0f ms (%.0f); ", ppr, flt, dt * 1e3, R.e06Rpm);
    }
    check(o, "P12h", "fast path on the pair candidate (B at 40 %): 0.90 x limit -> step to 1.08 x: E06 <= 45 ms (ppr 2 true speed, ppr 1 on 2 x)", ok, d);
  }
  {
    // (INFO) every 3rd pulse lost from the start: never acquired; the pair rule reads 2/3 x (two pulses per 3 periods)
    std::string d;
    for (int ppr : {1, 2}) {
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      const std::vector<PulseSpec> ps = ppr == 1 ? std::vector<PulseSpec>{{0, 0.5}} : std::vector<PulseSpec>{{0, 0.25}, {0.5, 0.25}};
      long cnt = 0;
      std::vector<std::pair<double, double>> v2;
      for (const auto& p : shaftIntervals(spool(100000), 0, 8e6, ps)) if (cnt++ % 3 != 2) v2.push_back(p);
      ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5; k.drive = t < 1.5; return k; };
      ERun R = runEdges(r, fromIntervals(v2), 8e6, c);
      d += fmt("ppr %d: VALID %d, AMBIG %d of %d rows at 100k, E06 value %.0f; ", ppr, R.count([](const ERow& x) { return x.st == RpmV2::VALID; }, 5.0),
               R.count([](const ERow& x) { return x.amb; }, 5.0), R.n(5.0), R.rows.back().e06);
    }
    info(o, "P12i", "[known limit] every 3rd pulse lost from the start (not a shaft pattern): never VALID; the pair rule reads 2/3 x, E06 at 1.5 x limit", d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P13 contact bounce: ppr 1, one bounce of floor + 2 us at the rising or the falling edge (duty 40 %) of a qualified
// engine up to 140k (structure <= 20 % of the period): VALID, CHATTER, no pair, no trip; ppr 2, a bounce at the
// rising edge whose structure spans 12..14 % of the period: VALID.
static Fn bounceRpm(double tgt) {
  return [tgt](double tUs) {
    const double t = tUs / 1e6;
    if (t < 2) return 1000.0 + 9500.0 * t;
    if (t < 3) return 20000 + 22000 * (t - 2);
    if (t < 5) return 42000.0;
    if (t < 8) return 42000 + (tgt - 42000) * (t - 5) / 3;
    return tgt;
  };
}
static ERun bounceRun(double tgt, int where, double a, double T, double duty = 0.4) {
  RpmV2 r; r.configure(1, 40, 160000.0f, true);
  const Fn rp = bounceRpm(tgt);
  std::vector<std::pair<double, double>> iv; double t = 0; std::mt19937 rng(5); std::normal_distribution<double> g(0, 1);
  while (t < T) {
    const double P = 60e6 / rp(t), s = t + g(rng) * 0.001 * P, f = s + duty * P;
    if (t >= 8.5e6 && where == 0) { iv.push_back({s, s + a}); iv.push_back({s + 2 * a, f}); }
    else if (t >= 8.5e6 && where == 1) { iv.push_back({s, f}); iv.push_back({f + a, f + 2 * a}); }
    else iv.push_back({s, f});
    t += P;
  }
  ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double tt) { ECtl k; k.fuel = tt >= 1.5; k.drive = tt < 3.0; return k; };
  return runEdges(r, fromIntervals(iv), T, c);
}
static void tBounce(TestOut& o) {
  {
    std::string d; bool ok = true;
    for (int where : {0, 1}) for (double tgt : {80000.0, 100000.0, 120000.0, 135000.0, 140000.0}) {
      ERun R = bounceRun(tgt, where, 42.0, 11e6);
      const int n = R.n(8.7), ch = R.count([](const ERow& x) { return x.sh == RpmV2::SH_CHATTER; }, 8.7);
      const int good = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && within(x.rpm, tgt, 0.05); }, 8.7);
      const int pr = R.count([](const ERow& x) { return x.sh == RpmV2::SH_PAIR || x.amb; }, 8.7);
      const bool g = R.qual > 0 && good == n && ch == n && pr == 0 && R.e06 < 0 && R.e07 < 0;
      ok = ok && g;
      if (!g) d += fmt("[%s %.0fk: VALID correct %d CHATTER %d pair/AMBIG %d of %d, E06 %.2f E07 %.2f] ", where ? "fall" : "rise", tgt / 1000, good, ch, pr, n, R.e06, R.e07);
    }
    check(o, "P13a", "ppr 1 floor 40, one 42+42 us bounce at the rising / falling edge (duty 40 %), qualified, 80k..140k: VALID within 5 %, CHATTER, never pair/AMBIG, no E06/E07",
          ok, d + "10 cases (structure 11..20 % of the period)");
  }
  {
    // the near window of the chatter rule ends at 20 % of the period: beyond it the structure is not chatter
    std::string d; bool ok = true;
    for (int where : {0, 1}) {
      ERun R = bounceRun(150000.0, where, 42.0, 11e6);
      const int n = R.n(8.7), amb = R.count([](const ERow& x) { return x.amb; }, 8.7);
      const int ch = R.count([](const ERow& x) { return x.sh == RpmV2::SH_CHATTER || x.st == RpmV2::VALID; }, 8.7);
      const bool g = n > 0 && amb == n && ch == 0 && (R.e06 >= 0 || R.e07 >= 0);
      ok = ok && g;
      d += fmt("%s: AMBIG %d/%d, CHATTER or VALID %d, E06 %.2f (%.0f), E07 %.2f; ", where ? "fall" : "rise", amb, n, ch, R.e06, R.e06Rpm, R.e07);
    }
    check(o, "P13c", "ppr 1 floor 40, the same bounce at 150k (structure 21 % of the period): never CHATTER or VALID (ambiguous), fuel cut", ok, d);
  }
  {
    // duty 50 %: the relative floor (about 57 us) removes the 43 us bounce runs from train (b), so the near window
    // decides: a 43+43 us bounce at 150k spans 21.5 % of the period, beyond the 20 % cap (2 x floor + 10 us = 22.5 %)
    std::string d; bool ok = true;
    for (int where : {0, 1}) {
      ERun R = bounceRun(150000.0, where, 43.0, 10e6, 0.5);
      const int n = R.n(8.7), amb = R.count([](const ERow& x) { return x.amb; }, 8.7);
      const int ch = R.count([](const ERow& x) { return x.sh == RpmV2::SH_CHATTER || x.st == RpmV2::VALID; }, 8.7);
      const bool g = n > 0 && amb == n && ch == 0;
      ok = ok && g; d += fmt("%s: AMBIG %d/%d, CHATTER or VALID %d, E06 %.2f, E07 %.2f; ", where ? "fall" : "rise", amb, n, ch, R.e06, R.e07);
    }
    check(o, "P13e", "ppr 1 floor 40, duty 50 %, a 43+43 us bounce at the rising / falling edge at 150k (21.5 % of the period, "
          "the near window ends at 20 %): never CHATTER or VALID (ambiguous)", ok, d);
  }
  {
    std::string d; bool ok = true;
    const std::pair<double, double> cases[] = {{30000, 60}, {30000, 65}, {30000, 70}, {42000, 45}, {42000, 50}};
    for (const auto& cs : cases) {
      const double rpm = cs.first, seg = cs.second;
      RpmV2 r; r.configure(2, 40, 152000.0f, true);
      std::vector<std::pair<double, double>> v2;
      for (const auto& p : shaftIntervals([&](double) { return rpm; }, 0, 4e6, {{0, 0.2}, {0.5, 0.2}}, 0.001, 3)) {
        v2.push_back({p.first, p.first + seg}); v2.push_back({p.first + 2 * seg, p.second});
      }
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
      ERun R = runEdges(r, fromIntervals(v2), 4e6, c);
      const int n = R.n(0.5), good = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && within(x.rpm, rpm, 0.02); }, 0.5);
      const bool g = good == n && R.count([](const ERow& x) { return x.amb; }, 0.5) == 0 && R.e06 < 0;
      ok = ok && g; d += fmt("%.0fk %.0f us (%.0f %% of T): VALID %d/%d; ", rpm / 1000, seg, 200.0 * seg / (60e6 / rpm / 2), good, n);
    }
    check(o, "P13b", "ppr 2 floor 40, one bounce at the rising edge spanning 12..14 % of the period: VALID correct, never AMBIG", ok, d);
  }
  {
    // the bounce reads as two pulses per period (2 x): ambiguous, never VALID, the E06 value is the pair value; on a ramp
    // E06 trips at about half the limit (conservative over-read)
    std::string d; bool ok = true;
    for (double seg : {42.0, 50.0}) for (double rpm : {60000.0, 80000.0}) {
      RpmV2 r; r.configure(2, 40, 152000.0f, true);
      std::vector<std::pair<double, double>> v2;
      for (const auto& p : shaftIntervals([&](double) { return rpm; }, 0, 4e6, {{0, 0.2}, {0.5, 0.2}}, 0.001, 3)) {
        v2.push_back({p.first, p.first + seg}); v2.push_back({p.first + 2 * seg, p.second});
      }
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
      ERun R = runEdges(r, fromIntervals(v2), 4e6, c);
      const int n = R.n(0.5), amb = R.count([](const ERow& x) { return x.amb; }, 0.5), val = R.count([](const ERow& x) { return x.st == RpmV2::VALID; }, 0.5);
      const int two = R.count([&](const ERow& x) { return within(x.e06, 2 * rpm, 0.02); }, 0.5);
      const bool g = n > 0 && amb == n && val == 0 && two == n && (R.e06 >= 0) == (2 * rpm > 152000);
      ok = ok && g; d += fmt("%.0fk %.0f us (%.0f %%): AMBIG %d/%d VALID %d E06 value 2 x %d E06 %s; ", rpm / 1000, seg, 200.0 * seg / (60e6 / rpm / 2), amb, n, val, two, R.e06 >= 0 ? "Y" : "N");
    }
    {
      RpmV2 r; r.configure(2, 40, 152000.0f, true);
      const Fn rp = [](double tUs) { return rampUs(tUs, 1.0, 3.0, 60000, 100000); };   // bounce 45 us: 18..30 % of the period
      std::vector<std::pair<double, double>> v2;
      for (const auto& p : shaftIntervals(rp, 0, 4e6, {{0, 0.2}, {0.5, 0.2}}, 0.001, 3)) { v2.push_back({p.first, p.first + 45}); v2.push_back({p.first + 90, p.second}); }
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
      ERun R = runEdges(r, fromIntervals(v2), 4e6, c);
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      const int val = R.count([](const ERow& x) { return x.st == RpmV2::VALID; }, 0.5);
      const bool g = val == 0 && at >= 0.50 * 152000 && at <= 0.56 * 152000;
      ok = ok && g; d += fmt("ramp 60k -> 100k, 45 us: VALID %d, E06 at true %.0f (%.3f x limit)", val, at, at / 152000);
    }
    check(o, "P13d", "ppr 2, a bounce at the rising edge spanning 15..30 % of the period (read 2 x): never VALID, E06 value = the pair value, E06 at 0.50..0.56 x limit on a ramp", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P14 random pulse loss (30 %) during ramps of a qualified engine (ppr 1, floor 40, limit 160k): no false E07, mostly
// VALID, never VALID below 0.75 x truth; 12 seeds per ramp.
static void tLossRamp(TestOut& o) {
  std::string d; bool ok = true;
  for (double rate : {10000.0, 25000.0, 50000.0, -25000.0, -50000.0}) {
    int trips = 0, rows = 0, valid = 0, low = 0;
    for (int s = 0; s < 12; s++) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      const Fn rp = [rate](double tUs) {
        const double t = tUs / 1e6;
        if (t < 2) return 1000.0 + 9500.0 * t;
        if (t < 3) return 20000 + 22000 * (t - 2);
        if (rate < 0) { if (t < 4) return 42000 + 78000 * (t - 3); if (t < 5) return 120000.0; return std::max(42000.0, 120000 + rate * (t - 5)); }
        if (t < 5) return 42000.0;
        return std::min(120000.0, 42000 + rate * (t - 5));
      };
      std::vector<std::pair<double, double>> iv; double t = 0;
      std::mt19937 rng((unsigned)(s * 31 + 7)); std::uniform_real_distribution<double> u(0, 1); std::normal_distribution<double> g(0, 1);
      while (t < 11e6) { const double P = 60e6 / rp(t), st = t + g(rng) * 0.001 * P; if (!(t >= 4.7e6 && u(rng) < 0.30)) iv.push_back({st, st + 0.3 * P}); t += P; }
      ECfg c; c.loopJitterMs = 1.0; c.seed = (unsigned)s + 1; c.ctl = [](double tt) { ECtl k; k.fuel = tt >= 1.5; k.drive = tt < 3.0; return k; };
      ERun R = runEdges(r, fromIntervals(iv), 11e6, c);
      if (R.e07 >= 0 || R.qual < 0) trips++;
      for (const ERow& x : R.rows) if (x.t >= 4.7) { rows++; if (x.st == RpmV2::VALID) { valid++; if (x.rpm < 0.75 * rp(x.t * 1e6)) low++; } }
    }
    const bool g = trips == 0 && low == 0 && valid >= 0.85 * rows;
    ok = ok && g; d += fmt("%+.0fk RPM/s: E07 (or not qualified) in %d of 12, VALID %d/%d, low %d; ", rate / 1000, trips, valid, rows, low);
  }
  check(o, "P14a", "30 % random pulse loss during ramps of +10k/+25k/+50k/-25k/-50k RPM/s, qualified engine, 12 seeds each: no E07, >= 85 % VALID, never VALID below 0.75 x", ok, d);
}

// ------------------------------------------------------------------------------------------------------------
// P15 boundaries: the mid-period exclusion of the chatter rule (30..70 %), the fast-path guards (5 explained intervals,
// plausibility cap), the trust step limit (a 25 % jump in 100 ms is a new episode), re-acquisition after a dropout.
static void tBounds(TestOut& o) {
  {
    // ppr 2, the second pulse merges with A in train (b) and its structure hugs the (b) fall, at 31..33 % (A 25 %) or
    // 66..68 % (A 60 %) of the revolution: ambiguous (never CHATTER = 0.5 x); limit 80k: E06 at 90k, none at 60k
    std::string d; bool ok = true;
    for (int mir : {0, 1}) for (double pB : {0.31, 0.33}) for (double rpm : {60000.0, 90000.0}) {
      const double wA = mir ? 0.60 : 0.25, p = mir ? pB + 0.35 : pB;
      RpmV2 r; r.configure(2, 20, 80000.0f, true);
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double) { ECtl k; k.fuel = true; return k; };
      ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, 3e6, {{0, wA}, {p, 0.04}}, 0.001, 3)), 3e6, c);
      const int ch = R.count([](const ERow& x) { return x.sh == RpmV2::SH_CHATTER; }, 0.5);
      const int low = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && x.rpm < 0.75 * rpm; }, 0.5);
      const bool g = ch == 0 && low == 0 && (rpm > 80000 ? R.e06 >= 0 : R.e06 < 0);
      ok = ok && g;
      if (!g) d += fmt("[A %.2f B at %.2f %.0fk: CHATTER %d low VALID %d E06 %.2f] ", wA, p, rpm / 1000, ch, low, R.e06);
    }
    check(o, "P15a", "ppr 2, B (4 %) 6..8 % after the end of A at 31..33 % / 66..68 % of the revolution (mid-period boundary): never CHATTER, never VALID below 0.75 x, E06 above the limit",
          ok, d + "8 cases (60k and 90k, limit 80k)");
  }
  {
    // fast path armed at 0.90 x (VALID, fuel on); at 2.005 s (before the next evaluation): (1) 4 of 8 intervals at
    // 1.05 x limit, 4 unexplained -> no trip; (2) a consistent train at 450k (> plausibility cap) -> no trip;
    // control: 380k -> trip
    const double L1 = 160000, m = 60e6 / (1.05 * L1);
    RpmV2 r; r.configure(1, 40, (float)L1, true);
    std::vector<std::pair<double, double>> iv; double t = 0; int i = 0;
    while (t < 2.5e6) { const double P = t < 2.005e6 ? 60e6 / (0.9 * L1) : ((i++ % 4) < 2 ? m : 0.7 * m); iv.push_back({t, t + 0.5 * P}); t += P; }
    ERun R = runEdges(r, fromIntervals(iv), 2.5e6, fuelCfg());
    std::string d = fmt("4 of 8 explained above the limit: E06 %.3f; ", R.e06);
    bool ok = R.e06 < 0 && R.count([](const ERow& x) { return x.st == RpmV2::VALID; }, 1.5, 2.0) == 6;
    for (double hi : {450000.0, 380000.0}) {
      const double L2 = 250000; RpmV2 r2; r2.configure(1, 20, (float)L2, true);
      ERun R2 = runEdges(r2, fromIntervals(shaftIntervals([&](double tt) { return tt < 2.005e6 ? 0.9 * L2 : hi; }, 0, 2.5e6, {{0, 0.5}})), 2.5e6, fuelCfg());
      ok = ok && (hi > 400000 ? R2.e06 < 0 : (R2.e06 >= 2.005 && R2.e06 <= 2.05));
      d += fmt("%.0fk: E06 %.3f; ", hi / 1000, R2.e06);
    }
    check(o, "P15b", "fast path: 4 of 8 intervals explained above the limit -> no trip; 450k train (above the 400k plausibility cap) -> no trip; 380k -> trip <= 45 ms", ok, d);
  }
  {
    // trusted 100k, the train jumps by 25 % right after an evaluation (250k RPM/s): new episode, untrusted; 10 %: kept
    std::string d; bool ok = true;
    for (double j : {1.25, 1.10}) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      const double tS = 7.001;
      ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double t) { return t < tS * 1e6 ? spool(100000)(t) : 100000.0 * j; }, 0, 9e6, {{0, 0.5}})), 9e6,
                        [] { ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5; k.drive = t < 1.5; return k; }; return c; }());
      const int trB = R.count([](const ERow& x) { return x.trusted; }, 6.5, 7.0), trA = R.count([](const ERow& x) { return x.trusted; }, 7.05);
      const int vA = R.count([&](const ERow& x) { return x.st == RpmV2::VALID && within(x.rpm, 100000.0 * j, 0.02); }, 7.05), n = R.n(7.05);
      const bool g = trB >= 5 && vA == n && (j > 1.2 ? trA == 0 : trA == n);
      ok = ok && g; d += fmt("x%.2f: trusted before %d, after %d of %d (VALID %d); ", j, trB, trA, n, vA);
    }
    check(o, "P15c", "trusted 100k, jump by 25 % within one evaluation: VALID, new untrusted episode; 10 %: trust kept", ok, d);
  }
  {
    // dropout (no edges) of 1.0 s at 100k (qualified, fuel off at the dropout), return at 0.60 / 0.45 x: the stop ends
    // the step-reference chain -> VALID again once the reference has expired (<= 1.2 s after the return)
    std::string d; bool ok = true; std::string inf;
    for (int ppr : {1, 2}) for (int fuel : {0, 1}) for (double D : {1.0, 0.3}) for (double r2f : {0.60, 0.45}) {
      const double r1 = 100000, r2 = r2f * r1;
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      const Fn rp = [&](double tUs) {
        const double t = tUs / 1e6;
        if (t < 2) return 1000.0 + 9500.0 * t;
        if (t < 3) return 20000 + 22000 * (t - 2);
        if (t < 5) return 42000.0;
        if (t < 6) return 42000 + (r1 - 42000) * (t - 5);
        return t < 8 + D ? r1 : r2;
      };
      std::vector<std::pair<double, double>> iv;
      for (const auto& p : shaftIntervals(rp, 0, 13e6, {{0, 0.3}, {0.5, 0.3}}, 0.001, 2, [&](long, int k) { return ppr == 2 || k == 0; }))
        if (p.first < 8e6 || p.first >= (8 + D) * 1e6) iv.push_back(p);
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [&](double t) { ECtl k; k.fuel = t >= 1.5 && (fuel || t < 8.0); k.drive = t < 3.0; return k; };
      ERun R = runEdges(r, fromIntervals(iv), 13e6, c);
      double back = -1; for (const ERow& x : R.rows) if (x.t > 8 + D && x.st == RpmV2::VALID && within(x.rpm, r2, 0.03)) { back = x.t - 8 - D; break; }
      const std::string line = fmt("ppr %d fuel %d D %.1f -> %.2f x: VALID again %+.2f s, E07 %.2f; ", ppr, fuel, D, r2f, back, R.e07);
      if (D < 0.5) { if (r2f > 0.5) inf += line; continue; }
      if (fuel) { inf += line; continue; }
      const bool g = R.qual > 0 && back >= 0 && back <= 1.2;
      ok = ok && g; d += line;
    }
    check(o, "P15d", "dropout 1.0 s at 100k (qualified), return at 0.60 / 0.45 x (ppr 1/2, fuel off): VALID again <= 1.2 s after the return", ok, d);
    info(o, "P15e", "[known limit] after a 0.3 s dropout a return at 0.6 x reads as a lost every-2nd pulse: no VALID while the train continues (E07 with fuel); 1.0 s with fuel: E07 first", inf);
  }
  {
    // dropout 0.3 s at 100k, the train returns at the same speed with every 2nd pulse missing: ambiguous, E06 value 2 x
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) {
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      const std::vector<PulseSpec> ps = ppr == 1 ? std::vector<PulseSpec>{{0, 0.3}} : std::vector<PulseSpec>{{0, 0.3}, {0.5, 0.3}};
      long cnt = 0; std::vector<std::pair<double, double>> iv;
      for (const auto& p : shaftIntervals(spool(100000), 0, 11e6, ps)) {
        if (p.first < 8e6) iv.push_back(p);
        else if (p.first >= 8.3e6 && (cnt++ & 1) == 0) iv.push_back(p);
      }
      ECfg c; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5; k.drive = t < 1.5; return k; };
      ERun R = runEdges(r, fromIntervals(iv), 11e6, c);
      const double end = R.e07 > 0 ? R.e07 : 11.0;
      const int n = R.n(8.45, end), amb = R.count([](const ERow& x) { return x.amb && within(x.e06, 100000, 0.05); }, 8.45, end);
      const int half = R.count([](const ERow& x) { return x.st == RpmV2::VALID && x.rpm < 75000; }, 8.0);
      const bool g = n >= 8 && amb == n && half == 0;
      ok = ok && g; d += fmt("ppr %d: AMBIG with E06 value 2 x %d/%d, half-speed VALID %d, E07 %.2f; ", ppr, amb, n, half, R.e07);
    }
    check(o, "P15f", "dropout 0.3 s at 100k, return at the same speed with every 2nd pulse missing (ppr 1/2): AMBIG with E06 value 2 x, never VALID at half speed", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P16 holds and guards: a non-VALID gap with continuing edges keeps the qualification run for <= 500 ms only; an edge
// rate collapsed below 1/4 of the rate at the last VALID is not "edges continue" (no hold, no fast E07); the storm
// guard leaves a chattering but measurable signal alone when the loop runs every 100 us; configure() never leaves the
// relative floor below the configured floor.
static void tHolds(TestOut& o) {
  {
    // spool-up to 42k (trusted), fuel from 1.5 s (qualification run from about 2.5 s); at 3.6 s every 2nd pulse is lost
    // for G s (not VALID, edges continue), then the train is complete again
    std::string d; bool ok = true;
    for (double G : {0.3, 0.8}) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      const Fn rp = [](double tUs) { const double t = tUs / 1e6; return t < 2 ? 1000.0 + 9500.0 * t : t < 3 ? 20000 + 22000 * (t - 2) : 42000.0; };
      long cnt = 0; std::vector<std::pair<double, double>> iv;
      for (const auto& p : shaftIntervals(rp, 0, 8e6, {{0, 0.3}}, 0.001, 3))
        if (p.first < 3.6e6 || p.first >= (3.6 + G) * 1e6 || (cnt++ & 1) == 0) iv.push_back(p);
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 1.5; k.drive = t < 3.0; return k; };
      ERun R = runEdges(r, fromIntervals(iv), 8e6, c);
      const double back = 3.6 + G;
      const int nv = R.count([](const ERow& x) { return x.st != RpmV2::VALID; }, 3.75, back - 0.05), n = R.n(3.75, back - 0.05);
      const bool g = nv == n && n > 0 && R.e07 < 0 && (G < 0.5 ? (R.qual > 0 && R.qual <= 4.7) : (R.qual >= back + 1.9 && R.qual <= back + 2.4));
      ok = ok && g; d += fmt("gap %.1f s: not VALID %d/%d, qualified %.2f (return %.2f), E07 %.2f; ", G, nv, n, R.qual, back, R.e07);
    }
    check(o, "P16a", "qualification run (42k, trusted) interrupted by a non-VALID gap with continuing edges: 0.3 s kept (qualified "
          "2 s after its start), 0.8 s restarted (qualified 2 s after the return)", ok, d);
  }
  {
    // qualified at 140k (limit 160k, >= 85 %): for 0.35 s the shaft signal is replaced by sparse random pulses (150/s,
    // below 1/4 of the edge rate at the last VALID) -> a dropout, no fast E07; control: every 2nd pulse lost for 0.35 s
    // (edges continue at half the rate) -> fast E07
    std::string d; bool ok = true;
    for (int kind : {0, 1}) {
      RpmV2 r; r.configure(1, 40, 160000.0f, true);
      const double g0 = 9.03e6, g1 = 9.38e6;
      long cnt = 0; std::vector<std::pair<double, double>> iv;
      for (const auto& p : shaftIntervals(spool(140000), 0, 10.5e6, {{0, 0.3}}, 0.001, 3))
        if (p.first < g0 || p.first >= g1 || (kind == 1 && (cnt++ & 1) == 0)) iv.push_back(p);
      if (kind == 0) for (const auto& p : poissonPulses(150, 30, 10.5e6, 11)) if (p.first >= g0 && p.first < g1) iv.push_back(p);
      ECfg c; c.loopJitterMs = 1.0; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.5; k.drive = t < 1.5; return k; };
      ERun R = runEdges(r, fromIntervals(iv), 10.5e6, c);
      const bool g = R.qual > 0 && R.qual < 9.0 && (kind == 0 ? R.e07 < 0 : (R.e07 >= 9.03 && R.e07 <= 9.35));
      ok = ok && g; d += fmt("%s: E07 %.2f; ", kind == 0 ? "sparse random pulses (dropout)" : "every 2nd pulse lost", R.e07);
    }
    check(o, "P16b", "qualified at 140k (limit 160k): 0.35 s of sparse random pulses only (edge rate collapsed) -> no fast E07; every 2nd pulse lost for 0.35 s -> fast E07", ok, d);
  }
  {
    // loop every 100 us; ppr 1, floor 20, 57k: 9 sub-floor 4 us pulses before every rising and after every falling edge
    // (38 edges per revolution, 36k edges/s, below the 60k edges/s storm limit; 19 edges within 72 us)
    RpmV2 r; r.configure(1, 20, 160000.0f, true);
    std::vector<std::pair<double, double>> iv;
    const double P = 60e6 / 57000.0;
    for (double s0 = 0; s0 < 4e6; s0 += P) {
      for (int k = 0; k < 9; k++) iv.push_back({s0 + 8 * k, s0 + 8 * k + 4});
      const double f = s0 + 0.5 * P;
      iv.push_back({s0 + 72, f});
      for (int k = 0; k < 9; k++) iv.push_back({f + 4 + 8 * k, f + 8 + 8 * k});
    }
    ECfg c = fuelCfg(); c.loopMs = 0.1; c.loopJitterMs = 0.05;
    ERun R = runEdges(r, fromIntervals(iv), 4e6, c);
    const int n = R.n(1.0), good = R.count([](const ERow& x) { return x.st == RpmV2::VALID && within(x.rpm, 57000, 0.02); }, 1.0);
    check(o, "P16c", "loop every 100 us, 57k with 9 sub-floor bounces at every edge (36k edges/s): storm guard never engages, VALID within 2 %, no trip",
          R.irqOff == 0 && good == n && R.e06 < 0 && R.e07 < 0, fmt("masked windows %ld, VALID %d/%d, ISR %ld", R.irqOff, good, n, R.isr));
  }
  {
    // 55k, duty 50 %, floor 20, limit 60k, fuel off (relative floor 1/5 of the period = 218 us); configure() raises the
    // floor to 250 us between two evaluations: the relative floor follows at once; the measurement continues
    RpmV2 r; r.configure(1, 20, 60000.0f, true);
    bool done = false; uint32_t before = 0, after = 0, cfgFloor = 0;
    ECfg c;
    c.hook = [&](double t, RpmV2& x) {
      if (!done && t >= 2.05) { done = true; before = x.floorUs(); x.configure(1, 250, 60000.0f, true); after = x.floorUs(); cfgFloor = x.minPulseUs(); }
    };
    ERun R = runEdges(r, fromIntervals(shaftIntervals([](double) { return 55000.0; }, 0, 3e6, {{0, 0.5}})), 3e6, c);
    const int n = R.n(2.15), good = R.count([](const ERow& x) { return x.st == RpmV2::VALID && within(x.rpm, 55000, 0.02); }, 2.15);
    check(o, "P16d", "configure() raises the floor (20 -> 250 us) between evaluations: the relative floor is never below the configured floor, measurement continues",
          done && cfgFloor == 250 && before < cfgFloor && after >= cfgFloor && good == n,
          fmt("relative floor %u -> %u us (configured %u), VALID %d/%d", before, after, cfgFloor, good, n));
  }
}

// ------------------------------------------------------------------------------------------------------------
// P17 pair candidate details: on a jittery single-pulse train it reads the mean rate (never 2 x), it ends with the
// pulses, and it is reported ambiguous (SIG=LOST, RNOISE=AMBIG, RPM 0) with its value as the E06 value.
static void tPairRules(TestOut& o) {
  {
    // ppr 1, 90k (limit 160k), every pulse start jittered (normal, sigma 6..10 % of the period): a pair candidate that
    // appears by chance reads the mean pulse rate (2 pulses per neighbour sum = the true speed), never 2 x
    std::string d; bool ok = true;
    for (double j : {0.06, 0.08, 0.10}) {
      RpmV2 r; r.configure(1, 20, 160000.0f, true);
      ECfg c = fuelCfg(); c.loopJitterMs = 1.0;
      ERun R = runEdges(r, fromIntervals(shaftIntervals([](double) { return 90000.0; }, 0, 6e6, {{0, 0.3}}, j, 4)), 6e6, c);
      const int pr = R.count([](const ERow& x) { return x.sh == RpmV2::SH_PAIR; });
      const int bad = R.count([](const ERow& x) { return x.e06 > 0 && !within(x.e06, 90000, 0.10); });
      const bool g = bad == 0 && R.e06 < 0 && R.count([](const ERow& x) { return wrongVal(x, 90000, 0.10); }) == 0;
      ok = ok && g; d += fmt("sigma %.0f %%: PAIR %d, E06 value off by > 10 %% %d, VALID %d/%d, E06 %.2f; ", j * 100, pr, bad,
                             R.count([](const ERow& x) { return x.st == RpmV2::VALID; }), R.n(), R.e06);
    }
    check(o, "P17a", "ppr 1, 90k with heavy pulse jitter (sigma 6..10 % of the period): every E06 value within 10 % of the truth (the pair reads the mean rate, never 2 x), no E06", ok, d);
  }
  {
    // B at 40 % (pair candidate), ppr 1 at 50k / ppr 2 at 100k, fuel on; the pulses stop at 3.0 s: the candidate ends
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) {
      const double rpm = ppr == 2 ? 100000.0 : 50000.0;
      RpmV2 r; r.configure((uint8_t)ppr, 40, 160000.0f, true);
      ERun R = runEdges(r, fromIntervals(shaftIntervals([&](double) { return rpm; }, 0, 3e6, {{0, 0.22}, {0.40, 0.22}}, 0.001, 3)), 4e6, fuelCfg());
      const int before = R.count([](const ERow& x) { return x.sh == RpmV2::SH_PAIR && x.amb; }, 2.0, 2.95), nb = R.n(2.0, 2.95);
      const int after = R.count([](const ERow& x) { return x.amb || x.sh == RpmV2::SH_PAIR || x.e06 > 0; }, 3.15);
      const bool g = before == nb && nb > 0 && after == 0;
      ok = ok && g; d += fmt("ppr %d: PAIR before %d/%d, ambiguous / E06 value after the stop %d/%d; ", ppr, before, nb, after, R.n(3.15));
    }
    check(o, "P17b", "pair candidate (B at 40 %), the pulses stop: ambiguous / E06 value end within 150 ms", ok, d);
  }
  {
    // reported like AMBIG: SIG=LOST, RNOISE=AMBIG, RPM 0, the E06 value = the pair value (ppr 2: the true speed)
    std::string d; bool ok = true;
    for (double sp : {0.40, 0.35, 0.30}) {
      RpmV2 r; r.configure(2, 20, 160000.0f, true);
      ERun R = runEdges(r, fromIntervals(shaftIntervals([](double) { return 60000.0; }, 0, 3e6, {{0, 0.15}, {sp, 0.15}}, 0.001, 3)), 3e6, fuelCfg());
      const int n = R.n(0.5), pr = R.count([](const ERow& x) { return x.sh == RpmV2::SH_PAIR; }, 0.5);
      const int rep = R.count([](const ERow& x) {
        return x.sh == RpmV2::SH_PAIR && x.amb && x.noise == "AMBIG" && x.st == RpmV2::LOST_NOISY && x.rpm == 0.0f && within(x.e06, 60000, 0.02);
      }, 0.5);
      const bool g = n > 0 && pr == n && rep == n;
      ok = ok && g; d += fmt("B at %.0f %%: PAIR %d, reported ambiguous with E06 value 60k %d of %d; ", sp * 100, pr, rep, n);
    }
    check(o, "P17c", "ppr 2 at 60k, B at 30..40 %: shape PAIR, reported SIG=LOST / RNOISE=AMBIG / RPM 0, E06 value = the true speed", ok, d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P18 extra pulses on a VALID engine. A pair candidate that contradicts a reference set by VALID evaluations counts only
// from its second occurrence within 700 ms: short bursts ride through, long bursts read 2 x while they last and are
// released afterwards; a pair that persists (>= 800 ms of occurrences) is a fact and stays.
// Qualified, trusted engine (limit 152k): 300 -> 20k RPM in 1 s, then 60k RPM/s to S; fuel from 0.5 s. Narrow pulses
// (ppr 1 floor 40: 10 % of the revolution; ppr 2 floor 20: 5 %), one extra pulse per period at phase ph of the period
// (ppr 1: 16 % wide, breaks the single train; ppr 2: 5 %) during each burst {start s, length s}.
static Fn burstRpm(double S) { return [S](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300.0 + 19700.0 * t : std::min(S, 20000.0 + 60000.0 * (t - 1.0)); }; }
static ERun burstRun(int ppr, double S, double ph, const std::vector<std::pair<double, double>>& bursts, double T, unsigned seed) {
  const Fn rp = burstRpm(S);
  RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
  auto iv = shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
  const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{ph, 0.16}} : std::vector<PulseSpec>{{ph / 2, 0.05}, {0.5 + ph / 2, 0.05}};
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ex, 0.0, 5))
    for (const auto& b : bursts) if (p.first >= b.first * 1e6 && p.first < (b.first + b.second) * 1e6) iv.push_back(p);
  ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = seed;
  return runEdges(r, fromIntervals(iv), T * 1e6, c);
}
// VALID more than 25 % off the truth from `from` on
static int offValid(const ERun& R, const Fn& rp, double from) {
  return R.count([&](const ERow& w) { return w.st == RpmV2::VALID && std::fabs(w.rpm - rp(w.t * 1e6)) > 0.25 * rp(w.t * 1e6); }, from);
}
static double validAgain(const ERun& R, double from) {   // seconds from `from` to the first VALID row, -1 if none
  for (const ERow& w : R.rows) if (w.t >= from && w.st == RpmV2::VALID) return w.t - from;
  return -1;
}

// Short bursts (10..80 ms) at 34 start offsets across one evaluation period: VALID again within 0.3 s, trust kept,
// never VALID off by more than 25 %, no E07; no E06 at ppr 1 and at ppr 2 below half the limit. At ppr 2 the pair value
// (here 2 x the true speed: one extra pulse per period) counts for E06 from its first occurrence: above half the limit
// an E06 is accepted while the burst lasts (or at the evaluation right after it); the share of runs that trip is
// pinned per burst length (10/20 ms: none, 30 ms <= 5 %, 50 ms <= 30 %, 80 ms <= 60 %).
static void tBurstShort(TestOut& o, int ppr) {
  std::string d; bool ok = true; int runs = 0, hit = 0, bad = 0; double worst = 0;
  const double Ds[5] = {0.010, 0.020, 0.030, 0.050, 0.080}; const int cap[5] = {0, 0, 5, 30, 60};
  int trips[5] = {0, 0, 0, 0, 0}, nOver[5] = {0, 0, 0, 0, 0};   // ppr 2 above half the limit: runs with E06 / runs
  for (double fr : {0.30, 0.55, 0.66, 0.90}) for (double ph : {0.2, 0.35, 0.6}) for (int di = 0; di < 5; di++) {
    const double D = Ds[di];
    for (int k = 0; k < 34; k++) {
      const double S = fr * 152000, b0 = 4.0 + 0.1 * k / 34, b1 = b0 + D;
      ERun R = burstRun(ppr, S, ph, {{b0, D}}, b1 + 1.6, (unsigned)k + 1);
      const double back = validAgain(R, b1);
      const bool trusted = R.count([](const ERow& w) { return w.st == RpmV2::VALID && !w.trusted; }, b0) == 0 && R.rows.back().trusted;
      const int off = offValid(R, burstRpm(S), 3.5);
      const bool over = ppr == 2 && fr > 0.5;
      const bool e06ok = R.e06 < 0 || (over && R.e06 >= b0 && R.e06 <= b1 + 0.15);
      const bool g = e06ok && R.e07 < 0 && back >= 0 && back <= 0.3 && trusted && off == 0;
      runs++; hit += R.count([](const ERow& w) { return w.st != RpmV2::VALID; }, b0, b1 + 0.3) > 0;
      if (over) { nOver[di]++; trips[di] += R.e06 >= 0; }
      if (back > worst) worst = back;
      if (!g && bad++ < 4) d += fmt("FAIL %.2f L ph %.2f %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s trusted %d off %d; ", fr, ph, D * 1e3, k, R.e06, R.e07, back, trusted, off);
      ok = ok && g;
    }
  }
  if (ppr == 2) {
    d += "E06 share above 0.5 x limit per length:";
    for (int di = 0; di < 5; di++) {
      const bool g = trips[di] * 100 <= cap[di] * nOver[di];
      ok = ok && g; d += fmt(" %.0f ms %d/%d (max %d %%)%s", Ds[di] * 1e3, trips[di], nOver[di], cap[di], g ? "" : " FAIL");
    }
    d += "; ";
  }
  d += fmt("%d runs, %d with a non-VALID evaluation, %d failing, VALID again after at most %.2f s", runs, hit, bad, worst);
  if (ppr == 1)
    check(o, "P18a", "ppr 1, qualified at 0.30/0.55/0.66/0.90 x limit, one extra pulse per period at 20/35/60 % for 10..80 ms (34 offsets): no E06/E07, VALID within 0.3 s, trusted, never VALID off > 25 %", ok && hit > runs / 2, d);
  else
    check(o, "P18b", "ppr 2, same bursts: no E07, VALID within 0.3 s, trusted, never VALID off > 25 %; no E06 at 0.30 x limit; above 0.5 x limit E06 only during the burst, share per length <= 0/0/5/30/60 %", ok && hit > runs / 2, d);
}
static void tBurstShort1(TestOut& o) { tBurstShort(o, 1); }
static void tBurstShort2(TestOut& o) { tBurstShort(o, 2); }

// Two 50 ms bursts 1.0 / 1.5 s apart: each is a single occurrence (VALID again within 0.3 s after each). No E06 at
// ppr 1; at ppr 2 (pair value above the limit at these speeds) an E06 only while a burst lasts.
static void tBurstTwo(TestOut& o) {
  std::string d; bool ok = true; int runs = 0, bad = 0, e06 = 0;
  for (int ppr : {1, 2}) for (double fr : {0.66, 0.90}) for (double gap : {1.0, 1.5}) for (int k = 0; k < 10; k++) {
    const double S = fr * 152000, b0 = 4.0 + 0.01 * k, b1 = b0 + gap;
    ERun R = burstRun(ppr, S, 0.35, {{b0, 0.05}, {b1, 0.05}}, b1 + 1.5, (unsigned)k + 1);
    const double r0 = validAgain(R, b0 + 0.05), r1 = validAgain(R, b1 + 0.05);
    const bool e06ok = R.e06 < 0 || (ppr == 2 && ((R.e06 >= b0 && R.e06 <= b0 + 0.2) || (R.e06 >= b1 && R.e06 <= b1 + 0.2)));
    const bool g = e06ok && R.e07 < 0 && r0 >= 0 && r0 <= 0.3 && r1 >= 0 && r1 <= 0.3 && offValid(R, burstRpm(S), 3.5) == 0;
    runs++; ok = ok && g; e06 += R.e06 >= 0;
    if (!g && bad++ < 4) d += fmt("FAIL ppr %d %.2f L %.1f s apart offset %d: E06 %.2f E07 %.2f VALID again %+.2f / %+.2f s; ", ppr, fr, gap, k, R.e06, R.e07, r0, r1);
  }
  d += fmt("%d runs, %d failing, ppr 2 runs with E06 during a burst %d", runs, bad, e06);
  check(o, "P18j", "ppr 1/2 at 0.66/0.90 x limit, two 50 ms bursts 1.0 / 1.5 s apart: no E07, VALID within 0.3 s after each, never VALID off > 25 %; no E06 at ppr 1, at ppr 2 only during a burst", ok, d);
}

// Long bursts (150/300/600 ms) and recurring bursts.
static void tBurstLong(TestOut& o) {
  {
    std::string d; bool ok = true; int runs = 0, e06 = 0, bad = 0; double worst = 0, lost = 0;
    for (int ppr : {1, 2}) for (double fr : {0.30, 0.45, 0.55, 0.66}) for (double ph : {0.2, 0.35, 0.6}) for (double D : {0.15, 0.30, 0.60}) {
      for (int k = 0; k < 6; k++) {
        const double S = fr * 152000, b0 = 4.0 + 0.1 * k / 6, b1 = b0 + D;
        ERun R = burstRun(ppr, S, ph, {{b0, D}}, b1 + 2.0, (unsigned)k + 1);
        const double back = validAgain(R, b1);
        const int off = offValid(R, burstRpm(S), 3.5);
        // E06 only above half the limit (the pair reads 2 x) and only while the burst lasts; no E07
        const bool e06ok = R.e06 < 0 || (fr > 0.5 && R.e06 >= b0 && R.e06 <= b1 + 0.15);
        const bool g = off == 0 && e06ok && R.e07 < 0 && (R.e06 >= 0 || (back >= 0 && back <= 1.0));
        runs++; e06 += R.e06 >= 0;
        if (R.e06 < 0 && back > worst) worst = back;
        if (R.e06 < 0 && back + D > lost) lost = back + D;
        if (!g && bad++ < 4) d += fmt("FAIL ppr %d %.2f L ph %.2f %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s off %d; ", ppr, fr, ph, D * 1e3, k, R.e06, R.e07, back, off);
        ok = ok && g;
      }
    }
    d += fmt("%d runs, E06 (during the burst, above 0.5 x limit) %d, %d failing, VALID again after at most %.2f s (%.2f s from the burst start)", runs, e06, bad, worst, lost);
    check(o, "P18c", "ppr 1/2, qualified at 0.30..0.66 x limit, extra pulse for 150/300/600 ms: never VALID off > 25 %, no E07, E06 only above 0.5 x limit during the burst, else VALID within 1.0 s", ok, d);
  }
  {
    std::string d; bool ok = true; int trips = 0, runs = 0;
    for (int ppr : {1, 2}) for (double fr : {0.30, 0.45, 0.66}) for (double ph : {0.2, 0.35, 0.6}) {
      std::vector<std::pair<double, double>> b; for (int i = 0; i < 10; i++) b.push_back({4.0 + 0.3 * i, 0.03});
      const double S = fr * 152000;
      ERun R = burstRun(ppr, S, ph, b, 8.5, 3);
      const int off = offValid(R, burstRpm(S), 3.5);
      runs++; trips += R.e06 >= 0 || R.e07 >= 0; ok = ok && off == 0;
      if (off) d += fmt("FAIL ppr %d %.2f L ph %.2f: VALID off > 25 %% %d rows; ", ppr, fr, ph, off);
    }
    d += fmt("%d runs, ending in E06/E07: %d", runs, trips);
    check(o, "P18d", "ppr 1/2, 30 ms bursts every 300 ms for 3 s at 0.30..0.66 x limit: never VALID off > 25 % (E06/E07 allowed)", ok, d);
  }
}

// ppr 2 with a narrow second pulse B (5 % of the revolution, floor 40): only A is seen at first (VALID at 0.5 x, the
// known limit), then B is seen for >= 1.2 s: a fact, so the single train afterwards keeps reading as a lost every-2nd
// pulse (E06 on 2 x) instead of VALID at 0.5 x. Ramp: B from tB (random loss) until it is filtered above 75k. Steady
// 50k: B for 1.2 s, or 200 ms on / 200 ms off (checked from the second on-phase: the first is a single occurrence);
// then 30k RPM/s.
static void tPairFact(TestOut& o) {
  std::string d; bool ok = true;
  auto one = [&](const Fn& rp, const std::function<bool(double)>& bOn, double lb, unsigned s, double from, const std::string& name) {
    std::mt19937 g(s); std::uniform_real_distribution<double> u(0, 1);
    auto keep = [&](long, int k) { return k == 0 || u(g) >= lb; };
    std::vector<std::pair<double, double>> iv;                  // A always, B while bOn
    for (const auto& p : shaftIntervals(rp, 0, 8e6, {{0, 0.20}, {0.45, 0.05}}, 0.001, 3 + s, keep))
      if (p.second - p.first > 0.15 * 60e6 / rp(p.first) || bOn(p.first / 1e6)) iv.push_back(p);
    RpmV2 r; r.configure(2, 40, 152000.0f, true);
    ECfg c = fuelCfg(0.3); c.loopJitterMs = 1.0; c.seed = s;
    ERun R = runEdges(r, fromIntervals(iv), 8e6, c);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    const int low = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.rpm < 0.75 * rp(w.t * 1e6); }, from);
    const bool g2 = at >= 152000 && at <= 1.05 * 152000 && low == 0;
    ok = ok && g2; d += fmt("%s: E06 at true %.0f, VALID below 0.75 x %d; ", name.c_str(), at, low);
  };
  const Fn ramp = [](double tUs) { const double t = tUs / 1e6; return t < 2.0 ? 40000.0 : std::min(200000.0, 40000.0 + 30000.0 * (t - 2.0)); };
  for (double lb : {0.0, 0.05, 0.10}) for (double tB : {1.5, 1.9}) for (unsigned s : {1u, 2u, 3u})
    one(ramp, [tB](double t) { return t >= tB; }, lb, s, tB + 0.3, fmt("ramp, B from %.1f s, loss %.2f, seed %u", tB, lb, s));
  const Fn steady = [](double tUs) { const double t = tUs / 1e6; return t < 3.5 ? 50000.0 : std::min(200000.0, 50000.0 + 30000.0 * (t - 3.5)); };
  for (unsigned s : {1u, 2u, 3u}) {
    one(steady, [](double t) { return t >= 1.5 && t < 2.7; }, 0.0, s, 1.8, fmt("50k, B 1.5..2.7 s, seed %u", s));
    one(steady, [](double t) { return t >= 1.5 && std::fmod(t - 1.5, 0.4) < 0.2; }, 0.0, s, 2.2, fmt("50k, B 200 ms on / off from 1.5 s, seed %u", s));
  }
  check(o, "P18e", "ppr 2, a narrow second pulse seen for >= 1.2 s after a 0.5 x VALID: E06 within 1.00..1.05 x limit, no VALID below 0.75 x", ok, d);
}

// A burst, then every 2nd pulse lost: the halving is never VALID (E06 on 2 x).
static void tBurstThenLoss(TestOut& o) {
  std::string d; bool ok = true;
  for (int ppr : {1, 2}) for (double gap : {0.0, 1.2, 2.7}) {
    // gap 2.7 s: the burst at 30k, 60k from 5.5 s (the reference kept before the burst is then 0.5 x)
    const double S = 60000, b0 = 4.0, D = 0.3, l0 = b0 + D + gap;
    const Fn rp = gap > 2.0 ? Fn([](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300.0 + 19700.0 * t : t < 5.0 ? std::min(30000.0, 20000.0 + 60000.0 * (t - 1.0))
                                                                                                    : std::min(60000.0, 30000.0 + 60000.0 * (t - 5.0)); })
                            : burstRpm(S);
    RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
    auto iv0 = shaftIntervals(rp, 0, (l0 + 1.6) * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
    std::vector<std::pair<double, double>> iv; long n = 0;
    for (const auto& p : iv0) { if (p.first < l0 * 1e6 || (n % 2) == 0) iv.push_back(p); if (p.first >= l0 * 1e6) n++; }
    const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{0.35, 0.16}} : std::vector<PulseSpec>{{0.175, 0.05}, {0.675, 0.05}};
    for (const auto& p : shaftIntervals(rp, 0, (l0 + 1.6) * 1e6, ex, 0.0, 5)) if (p.first >= b0 * 1e6 && p.first < (b0 + D) * 1e6) iv.push_back(p);
    ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0;
    ERun R = runEdges(r, fromIntervals(iv), (l0 + 1.6) * 1e6, c);
    const int low = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.rpm < 0.75 * rp(w.t * 1e6); }, 3.5);
    const int twoX = R.count([&](const ERow& w) { return w.amb && within(w.e06, S, 0.05); }, l0 + 0.3, l0 + 1.3);
    const bool g = low == 0 && twoX >= 8;
    ok = ok && g; d += fmt("ppr %d, loss %.1f s after the burst: VALID at half speed %d, E06 value 2 x %d/10, E07 %.2f; ", ppr, gap, low, twoX, R.e07);
  }
  check(o, "P18f", "qualified 60k, 300 ms burst, then every 2nd pulse lost (at once / 1.2 s later / burst at 30k and the loss at 60k): never VALID at half speed, E06 value 2 x (the truth)", ok, d);
}

// Random shaft signals through the limit with fuel on (ppr 1/2, one or two pulses per period, random widths, loss,
// bursts of an extra pulse, jitter); case `cs` of series `base`. Returns the run and the true speed.
static ERun fuzzRun(unsigned base, int cs, Fn& rpOut) {
  std::mt19937 g(base * 7919u + (unsigned)cs); std::uniform_real_distribution<double> u(0, 1);
  const int ppr = u(g) < 0.5 ? 1 : 2; const int flt = u(g) < 0.5 ? 20 : 40;
  std::vector<PulseSpec> ps;
  const double kind = u(g);
  if (ppr == 1) {
    if (kind < 0.6) ps = {{0, 0.1 + 0.5 * u(g)}};
    else { const double sp = 0.25 + 0.25 * u(g); ps = {{0, 0.05 + 0.15 * u(g)}, {sp, 0.05 + 0.15 * u(g)}}; }
  } else {
    const double sp = 0.30 + 0.20 * u(g); ps = {{0, 0.05 + 0.2 * u(g)}, {sp, 0.03 + 0.2 * u(g)}};
  }
  const double s0 = 30000 + 40000 * u(g), rate = 10000 + 50000 * u(g), t0 = 2.0;
  const Fn rp = [=](double tus) { const double t = tus / 1e6; return t < t0 ? s0 : std::min(230000.0, s0 + rate * (t - t0)); };
  const double pLoss = u(g) < 0.5 ? 0.0 : 0.4 * u(g);
  std::mt19937 gl((unsigned)cs + 99); std::uniform_real_distribution<double> ul(0, 1);
  (void)u(g);
  auto keep = [&](long, int) { return !(ul(gl) < pLoss); };
  auto iv = shaftIntervals(rp, 0, 9e6, ps, 0.001 + 0.01 * u(g), 3 + cs, pLoss > 0 ? std::function<bool(long, int)>(keep) : nullptr);
  if (u(g) < 0.4) {
    const double ph = 0.1 + 0.8 * u(g), w = 0.03 + 0.12 * u(g), b0 = 1e6 * (1 + 6 * u(g)), D = 1e6 * (0.01 + 0.3 * u(g));
    std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{ph, w}} : std::vector<PulseSpec>{{ph / 2, w / 2}, {0.5 + ph / 2, w / 2}};
    for (auto& p : shaftIntervals(rp, 0, 9e6, ex, 0.0, 5)) if (p.first >= b0 && p.first < b0 + D) iv.push_back(p);
  }
  RpmV2 r; r.configure((uint8_t)ppr, (uint32_t)flt, 152000.0f, true);
  ECfg c; c.loopJitterMs = 1.0; c.seed = (unsigned)cs + 1; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
  rpOut = rp;
  return runEdges(r, fromIntervals(iv), 9e6, c);
}
// ppr 2, two pulses per period (A, B): B absent before tB (A alone reads 0.5 x), then present with random loss, random
// loss of every pulse, ramp through the limit with fuel on; case `cs` of series `base`.
static ERun lateRun(unsigned base, int cs, Fn& rpOut, double& tBOut) {
  std::mt19937 g(base * 104729u + (unsigned)cs); std::uniform_real_distribution<double> u(0, 1);
  const int flt = u(g) < 0.5 ? 20 : 40;
  const double sp = 0.30 + 0.20 * u(g), wA = 0.05 + 0.2 * u(g), wB = 0.03 + 0.2 * u(g);
  const double s0 = 30000 + 40000 * u(g), rate = 10000 + 50000 * u(g), t0 = 2.0, tB = 0.8 + 1.5 * u(g);
  const double pB = 0.6 * u(g), p = u(g) < 0.5 ? 0.0 : 0.15 * u(g);
  const Fn rp = [=](double tus) { const double t = tus / 1e6; return t < t0 ? s0 : std::min(230000.0, s0 + rate * (t - t0)); };
  std::mt19937 gl((unsigned)cs + 7 + base * 1000); std::uniform_real_distribution<double> ul(0, 1);
  double tNow = 0;
  auto rpT = [&](double tus) { tNow = tus; return rp(tus); };
  auto keep = [&](long, int k) { if (ul(gl) < p) return false; if (k == 1) { if (tNow < tB * 1e6) return false; if (ul(gl) < pB) return false; } return true; };
  auto iv = shaftIntervals(rpT, 0, 9e6, {{0, wA}, {sp, wB}}, 0.001 + 0.005 * u(g), 3 + cs, keep);
  RpmV2 r; r.configure(2, (uint32_t)flt, 152000.0f, true);
  ECfg c; c.loopJitterMs = 1.0; c.seed = (unsigned)cs + 1; c.ctl = [](double t) { ECtl k; k.fuel = t >= 0.3; return k; };
  rpOut = rp; tBOut = tB;
  return runEdges(r, fromIntervals(iv), 9e6, c);
}
static void tFuzzCases(TestOut& o) {
  const double L = 152000;
  {
    // E06 no later than 1.05 x limit: series 3 case 145 (ppr 2 after a VALID episode), series 2 case 68
    std::string d; bool ok = true;
    for (auto bc : {std::make_pair(3u, 145), std::make_pair(2u, 68)}) {
      Fn rp; ERun R = fuzzRun(bc.first, bc.second, rp);
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
      ok = ok && at > 0 && at <= 1.05 * L; d += fmt("series %u case %d: E06 %.2f s at true %.0f (%.3f x limit); ", bc.first, bc.second, R.e06, at, at / L);
    }
    check(o, "P18k", "random signal series 3 case 145 / series 2 case 68: E06 no later than 1.05 x limit", ok, d);
  }
  {
    // the second pulse appears late and intermittently after A alone was VALID at 0.5 x: E06 at the limit, never VALID
    // below 0.75 x once it is seen
    Fn rp; double tB = 0; ERun R = lateRun(5, 115, rp, tB);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    const int low = R.count([&](const ERow& w) { return w.st == RpmV2::VALID && w.rpm < 0.75 * rp(w.t * 1e6); }, tB + 0.3);
    check(o, "P18l", "ppr 2, late intermittent second pulse (series 5 case 115): E06 within 1.00..1.05 x limit, no VALID below 0.75 x after it appears",
          at >= L && at <= 1.05 * L && low == 0, fmt("E06 %.2f s at true %.0f (%.3f x limit), B from %.2f s, VALID below 0.75 x %d", R.e06, at, at / L, tB, low));
  }
  {
    // ppr 2, the second pulse intermittent: the reference never comes from VALID evaluations, the pair takes every role
    Fn rp; ERun R = fuzzRun(1, 76, rp);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    check(o, "P18g", "random signal series 1 case 76 (ppr 2, intermittent second pulse): E06 within 1.00..1.05 x limit", at >= L && at <= 1.05 * L, fmt("E06 %.2f s at true %.0f (%.3f x limit)", R.e06, at, at / L));
  }
  {
    // a true pair after 1.7 s without a self-consistent train while accelerating at 42k RPM/s: reachable, not an
    // occurrence (the contradiction test uses 150,000 RPM/s)
    Fn rp; ERun R = fuzzRun(2, 122, rp);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) : 0;
    check(o, "P18h", "random signal series 2 case 122 (true pair after a long ambiguous stretch while accelerating): E06 within 1.20 x limit", at >= L && at <= 1.20 * L, fmt("E06 %.2f s at true %.0f (%.3f x limit)", R.e06, at, at / L));
  }
  {
    std::string d;
    for (int cs : {112, 144, 230}) {
      Fn rp; ERun R = fuzzRun(1, cs, rp);
      double mx = 0; for (double t = 0; t < 9; t += 0.1) mx = std::max(mx, rp(t * 1e6));
      d += fmt("case %d: E06 %.2f s at true %.0f (%.3f x limit), highest true %.3f x limit; ", cs, R.e06, R.e06 >= 0 ? rp(R.e06 * 1e6) : 0.0, R.e06 >= 0 ? rp(R.e06 * 1e6) / L : 0.0, mx / L);
    }
    info(o, "P18i", "random signal series 1, cases 112/144/230: E06 time and true speed", d);
  }
}

// ------------------------------------------------------------------------------------------------------------
// P18m..P18ag: the contradiction band, the pair value at ppr 2 for E06 from its first occurrence (window path, fast
// path, memory of LOSS_MS), occurrences while a pair is established, and the edges of the hypothesis.

// Noise lead-in (burstRun shapes): one extra pulse per period at a random phase (15..85 % of the period) for nz s, then
// 100 ms at a stable phase ph (35 %; at ppr 2 the stable pulse is present from the start of the disturbance).
static ERun noiseRun(int ppr, double S, double nz, int k, double ph = 0.35) {
  const Fn rp = burstRpm(S);
  const double b0 = 4.0 + 0.1 * k / 40, b1 = b0 + nz + 0.1, T = b1 + 2.2;
  RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
  auto iv = shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
  const double wx = ppr == 1 ? 0.16 : 0.05;
  const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{ph, 0.16}} : std::vector<PulseSpec>{{ph / 2, 0.05}, {0.5 + ph / 2, 0.05}};
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ex, 0.0, 5))
    if (p.first >= (ppr == 1 ? b0 + nz : b0) * 1e6 && p.first < b1 * 1e6) iv.push_back(p);
  std::mt19937 g(77u + (unsigned)k); std::uniform_real_distribution<double> u(0.15, 0.85);
  for (double t = b0 * 1e6; t < (b0 + nz) * 1e6;) {
    const double Tp = 60e6 / rp(t) / ppr, x = t + u(g) * Tp;
    iv.push_back({x, x + wx * 60e6 / rp(t)}); t += Tp;
  }
  ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
  return runEdges(r, fromIntervals(iv), T * 1e6, c);
}
static void tNoiseLead(TestOut& o) {
  std::string d; bool ok = true; int runs = 0, bad = 0, e06hi = 0; double worst = 0;
  for (int ppr : {1, 2}) for (double fr : {0.30, 0.40, 0.49, 0.55, 0.66}) for (double nz : {0.2, 0.3, 0.5}) for (int k = 0; k < 40; k++) {
    const double S = fr * 152000, b0 = 4.0 + 0.1 * k / 40, b1 = b0 + nz + 0.1;
    ERun R = noiseRun(ppr, S, nz, k);
    const double back = validAgain(R, b1);
    const int off = offValid(R, burstRpm(S), 3.5);
    const bool low = fr < 0.5;
    const bool g = R.e07 < 0 && off == 0 && (!low || (R.e06 < 0 && back >= 0 && back <= 1.0));
    runs++; ok = ok && g; e06hi += !low && R.e06 >= 0;
    if (low && back > worst) worst = back;
    if (!g && bad++ < 4) d += fmt("FAIL ppr %d %.2f L noise %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s off %d; ", ppr, fr, nz * 1e3, k, R.e06, R.e07, back, off);
  }
  d += fmt("%d runs, %d failing, below 0.5 x limit VALID again after at most %.2f s, E06 above 0.5 x limit %d", runs, bad, worst, e06hi);
  check(o, "P18m", "ppr 1/2, qualified, 200/300/500 ms of an extra pulse at random phases then 100 ms at 35 % (40 offsets): no E07, never VALID off > 25 %; below 0.5 x limit no E06 and VALID within 1.0 s", ok, d);
}
// Idle speeds (0.20..0.25 x limit), ppr 1: a doubling of a reference set by VALID evaluations is never a plausible
// step there (the pair value is the over-read), so the lead-in does not lock the reading. ppr 2 at idle: P18ag (INFO).
static void tNoiseIdle(TestOut& o) {
  for (double ph : {0.35, 0.50}) {
    std::string d; bool ok = true; int runs = 0, bad = 0; double worst = 0;
    for (double fr : {0.20, 0.23, 0.25}) for (double nz : {0.2, 0.3, 0.5}) for (int k = 0; k < 40; k++) {
      const double S = fr * 152000, b1 = 4.0 + 0.1 * k / 40 + nz + 0.1;
      ERun R = noiseRun(1, S, nz, k, ph);
      const double back = validAgain(R, b1);
      const int off = offValid(R, burstRpm(S), 3.5);
      const bool g = R.e07 < 0 && R.e06 < 0 && off == 0 && back >= 0 && back <= 1.0;
      runs++; ok = ok && g; worst = std::max(worst, back);
      if (!g && bad++ < 4) d += fmt("FAIL %.2f L noise %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s off %d; ", fr, nz * 1e3, k, R.e06, R.e07, back, off);
    }
    d += fmt("%d runs, %d failing, VALID again after at most %.2f s", runs, bad, worst);
    if (ph < 0.4) check(o, "P18m1", "ppr 1 at 0.20/0.23/0.25 x limit (idle), 200/300/500 ms of an extra pulse at random phases then 100 ms at 35 %: no E06/E07, never VALID off > 25 %, VALID within 1.0 s", ok, d);
    else check(o, "P18m2", "ppr 1 at 0.20/0.23/0.25 x limit (idle), the same lead-in ending in 100 ms at 50 % (evenly spaced doubling): no E06/E07, never VALID off > 25 %, VALID within 1.0 s", ok, d);
  }
}

// ppr 2, A (20 % of the revolution) always, a narrow second pulse B (6 % at 40 %) only inside the windows {from, to} (s):
// the A train alone reads 0.5 x. 40k RPM until 2 s, then 40k RPM/s up to 1.10 x limit (from 5.18 s). Fuel on from 0.3 s,
// off during [fuelOff, fuelOff + 0.3) when fuelOff >= 0, never on with fuel = false. Without loop jitter the
// evaluations come at every multiple of 100 ms.
static ERun isoRun(const std::vector<std::pair<double, double>>& win, double T, uint32_t bootMs = 0, double fuelOff = -1, bool fuel = true,
                   double jit = 0, unsigned seed = 1) {
  const Fn rp = [](double tUs) { const double t = tUs / 1e6; return t < 2.0 ? 40000.0 : std::min(1.10 * 152000, 40000.0 + 40000.0 * (t - 2.0)); };
  std::vector<std::pair<double, double>> iv;
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, {{0, 0.20}, {0.40, 0.06}}, 0.001, 3 + seed)) {
    bool on = p.second - p.first >= 0.12 * 60e6 / rp(p.first);
    for (const auto& w : win) on = on || (p.first >= w.first * 1e6 && p.first < w.second * 1e6);
    if (on) iv.push_back(p);
  }
  RpmV2 r; r.configure(2, 20, 152000.0f, true);
  ECfg c; c.loopJitterMs = jit; c.seed = seed; c.bootMs = bootMs; c.bootUs = (uint32_t)(0u - 7000000u);
  c.ctl = [fuelOff, fuel](double t) { ECtl k; k.fuel = fuel && t >= 0.3 && !(fuelOff >= 0 && t >= fuelOff && t < fuelOff + 0.3); return k; };
  return runEdges(r, fromIntervals(iv), T * 1e6, c);
}
static std::pair<double, double> atEval(double E, double after = 0.002) { return {E - 0.025, E + after}; }
static void tIsolated(TestOut& o) {
  {
    // windows ending 2 ms after an evaluation: the pair value is seen by that evaluation only (the fast path cannot
    // complete). E06 at the second window when it follows the first within LOSS_MS (1.5 s), none at 1.6 s.
    std::string d; bool ok = true;
    struct Cs { double sp; uint32_t boot; double fuelOff; bool fuel; bool trip; const char* what; };
    const Cs cs[] = {{0.3, 0, -1, true, true, "0.3 s"}, {0.7, 0, -1, true, true, "0.7 s"}, {0.8, 0, -1, true, true, "0.8 s"},
                     {0.9, 0, -1, true, true, "0.9 s"}, {1.3, 0, -1, true, true, "1.3 s"}, {1.5, 0, -1, true, true, "1.5 s"},
                     {1.6, 0, -1, true, false, "1.6 s"}, {0.8, 0u - 7000u, -1, true, true, "0.8 s, millis wraps 1 s after the first"},
                     {1.6, 0u - 7000u, -1, true, false, "1.6 s, millis wraps 1 s after the first"},
                     {0.8, 0, 6.2, true, false, "0.8 s, fuel off for 0.3 s in between"}, {0.8, 0, -1, false, false, "0.8 s, fuel never on"}};
    for (const Cs& c : cs) {
      const double E1 = 6.0, E2 = E1 + c.sp;
      ERun R = isoRun({atEval(E1), atEval(E2)}, E2 + 0.6, c.boot, c.fuelOff, c.fuel);
      const bool g = c.trip ? std::fabs(R.e06 - E2) < 0.0005 : R.e06 < 0;
      ok = ok && g; d += fmt("%s: E06 %.3f (%s)%s; ", c.what, R.e06, c.trip ? "expected at the second" : "none expected", g ? "" : " FAIL");
    }
    check(o, "P18n", "ppr 2, true speed 1.10 x limit, A alone 0.5 x, the second pulse only around two evaluations 0.3..1.5 s apart: E06 at the second (also across the millis wrap); 1.6 s apart, fuel off in between or fuel off: none", ok, d);
  }
  {
    // one window around one evaluation that lasts 60 ms after it: the first occurrence arms the fast path on the sums
    // of neighbouring intervals (E06 within 40 ms); 120 ms windows every 750/900/1300 ms at any phase (loop jitter):
    // E06 by the end of the second window
    std::string d; bool ok = true;
    ERun R = isoRun({atEval(6.0, 0.060)}, 7.0);
    const bool g1 = R.e06 > 6.0 && R.e06 <= 6.040;
    ok = ok && g1; d += fmt("one 85 ms window around 6.0 s: E06 %.3f%s; ", R.e06, g1 ? "" : " FAIL");
    int bad = 0, runs = 0; double late = -1;
    for (double P : {0.75, 0.9, 1.3}) for (int k = 0; k < 10; k++) {
      const double w0 = 6.0 + P * k / 10;
      ERun Q = isoRun({{w0, w0 + 0.12}, {w0 + P, w0 + P + 0.12}}, w0 + P + 0.8, 0, -1, true, 1.0, (unsigned)k + 1);
      const bool g = Q.e06 >= w0 && Q.e06 <= w0 + P + 0.13;
      runs++; ok = ok && g; if (Q.e06 >= 0) late = std::max(late, Q.e06 - w0 - P);
      if (!g && bad++ < 4) d += fmt("FAIL %.2f s apart offset %d: E06 %.3f (second window %.3f); ", P, k, Q.e06, w0 + P);
    }
    d += fmt("120 ms windows: %d runs, %d failing, latest E06 %+.3f s from the second window start", runs, bad, late);
    check(o, "P18o", "ppr 2 at 1.10 x limit, A alone 0.5 x: one window lasting 60 ms after an evaluation trips by the fast path (<= 40 ms); 120 ms windows 0.75/0.9/1.3 s apart trip by the end of the second", ok, d);
  }
}

// ppr 2 with the second pulse B (6 % / 10 % of the revolution at 35/40/45 %) absent until the true speed is x x limit,
// then always present; 40k RPM until 2 s, then `rate`. E06 no later than 1.11 x limit at 50k RPM/s, 1.20 x at 150k RPM/s
// (1.05 x when B appears at 0.80 x: the first occurrence arms the fast path).
static void tAccelPair(TestOut& o) {
  std::string d; bool ok = true; const double L = 152000;
  for (double rate : {50000.0, 150000.0}) {
    const double cap = rate < 1e5 ? 1.11 : 1.20; double worst = 0; int miss = 0, runs = 0, late = 0;
    for (double bw : {0.06, 0.10}) for (double x : {0.80, 0.90, 0.95, 1.00, 1.05}) for (double sp : {0.35, 0.40, 0.45}) for (int k = 0; k < 5; k++) {
      const double tB = 2.0 + (x * L - 40000) / rate + 0.02 * k, T = tB + 1.5;
      const Fn rp = [rate](double tUs) { const double t = tUs / 1e6; return t < 2.0 ? 40000.0 : std::min(230000.0, 40000.0 + rate * (t - 2.0)); };
      std::vector<std::pair<double, double>> iv;
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, {{0, 0.20}, {sp, bw}}, 0.001, 3 + k))
        if (p.second - p.first >= 0.12 * 60e6 / rp(p.first) || p.first >= tB * 1e6) iv.push_back(p);
      RpmV2 r; r.configure(2, 20, (float)L, true);
      ECfg c = fuelCfg(0.3); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
      ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
      const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) / L : -1;
      const double capX = rate > 1e5 && x < 0.85 ? 1.05 : cap;
      runs++; if (at < 0) miss++; worst = std::max(worst, at); if (at > capX) late++;
      if ((at < 0 || at > capX) && miss + late < 4) d += fmt("FAIL rate %.0f B %.2f x %.2f sp %.2f offset %d: E06 %.2f at %.3f x limit; ", rate, bw, x, sp, k, R.e06, at);
    }
    ok = ok && miss == 0 && late == 0;
    d += fmt("%.0f RPM/s: %d runs, missing %d, late %d, latest E06 at %.3f x limit (max %.2f); ", rate, runs, miss, late, worst, cap);
  }
  check(o, "P18p", "ppr 2, a real second pulse appears at 0.80..1.05 x limit during an acceleration at 50k / 150k RPM/s: E06 always, no later than 1.11 / 1.20 x limit (1.05 x at 150k RPM/s from 0.80 x)", ok, d);
}

// Random ppr-2 signals in which A alone was VALID at 0.5 x before the second pulse appeared (lateRun): the doubling is
// an occurrence only when it is not reachable from the reference within PAIR_AGE_MS, and a self-consistent train at
// 2 x (the second pulse evenly spaced) extends the reference at ppr 2 (it can be the true speed). E06 within
// 1.00..1.06 x limit.
static void tLatePins(TestOut& o) {
  std::string d; bool ok = true; const double L = 152000;
  for (auto bc : {std::make_pair(1u, 16), std::make_pair(2u, 50), std::make_pair(2u, 145), std::make_pair(3u, 70), std::make_pair(5u, 187),
                  std::make_pair(1u, 80), std::make_pair(2u, 29)}) {
    Fn rp; double tB = 0; ERun R = lateRun(bc.first, bc.second, rp, tB);
    const double at = R.e06 >= 0 ? rp(R.e06 * 1e6) / L : -1;
    const bool g = at >= 1.0 && at <= 1.06;
    ok = ok && g; d += fmt("series %u case %d: E06 %.2f s at %.3f x limit%s; ", bc.first, bc.second, R.e06, at, g ? "" : " FAIL");
  }
  check(o, "P18q", "ppr 2, second pulse appears after A alone was VALID at 0.5 x (series 1 case 16, 2/50, 2/145, 3/70, 5/187, 1/80, 2/29): E06 within 1.00..1.06 x limit", ok, d);
}

// Established pair, then a mid-period train (an extra pulse at 48/50 % of the period, a self-consistent train at 2 x)
// within PAIR_HOLD_MS: never VALID at >= 1.5 x of the true speed. And at ppr 1 a short burst (one occurrence) followed by
// such a train: the doubled train does not become the reference (no lock-in, no E07).
static ERun twoPhaseRun(int ppr, double S, double ph1, double D1, double gap, double ph2, double D2, int k, double T) {
  const Fn rp = burstRpm(S);
  const double a0 = 4.0 + k * 0.005, a1 = a0 + D1, c0 = a1 + gap, c1 = c0 + D2;
  auto iv = shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
  auto exOf = [ppr](double ph) { return ppr == 1 ? std::vector<PulseSpec>{{ph, 0.16}} : std::vector<PulseSpec>{{ph / 2, 0.05}, {0.5 + ph / 2, 0.05}}; };
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, exOf(ph1), 0.0, 5)) if (p.first >= a0 * 1e6 && p.first < a1 * 1e6) iv.push_back(p);
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, exOf(ph2), 0.0, 5)) if (p.first >= c0 * 1e6 && p.first < c1 * 1e6) iv.push_back(p);
  RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
  ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
  return runEdges(r, fromIntervals(iv), T * 1e6, c);
}
static void tMidTrain(TestOut& o) {
  {
    std::string d; bool ok = true; int runs = 0, rows = 0;
    for (int ppr : {1, 2}) for (double S : {30000.0, 45000.0, 60000.0, 100000.0}) for (double ph1 : {0.2, 0.35}) for (double gap : {0.1, 0.4})
      for (double ph2 : {0.48, 0.50}) for (int k = 0; k < 6; k++) {
        ERun R = twoPhaseRun(ppr, S, ph1, 0.3, gap, ph2, 0.5, k, 6.5);
        const int hi = R.count([S](const ERow& w) { return w.st == RpmV2::VALID && w.rpm >= 1.5 * S; }, 3.5);
        runs++; rows += hi; ok = ok && hi == 0;
        if (hi && rows - hi < 1) d += fmt("FAIL ppr %d %.0f ph %.2f gap %.1f ph2 %.2f offset %d: %d VALID rows >= 1.5 x; ", ppr, S, ph1, gap, ph2, k, hi);
      }
    d += fmt("%d runs, VALID rows >= 1.5 x the true speed: %d", runs, rows);
    check(o, "P18r", "ppr 1/2, qualified at 30k..100k, 300 ms burst (pair established), 0.1 / 0.4 s later an extra pulse at 48/50 % for 0.5 s: never VALID >= 1.5 x", ok, d);
  }
  {
    // the same with a 3 s mid-period train: every evaluation of it is an occurrence that keeps the reference alive, so
    // the hypothesis does not end with a dead reference while the 2 x train lasts
    std::string d; bool ok = true; int runs = 0, rows = 0;
    for (int ppr : {1, 2}) for (double S : {45000.0, 60000.0, 100000.0}) for (double ph1 : {0.2, 0.35}) for (double ph2 : {0.48, 0.50})
      for (int k = 0; k < 3; k++) {
        ERun R = twoPhaseRun(ppr, S, ph1, 0.3, 0.1, ph2, 3.0, k, 8.5);
        const int hi = R.count([S](const ERow& w) { return w.st == RpmV2::VALID && w.rpm >= 1.5 * S; }, 3.5);
        runs++; rows += hi; ok = ok && hi == 0;
        if (hi && rows - hi < 1) d += fmt("FAIL ppr %d %.0f ph %.2f ph2 %.2f offset %d: %d VALID rows >= 1.5 x; ", ppr, S, ph1, ph2, k, hi);
      }
    d += fmt("%d runs, VALID rows >= 1.5 x the true speed: %d", runs, rows);
    check(o, "P18r2", "ppr 1/2, qualified at 45k..100k, 300 ms burst (pair established), 0.1 s later an extra pulse at 48/50 % for 3 s: never VALID >= 1.5 x", ok, d);
  }
  {
    std::string d; bool ok = true; int runs = 0, bad = 0;
    for (double S : {45000.0, 60000.0}) for (double ph1 : {0.2, 0.35}) for (double D1 : {0.03, 0.06}) for (double gap : {0.0, 0.1, 0.3})
      for (double ph2 : {0.48, 0.50}) for (int k = 0; k < 4; k++) {
        ERun R = twoPhaseRun(1, S, ph1, D1, gap, ph2, 0.5, k, 7.0);
        const int off = offValid(R, burstRpm(S), 3.5);
        const bool g = R.e06 < 0 && R.e07 < 0 && off == 0;
        runs++; ok = ok && g;
        if (!g && bad++ < 4) d += fmt("FAIL %.0f ph %.2f %.0f ms gap %.1f ph2 %.2f offset %d: E06 %.2f E07 %.2f off %d; ", S, ph1, D1 * 1e3, gap, ph2, k, R.e06, R.e07, off);
      }
    d += fmt("%d runs, %d failing", runs, bad);
    check(o, "P18s", "ppr 1, qualified at 45k / 60k, a 30 / 60 ms burst then 0..0.3 s later an extra pulse at 48/50 % for 0.5 s: no E06/E07, never VALID off > 25 %", ok, d);
  }
  {
    // mid-period bursts at 0.30 x limit, ppr 1: the self-consistent doubled train is ambiguous, not the reference
    std::string d; bool ok = true; int runs = 0, bad = 0;
    for (double ph : {0.48, 0.50}) for (double D : {0.05, 0.08}) for (int k = 0; k < 20; k++) {
      const double S = 0.30 * 152000, b0 = 4.0 + 0.1 * k / 20, b1 = b0 + D;
      ERun R = burstRun(1, S, ph, {{b0, D}}, b1 + 2.2, (unsigned)k + 1);
      const double back = validAgain(R, b1);
      const bool g = R.e06 < 0 && R.e07 < 0 && back >= 0 && back <= 0.3 && offValid(R, burstRpm(S), 3.5) == 0;
      runs++; ok = ok && g;
      if (!g && bad++ < 4) d += fmt("FAIL ph %.2f %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s; ", ph, D * 1e3, k, R.e06, R.e07, back);
    }
    d += fmt("%d runs, %d failing", runs, bad);
    check(o, "P18t", "ppr 1, qualified at 0.30 x limit, extra pulse at 48/50 % for 50/80 ms (20 offsets): no E06/E07, VALID within 0.3 s", ok, d);
  }
}

// ppr 1 (pulse 10 %, floor 40) on a VALID single train at S0 (burstRpm); from each stage {t, S} on the true speed is S
// with one extra pulse per period (35 %, 16 %): the pair value is 2 x S. `gap` s without any pulse before the first
// stage ages the reference. Loop without jitter: evaluations at multiples of 100 ms. ppr 2: two evenly spaced pulses
// per revolution (5 %, floor 20), the extra pulse at 35 % of each half revolution (8 %): the pair value is again 2 x S.
static ERun stageRun(double S0, const std::vector<std::pair<double, double>>& st, double gap, double T, int ppr = 1) {
  const double t1 = st.front().first;
  const Fn rp = [S0, st](double tUs) {
    const double t = tUs / 1e6; double v = t < 1.0 ? 300.0 + 19700.0 * t : std::min(S0, 20000.0 + 60000.0 * (t - 1.0));
    for (const auto& s : st) if (t >= s.first) v = s.second;
    return v;
  };
  std::vector<std::pair<double, double>> iv;
  const std::vector<PulseSpec> base = ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}};
  const std::vector<PulseSpec> extra = ppr == 1 ? std::vector<PulseSpec>{{0.35, 0.16}} : std::vector<PulseSpec>{{0.175, 0.08}, {0.675, 0.08}};
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, base, 0.001, 3)) if (p.first < (t1 - gap) * 1e6 || p.first >= t1 * 1e6) iv.push_back(p);
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, extra, 0.0, 5)) if (p.first >= t1 * 1e6) iv.push_back(p);
  RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
  ECfg c = fuelCfg(0.5);
  return runEdges(r, fromIntervals(iv), T * 1e6, c);
}
static const ERow* rowAfter(const ERun& R, double t) { for (const ERow& w : R.rows) if (w.t > t + 1e-6) return &w; return nullptr; }
static void tBandEdges(TestOut& o) {
  // E06 value at the first evaluation that sees the pair: an occurrence leaves only the single train (none at ppr 1:
  // E06 value 0), otherwise the pair value counts (2 x the true speed). Reference: fresh = refreshed 100 ms before,
  // aged = 700 ms old, dead = older than RELOCK_MS. At ppr 1 a doubling (1.8..2.2 x) contradicts whatever its age and
  // speed (12k / 20k: a doubling would be a reachable step); outside that band reachability decides.
  std::string d; bool ok = true;
  struct Cs { double S0, k, gap, tJ; bool occ; const char* what; };
  const Cs cs[] = {{40000, 1.55, 0, 4.03, false, "fresh 1.55 x"}, {40000, 1.65, 0, 4.03, true, "fresh 1.65 x"},
                   {40000, 3.90, 0, 4.03, true, "fresh 3.9 x"}, {40000, 4.10, 0, 4.03, false, "fresh 4.1 x"},
                   {12000, 2.00, 0, 4.03, true, "fresh 12k 2.0 x"},
                   {60000, 1.75, 0.6, 4.03, false, "aged 60k 1.75 x"}, {60000, 1.85, 0.6, 4.03, true, "aged 60k 1.85 x"},
                   {40000, 1.85, 0.6, 4.03, true, "aged 40k 1.85 x"}, {40000, 2.10, 0.6, 4.03, true, "aged 40k 2.1 x"},
                   {60000, 2.15, 0.6, 4.03, true, "aged 60k 2.15 x"}, {60000, 2.25, 0.6, 4.03, false, "aged 60k 2.25 x"},
                   {20000, 1.75, 0.6, 4.03, false, "aged 20k 1.75 x"}, {20000, 1.85, 0.6, 4.03, true, "aged 20k 1.85 x"},
                   {20000, 2.15, 0.6, 4.03, true, "aged 20k 2.15 x"}, {20000, 2.25, 0.6, 4.03, false, "aged 20k 2.25 x"},
                   {60000, 2.00, 2.6, 5.03, false, "dead 60k 2.0 x"}};
  for (const Cs& c : cs) {
    ERun R = stageRun(c.S0, {{c.tJ, 0.5 * c.k * c.S0}}, c.gap, c.tJ + 0.4);
    const ERow* w = rowAfter(R, c.tJ);
    const double pv = c.k * c.S0;
    const bool g = w && w->st != RpmV2::VALID && (c.occ ? w->e06 == 0.0f : std::fabs(w->e06 - pv) <= 0.03 * pv);
    ok = ok && g; d += fmt("%s: state %d E06 value %.0f (%s)%s; ", c.what, w ? (int)w->st : -1, w ? w->e06 : -1.0f, c.occ ? "occurrence: 0" : fmt("pair %.0f", pv).c_str(), g ? "" : " FAIL");
  }
  // a VALID-derived reference stays VALID-derived through ambiguous values 0.7 / 1.4 x of it: the following doubling
  // is an occurrence
  for (double f : {0.7, 1.4}) {
    const double S0 = f < 1 ? 60000 : 40000;
    ERun R = stageRun(S0, {{4.03, 0.5 * f * S0}, {4.23, f * S0}}, 0, 4.6);
    const ERow* a = rowAfter(R, 4.03); const ERow* w = rowAfter(R, 4.23);
    const bool g = a && w && std::fabs(a->e06 - f * S0) <= 0.03 * f * S0 && w->st != RpmV2::VALID && w->e06 == 0.0f;
    ok = ok && g; d += fmt("continuation %.1f x: E06 value %.0f then %.0f (expected %.0f, then 0)%s; ", f, a ? a->e06 : -1.0f, w ? w->e06 : -1.0f, f * S0, g ? "" : " FAIL");
  }
  check(o, "P18u", "ppr 1, pair at k x a VALID reference: occurrence for 1.65 / 3.9 x and 2.0 x at 12k (fresh), 1.85 / 2.1 / 2.15 x (700 ms old, 20k..60k); pair value for 1.55 / 4.1 x, 1.75 / 2.25 x (old), a dead reference; after 0.7 / 1.4 x continuations", ok, d);
  // ppr 2: a doubling is judged as a step over at most PAIR_AGE_MS (250 ms) of the reference's age; pair values below
  // 0.85 x the limit, so an occurrence leaves E06 value 0
  d.clear(); ok = true;
  const Cs c2[] = {{40000, 1.55, 0, 4.03, false, "fresh 1.55 x"}, {40000, 1.65, 0, 4.03, true, "fresh 1.65 x"},
                   {12000, 2.00, 0, 4.03, false, "fresh 12k 2.0 x"},
                   {60000, 1.75, 0.6, 4.03, false, "aged 60k 1.75 x"}, {60000, 1.82, 0.6, 4.03, true, "aged 60k 1.82 x"},
                   {50000, 1.85, 0.6, 4.03, true, "aged 50k 1.85 x"}, {60000, 1.85, 0.6, 4.03, true, "aged 60k 1.85 x"},
                   {50000, 2.15, 0.6, 4.03, true, "aged 50k 2.15 x"}, {60000, 2.12, 0.6, 4.03, true, "aged 60k 2.12 x"},
                   {50000, 2.25, 0.6, 4.03, false, "aged 50k 2.25 x"},
                   {20000, 1.85, 0.6, 4.03, false, "aged 20k 1.85 x"}, {40000, 1.85, 0.6, 4.03, false, "aged 40k 1.85 x"}};
  for (const Cs& c : c2) {
    ERun R = stageRun(c.S0, {{c.tJ, 0.5 * c.k * c.S0}}, c.gap, c.tJ + 0.4, 2);
    const ERow* w = rowAfter(R, c.tJ);
    const double pv = c.k * c.S0;
    const bool g = w && w->st != RpmV2::VALID && (c.occ ? w->e06 == 0.0f : std::fabs(w->e06 - pv) <= 0.03 * pv);
    ok = ok && g; d += fmt("%s: state %d E06 value %.0f (%s)%s; ", c.what, w ? (int)w->st : -1, w ? w->e06 : -1.0f, c.occ ? "occurrence: 0" : fmt("pair %.0f", pv).c_str(), g ? "" : " FAIL");
  }
  check(o, "P18u2", "ppr 2, pair at k x a VALID reference: occurrence for 1.65 x (fresh), 1.82..2.15 x at 50k / 60k (700 ms old); pair value for 1.55 x and 2.0 x at 12k (fresh), 1.75 x at 60k, 2.25 x at 50k, 1.85 x at 20k / 40k (700 ms old)", ok, d);
}

// ppr 1 at 60k, extra pulse (35 %, 16 %) in windows ending 2 ms after evaluations (no loop jitter): the hold
// (PAIR_HOLD_MS 700) and the fact span (PAIR_FACT_MS 800) at their edges.
static ERun alignedRun(double S, const std::vector<double>& evals, double T) {
  const Fn rp = burstRpm(S);
  auto iv = shaftIntervals(rp, 0, T * 1e6, {{0, 0.10}}, 0.001, 3);
  for (const auto& p : shaftIntervals(rp, 0, T * 1e6, {{0.35, 0.16}}, 0.0, 5))
    for (double E : evals) if (p.first >= (E - 0.025) * 1e6 && p.first < (E + 0.002) * 1e6) iv.push_back(p);
  RpmV2 r; r.configure(1, 40, 152000.0f, true);
  ECfg c = fuelCfg(0.5);
  return runEdges(r, fromIntervals(iv), T * 1e6, c);
}
static void tHoldEdges(TestOut& o) {
  std::string d; bool ok = true;
  for (double sp : {0.7, 0.8}) {                          // second occurrence 700 ms later: established (pair value)
    ERun R = alignedRun(60000, {4.0, 4.0 + sp}, 6.0);
    const ERow* a = rowAfter(R, 3.999); const ERow* w = rowAfter(R, 3.999 + sp);
    const bool est = sp < 0.75;
    const bool g = a && w && a->e06 == 0.0f && (est ? std::fabs(w->e06 - 120000) <= 3600 : w->e06 == 0.0f);
    ok = ok && g; d += fmt("occurrences %.1f s apart: E06 value %.0f / %.0f (%s)%s; ", sp, a ? a->e06 : -1.0f, w ? w->e06 : -1.0f, est ? "0, then the pair" : "0, 0", g ? "" : " FAIL");
  }
  for (double last : {4.7, 4.8}) {                        // occurrences spanning 700 ms are released, 800 ms are a fact
    ERun R = alignedRun(60000, {4.0, 4.4, last}, 7.0);
    const double back = validAgain(R, last + 0.05);
    const bool rel = last < 4.75;
    const bool g = rel ? back >= 0 && back + last + 0.05 <= last + 0.85 : back < 0 || back + last + 0.05 > 6.5;
    ok = ok && g; d += fmt("occurrences spanning %.0f ms: VALID again %.2f s after the last%s; ", (last - 4.0) * 1e3, back >= 0 ? back + 0.05 : -1.0, g ? "" : " FAIL");
  }
  check(o, "P18v", "ppr 1 at 60k, pair windows at evaluations: a second occurrence 700 ms after the first establishes, 800 ms does not; occurrences spanning 700 ms are released (VALID 0.8 s after the last), 800 ms are a fact (no VALID)", ok, d);
}

// State left by a pair episode must not act on later, unrelated speed changes.
static void tAfterPair(TestOut& o) {
  {
    // 300 ms burst at 60k (established, released), then a deceleration to 30k at 10k RPM/s from 6 s
    std::string d; bool ok = true; int bad = 0;
    for (int ppr : {1, 2}) for (int k = 0; k < 6; k++) {
      const Fn rp = [](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300 + 19700 * t : t < 6.0 ? std::min(60000.0, 20000 + 60000 * (t - 1)) : std::max(30000.0, 60000 - 10000 * (t - 6)); };
      const double T = 10.0, b0 = 4.0 + k * 0.01;
      auto iv = shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
      const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{0.35, 0.16}} : std::vector<PulseSpec>{{0.175, 0.05}, {0.675, 0.05}};
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ex, 0.0, 5)) if (p.first >= b0 * 1e6 && p.first < (b0 + 0.3) * 1e6) iv.push_back(p);
      RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
      ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
      ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
      const int nv = R.count([](const ERow& w) { return w.st != RpmV2::VALID; }, 6.0);
      const bool g = R.e06 < 0 && R.e07 < 0 && nv == 0;
      ok = ok && g; if (!g && bad++ < 4) d += fmt("FAIL ppr %d offset %d: E06 %.2f E07 %.2f non-VALID rows from 6 s %d; ", ppr, k, R.e06, R.e07, nv);
    }
    d += fmt("%d failing", bad);
    check(o, "P18w", "ppr 1/2, qualified at 60k, 300 ms burst, later a deceleration to 30k at 10k RPM/s: VALID throughout it, no E06/E07", ok, d);
  }
  {
    // one occurrence (30 ms burst at 60k), then at once a deceleration at 40k RPM/s to 30k: VALID throughout
    // (the kept reference is not a step reference while only one occurrence is pending)
    std::string d; bool ok = true; int bad = 0;
    for (int ppr : {1, 2}) for (int k = 0; k < 6; k++) {
      const double b0 = 4.0 + k * 0.017;
      const Fn rp = [b0](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300 + 19700 * t : t < b0 + 0.03 ? std::min(60000.0, 20000 + 60000 * (t - 1)) : std::max(30000.0, 60000 - 40000 * (t - b0 - 0.03)); };
      const double T = 6.0;
      auto iv = shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
      const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{0.35, 0.16}} : std::vector<PulseSpec>{{0.175, 0.05}, {0.675, 0.05}};
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ex, 0.0, 5)) if (p.first >= b0 * 1e6 && p.first < (b0 + 0.03) * 1e6) iv.push_back(p);
      RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
      ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
      ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
      const int nv = R.count([](const ERow& w) { return w.st != RpmV2::VALID; }, b0 + 0.25);
      const bool g = R.e06 < 0 && R.e07 < 0 && nv == 0;
      ok = ok && g; if (!g && bad++ < 4) d += fmt("FAIL ppr %d offset %d: E06 %.2f E07 %.2f non-VALID rows from 0.25 s after the burst %d; ", ppr, k, R.e06, R.e07, nv);
    }
    d += fmt("%d failing", bad);
    check(o, "P18x", "ppr 1/2, qualified at 60k, one 30 ms burst, at once a deceleration at 40k RPM/s to 30k: VALID from 0.25 s after the burst on, no E06/E07", ok, d);
  }
  {
    // two 50 ms bursts 0.6 s apart while accelerating at 20k RPM/s from 40k: released 0.7 s after the second
    std::string d; bool ok = true; int bad = 0; double worst = 0;
    for (int ppr : {1, 2}) for (int k = 0; k < 6; k++) {
      const Fn rp = [](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300 + 19700 * t : t < 4.0 ? std::min(40000.0, 20000 + 60000 * (t - 1)) : std::min(145000.0, 40000 + 20000 * (t - 4.0)); };
      const double T = 7.0, b0 = 4.0 + k * 0.017, b1 = b0 + 0.6;
      auto iv = shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3);
      const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{0.35, 0.16}} : std::vector<PulseSpec>{{0.175, 0.05}, {0.675, 0.05}};
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ex, 0.0, 5)) if ((p.first >= b0 * 1e6 && p.first < (b0 + 0.05) * 1e6) || (p.first >= b1 * 1e6 && p.first < (b1 + 0.05) * 1e6)) iv.push_back(p);
      RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
      ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
      ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
      const double back = validAgain(R, b1 + 0.05);
      const int off = offValid(R, rp, 3.5);
      const bool g = R.e06 < 0 && R.e07 < 0 && back >= 0 && back <= 0.9 && off == 0;
      worst = std::max(worst, back);
      ok = ok && g; if (!g && bad++ < 4) d += fmt("FAIL ppr %d offset %d: E06 %.2f E07 %.2f VALID again %+.2f s off %d; ", ppr, k, R.e06, R.e07, back, off);
    }
    d += fmt("%d failing, VALID again after at most %.2f s", bad, worst);
    check(o, "P18y", "ppr 1/2, two 50 ms bursts 0.6 s apart while accelerating at 20k RPM/s from 40k: VALID within 0.9 s after the second, no E06/E07, never VALID off > 25 %", ok, d);
  }
  {
    // the reference dies (no pulse for 2.5 s right after a 300 ms burst): the hypothesis ends with it, the signal that
    // returns at half / twice the speed is VALID
    std::string d; bool ok = true;
    for (int ppr : {1, 2}) for (double S2 : {30000.0, 120000.0}) {
      const Fn rp = [S2](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300 + 19700 * t : t < 4.3 ? std::min(60000.0, 20000 + 60000 * (t - 1)) : S2; };
      const double T = 8.5, b0 = 4.0, b1 = 4.3, r0 = 6.8;
      std::vector<std::pair<double, double>> iv;
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ppr == 1 ? std::vector<PulseSpec>{{0, 0.10}} : std::vector<PulseSpec>{{0, 0.05}, {0.5, 0.05}}, 0.001, 3))
        if (p.first < b1 * 1e6 || p.first >= r0 * 1e6) iv.push_back(p);
      const std::vector<PulseSpec> ex = ppr == 1 ? std::vector<PulseSpec>{{0.35, 0.16}} : std::vector<PulseSpec>{{0.175, 0.05}, {0.675, 0.05}};
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, ex, 0.0, 5)) if (p.first >= b0 * 1e6 && p.first < b1 * 1e6) iv.push_back(p);
      RpmV2 r; r.configure((uint8_t)ppr, ppr == 1 ? 40 : 20, 152000.0f, true);
      ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0;
      ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
      const int n = R.count([](const ERow&) { return true; }, r0 + 0.5);
      const int v = R.count([S2](const ERow& w) { return w.st == RpmV2::VALID && std::fabs(w.rpm - S2) <= 0.05 * S2; }, r0 + 0.5);
      const int wrong = offValid(R, rp, 3.5);
      const bool g = n >= 10 && v == n && wrong == 0;
      ok = ok && g; d += fmt("ppr %d, back at %.0f: VALID at it from 0.5 s after the return %d of %d evaluations, VALID off > 25 %% %d%s; ", ppr, S2, v, n, wrong, g ? "" : " FAIL");
    }
    check(o, "P18z", "ppr 1/2, 300 ms burst at 60k, then no pulse for 2.5 s, the signal returns at 30k / 120k: VALID at it from 0.5 s after the return", ok, d);
  }
}

// ppr 2 (floor 20), qualified: A (width wA at 0) always, alone VALID at half the true speed S1; a second pulse B (width wB)
// at sp1 of the period (a pair) for D1 s from p0 = 5.0 + 0.033 k, then evenly spaced (50 %) for D2 s (D2 < 0: to the
// end), then gone. From tA on the truth rises at 50k RPM/s up to 200k.
struct PairEven { ERun R; Fn rp; double p0, p1, p2; };
static PairEven pairEvenRun(double S1, double sp1, double D1, double D2, double tA, double T, int k, double wA = 0.20, double wB = 0.20) {
  PairEven P; P.p0 = 5.0 + 0.033 * k; P.p1 = P.p0 + D1; P.p2 = D2 < 0 ? 1e9 : P.p1 + D2;
  P.rp = [S1, tA](double tUs) { const double t = tUs / 1e6; return t < 1.0 ? 300 + 19700 * t : t < tA ? std::min(S1, 20000 + 60000 * (t - 1)) : std::min(200000.0, S1 + 50000 * (t - tA)); };
  std::vector<std::pair<double, double>> iv = shaftIntervals(P.rp, 0, T * 1e6, {{0, wA}}, 0.001, 3 + k);
  for (const auto& p : shaftIntervals(P.rp, 0, T * 1e6, {{sp1, wB}}, 0.001, 5 + k)) if (p.first >= P.p0 * 1e6 && p.first < P.p1 * 1e6) iv.push_back(p);
  for (const auto& p : shaftIntervals(P.rp, 0, T * 1e6, {{0.50, wB}}, 0.001, 7 + k)) if (p.first >= P.p1 * 1e6 && p.first < P.p2 * 1e6) iv.push_back(p);
  RpmV2 r; r.configure(2, 20, 152000.0f, true);
  ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
  P.R = runEdges(r, fromIntervals(iv), T * 1e6, c);
  return P;
}
static void tEpisodePins(TestOut& o) {
  {
    // the evenly spaced train after the pair carries the episode (occurrences): no release to the A-only reading
    std::string d; bool ok = true; const double L = 152000;
    for (int k = 0; k < 3; k++) {
      const double p2 = 5.0 + 0.033 * k + 1.0;
      const PairEven P = pairEvenRun(121600, 0.40, 0.2, 0.8, p2 + 0.1, p2 + 2.1, k);
      const Fn& rp = P.rp;
      const int low = P.R.count([&rp](const ERow& w) { return w.st == RpmV2::VALID && w.rpm <= 0.75 * rp(w.t * 1e6); }, P.p2 + 0.05);
      const double at = P.R.e06 >= 0 ? rp(P.R.e06 * 1e6) / L : -1;
      const bool g = low == 0 && at >= 0.99 && at <= 1.05;
      ok = ok && g; d += fmt("offset %d: VALID <= 0.75 x after B %d rows, E06 %.2f s at %.3f x limit%s; ", k, low, P.R.e06, at, g ? "" : " FAIL");
    }
    check(o, "P18aa", "ppr 2, A alone VALID at 0.5 x, B a pair for 0.2 s then evenly spaced for 0.8 s then gone, +50k RPM/s: no VALID <= 0.75 x, E06 by 1.05 x limit", ok, d);
  }
  {
    // ppr 1: while ambiguous, E06 uses the higher self-consistent (doubled) train
    std::string d; bool ok = true;
    for (int k = 0; k < 3; k++) {
      const double a0 = 4.0 + 0.033 * k, a1 = a0 + 1.0, T = a1 + 0.5;
      const Fn rp = burstRpm(0.6 * 152000);
      std::vector<std::pair<double, double>> iv = shaftIntervals(rp, 0, T * 1e6, {{0, 0.10}}, 0.001, 3 + k);
      for (const auto& p : shaftIntervals(rp, 0, T * 1e6, {{0.50, 0.16}}, 0.001, 5 + k)) if (p.first >= a0 * 1e6 && p.first < a1 * 1e6) iv.push_back(p);
      RpmV2 r; r.configure(1, 40, 152000.0f, true);
      ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
      ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
      const bool g = R.e06 > a0 && R.e06 <= a0 + 0.2;
      ok = ok && g; d += fmt("offset %d: E06 %+.3f s after the train start%s; ", k, R.e06 >= 0 ? R.e06 - a0 : -1.0, g ? "" : " FAIL");
    }
    check(o, "P18ab", "ppr 1 at 0.6 x limit, extra pulse at mid-period for 1 s (doubled train contradicting the reference): E06 within 0.2 s", ok, d);
  }
  {
    // ppr 2: a short pair then a mid-period train, together < PAIR_FACT_MS: released afterwards (not a fact)
    std::string d; bool ok = true; int runs = 0, bad = 0; double worst = 0;
    for (double S : {45600.0, 60000.0, 70000.0}) for (double ph1 : {0.2, 0.35}) for (double D1 : {0.2, 0.3}) for (double D2 : {0.2, 0.4})
      for (int k = 0; k < 2; k++) {
        const double c1 = 4.0 + k * 0.005 + D1 + D2;
        ERun R = twoPhaseRun(2, S, ph1, D1, 0.0, 0.50, D2, k, c1 + 2.0);
        const double back = validAgain(R, c1);
        const int off = offValid(R, burstRpm(S), 3.5);
        const bool g = R.e06 < 0 && R.e07 < 0 && off == 0 && back >= 0 && back <= 1.0;
        runs++; ok = ok && g; worst = std::max(worst, back);
        if (!g && bad++ < 4) d += fmt("FAIL %.0f ph %.2f %.0f + %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s off %d; ", S, ph1, D1 * 1e3, D2 * 1e3, k, R.e06, R.e07, back, off);
      }
    d += fmt("%d runs, %d failing, VALID again after at most %.2f s", runs, bad, worst);
    check(o, "P18ac", "ppr 2 at 45.6k..70k, a pair (20/35 %) for 0.2/0.3 s then an extra pulse at mid-period for 0.2/0.4 s: no E06/E07, never VALID off > 25 %, VALID within 1.0 s after it", ok, d);
  }
  {
    // ppr 1: a doubled train is no occurrence, so one pair candidate after it does not establish a pair with it
    std::string d; bool ok = true; int runs = 0, bad = 0; double worst = 0;
    for (double S : {45600.0, 60000.0}) for (double gap : {0.3, 0.5}) for (double D2 : {0.05, 0.2}) for (int k = 0; k < 6; k++) {
      const double c1 = 4.0 + k * 0.005 + 0.6 + gap + D2;
      ERun R = twoPhaseRun(1, S, 0.50, 0.6, gap, 0.35, D2, k, c1 + 2.5);
      const double back = validAgain(R, c1);
      const int off = offValid(R, burstRpm(S), 3.5);
      const bool g = R.e06 < 0 && R.e07 < 0 && off == 0 && back >= 0 && back <= 1.0;
      runs++; ok = ok && g; worst = std::max(worst, back);
      if (!g && bad++ < 4) d += fmt("FAIL %.0f gap %.1f pair %.0f ms offset %d: E06 %.2f E07 %.2f VALID again %+.2f s off %d; ", S, gap, D2 * 1e3, k, R.e06, R.e07, back, off);
    }
    d += fmt("%d runs, %d failing, VALID again after at most %.2f s", runs, bad, worst);
    check(o, "P18ad", "ppr 1 at 45.6k / 60k, extra pulse at 50 % for 0.6 s, 0.3 / 0.5 s later a pair (35 %) for 50 / 200 ms, then clean: no E06/E07, never VALID off > 25 %, VALID within 1.0 s", ok, d);
  }
}
// Accepted limits at ppr 2 (counts only, so that a change shows in the output).
static void tPpr2Limits(TestOut& o) {
  {
    int n = 0, e06 = 0, low = 0;
    for (double fr : {0.6, 0.8}) for (double D2 : {0.4, 0.6}) for (int k = 0; k < 3; k++) {
      const double p2 = 5.0 + 0.033 * k + 0.2 + D2;
      const PairEven P = pairEvenRun(fr * 152000, 0.40, 0.2, D2, p2 + 0.1, p2 + 2.6, k);
      const Fn& rp = P.rp;
      n++; e06 += P.R.e06 >= 0;
      low += P.R.count([&rp](const ERow& w) { return w.st == RpmV2::VALID && w.rpm <= 0.75 * rp(w.t * 1e6); }, P.p2 + 0.05) > 0;
    }
    info(o, "P18ae", "[known limit] ppr 2, A alone VALID at 0.5 x (0.6 / 0.8 x limit), B a pair for 0.2 s then evenly spaced for 0.4 / 0.6 s then gone, +50k RPM/s to 1.3 x limit: released to the half-speed reading",
         fmt("%d runs: E06 in %d, VALID <= 0.75 x after B in %d", n, e06, low));
  }
  {
    int n = 0, e07 = 0, valid = 0, e06 = 0; double worst = 0;
    for (double fr : {0.45, 0.6, 0.8}) for (double sp1 : {0.40, 0.44}) for (double D1 : {0.2, 0.4}) for (int k = 0; k < 2; k++) {
      const double tA = 5.0 + 0.033 * k + D1 + 2.0;
      const PairEven P = pairEvenRun(fr * 152000, sp1, D1, -1, tA, tA + 3.0, k);
      const Fn& rp = P.rp;
      n++; e07 += P.R.e07 >= 0; e06 += P.R.e06 >= 0;
      valid += P.R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, P.p0 + 0.15, tA);
      if (P.R.e06 >= 0) worst = std::max(worst, rp(P.R.e06 * 1e6) / 152000);
    }
    info(o, "P18af", "[known limit] ppr 2, B real: a pair (40 / 44 %) for 0.2 / 0.4 s, then evenly spaced to the end (0.45..0.8 x limit; 2 s later +50k RPM/s): no VALID before the rise, E07; E06 still at the limit",
         fmt("%d runs: E07 in %d, VALID rows between the pair and the rise %d, E06 in %d (worst at %.3f x limit)", n, e07, valid, e06, worst));
  }
  {
    int n = 0, e07 = 0;
    for (double fr : {0.20, 0.23, 0.25}) for (double nz : {0.2, 0.3, 0.5}) for (int k = 0; k < 40; k++) { n++; e07 += noiseRun(2, fr * 152000, nz, k).e07 >= 0; }
    info(o, "P18ag", "[known limit] ppr 2 at 0.20/0.23/0.25 x limit (idle), 200/300/500 ms of an extra pulse at random phases then 100 ms at 35 %: the doubling is judged as a possible step (age cap), the reading can lock",
         fmt("%d runs: E07 in %d", n, e07));
  }
}

// ------------------------------------------------------------------------------------------------------------
// P18ah..P18ak: ppr 1 after a doubling of the reference.
// ppr 1 (pulse 10 %, floor 40), VALID at the idle speed S0 (limit L, below the qualification speed). From
// t0 = 4.0 + 0.0137 k s narrow random extra pulses (50 us, at 15..85 % of the period, on a share p of the periods) for
// tAo + after s; at t0 + tAo the engine steps up to 2.144 x S0 at `rate` RPM/s. The noise keeps the shape ambiguous
// while the single train stays self-consistent at the new speed (a doubled train for the reference, for longer than
// RELOCK_MS). gN s after the noise an extra pulse at mid-period (an evenly spaced train at 2 x the true speed, 4.29 x
// the idle reference) for 0.25 s, then clean.
struct LeadRun { ERun R; Fn rp; double t0; };
static LeadRun doubledLeadRun(double L, double S0, double rate, double tAo, double after, double p, double gN, int k) {
  LeadRun D; D.t0 = 4.0 + 0.0137 * k;
  const double S2 = 2.144 * S0, tA = D.t0 + tAo, t1 = tA + after, l0 = t1 + gN, l1 = l0 + 0.25, T = l1 + 2.5;
  D.rp = [=](double tUs) { const double t = tUs / 1e6; double v = t < 1.0 ? 300 + (std::min(S0, 20000.0) - 300) * t : std::min(S0, std::min(S0, 20000.0) + 60000 * (t - 1));
                           return (t >= tA) ? std::min(S2, S0 + rate * (t - tA)) : v; };
  auto iv = shaftIntervals(D.rp, 0, T * 1e6, {{0, 0.10}}, 0.001, 3 + k);
  for (const auto& q : shaftIntervals(D.rp, 0, T * 1e6, {{0.50, 0.10}}, 0.001, 7 + k)) if (q.first >= l0 * 1e6 && q.first < l1 * 1e6) iv.push_back(q);
  std::mt19937 g(91u + (unsigned)k); std::uniform_real_distribution<double> ux(0.15, 0.85), up(0, 1);
  for (double t = D.t0 * 1e6; t < t1 * 1e6;) {
    const double Tp = 60e6 / D.rp(t);
    if (up(g) < p) { const double x = t + ux(g) * Tp; iv.push_back({x, x + 50.0}); }
    t += Tp;
  }
  RpmV2 r; r.configure(1, 40, (float)L, true);
  ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
  D.R = runEdges(r, fromIntervals(iv), T * 1e6, c);
  return D;
}
static void tDoubledLead(TestOut& o) {
  // n: runs, hi: runs with a VALID row > 1.25 x the true speed from t0 on, rows: such rows, e06 / e07: runs with a trip,
  // lock: runs without a VALID row in the last 1.5 s (2 s after the extra pulse ended)
  auto grid = [](double gN, int& n, int& hi, int& rows, int& e06, int& e07, int& lock, std::string& d) {
    for (const auto& s : {std::make_pair(60000.0, 13385.0), std::make_pair(100000.0, 22000.0)})
      for (double rate : {124230.0, 400000.0}) for (double tAo : {0.1, 0.3}) for (double after : {2.2, 2.6}) for (double p : {0.3, 0.6})
        for (int k = 0; k < 3; k++) {
          const LeadRun D = doubledLeadRun(s.first, s.second, rate, tAo, after, p, gN, k);
          const Fn& rp = D.rp;
          const int h = D.R.count([&rp](const ERow& w) { return w.st == RpmV2::VALID && w.rpm > 1.25 * rp(w.t * 1e6); }, D.t0);
          n++; hi += h > 0; rows += h; e06 += D.R.e06 >= 0; e07 += D.R.e07 >= 0;
          lock += D.R.count([](const ERow& w) { return w.st == RpmV2::VALID; }, D.R.rows.back().t - 1.5) == 0;
          if (h && hi <= 3) d += fmt("FAIL %.0f, %.0f RPM/s, noise from %.1f s before to %.1f s after the step on %.0f %% of the periods, offset %d: %d VALID rows > 1.25 x; ",
                                     s.second, rate, tAo, after, p * 100, k, h);
        }
  };
  {
    std::string d; int n = 0, hi = 0, rows = 0, e06 = 0, e07 = 0, lock = 0;
    grid(0.2, n, hi, rows, e06, e07, lock, d);
    d += fmt("%d runs, with VALID > 1.25 x the true speed %d (%d rows), E06 %d, E07 %d, not VALID at the end %d", n, hi, rows, e06, e07, lock);
    check(o, "P18ah", "ppr 1 at 13.4k / 22k (idle), narrow noise from 0.1 / 0.3 s before a 2.14 x step to 2.2 / 2.6 s after it, 0.2 s later an extra pulse at 50 % for 0.25 s: never VALID > 1.25 x the true speed", hi == 0, d);
  }
  {
    std::string d; int n = 0, hi = 0, rows = 0, e06 = 0, e07 = 0, lock = 0;
    grid(0.0, n, hi, rows, e06, e07, lock, d);
    info(o, "P18ai", "[known limit] as P18ah, the extra pulse at 50 % right after the noise: the idle reference expired during the noise and the ambiguous value that extends it can be the 2 x train, which is then VALID and can lock the reading",
         fmt("%d runs, with VALID > 1.25 x the true speed %d (%d rows), E06 %d, E07 %d, not VALID at the end %d", n, hi, rows, e06, e07, lock));
  }
}
// ppr 1 (pulse 10 %, floor 40): a real step of 1.8..2.2 x the reference is taken as a doubled train and is not believed
// until the reference expires (RELOCK_MS).
static void tPpr1Limits(TestOut& o) {
  {
    // VALID at S0 = fr x L; from 3.0 s an extra pulse at 68 % (12 %) for 1 s (a pair: established); 1 s later +50k RPM/s
    // to 1.1 x L with random pulse loss p from the end of the pair on. E06 before the true speed reaches L is cleared.
    int n = 0, late100 = 0, late1s = 0, none = 0; double worst = 0;
    for (double L : {60000.0, 100000.0}) for (double fr : {0.20, 0.25}) for (double p : {0.1, 0.2, 0.3}) for (int k = 0; k < 4; k++) {
      const double S0 = fr * L, S2 = 1.1 * L, t0 = 3.0 + 0.0137 * k, tA = t0 + 2.0, T = tA + (S2 - S0) / 50000 + 2.0, tLim = tA + (L - S0) / 50000;
      const Fn rp = [=](double tUs) { const double t = tUs / 1e6; double v = t < 1.0 ? 300 + (std::min(S0, 20000.0) - 300) * t : std::min(S0, std::min(S0, 20000.0) + 60000 * (t - 1));
                                      return (t >= tA) ? std::min(S2, S0 + 50000 * (t - tA)) : v; };
      std::mt19937 gl(11u + (unsigned)k); std::uniform_real_distribution<double> ul(0, 1);
      std::mt19937_64 rng(3u + (unsigned)k); std::normal_distribution<double> gn(0, 1);
      std::vector<std::pair<double, double>> iv;
      for (double t = 0; t < T * 1e6;) {
        const double Tp = 60e6 / rp(t);
        const bool drop = t >= (t0 + 1.0) * 1e6 && ul(gl) < p;
        if (!drop) { const double j = gn(rng) * 0.001 * Tp; iv.push_back({t + j, t + j + 0.10 * Tp}); }
        if (t >= t0 * 1e6 && t < (t0 + 1.0) * 1e6) iv.push_back({t + 0.68 * Tp, t + 0.80 * Tp});
        t += Tp;
      }
      RpmV2 r; r.configure(1, 40, (float)L, true);
      ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
      double at = -1;
      c.hook = [&](double t, RpmV2& rr) { if (t < tLim && rr.overspeedTrip()) rr.clearTrips(); if (t >= tLim && at < 0 && rr.overspeedTrip()) at = t; };
      runEdges(r, fromIntervals(iv), T * 1e6, c);
      n++;
      if (at < 0) none++;
      else { late100 += at - tLim > 0.1; late1s += at - tLim > 1.0; worst = std::max(worst, at - tLim); }
    }
    info(o, "P18aj", "[known limit] ppr 1 at 0.20 / 0.25 x limit (60k / 100k), a pair for 1 s, 1 s later +50k RPM/s to 1.1 x limit with 10..30 % random pulse loss: E06 after the true speed reaches the limit",
         fmt("%d runs: E06 > 100 ms later %d, > 1 s later %d (worst %.0f ms), none %d", n, late100, late1s, worst * 1e3, none));
  }
  {
    // qualified at S0, from b0 = 4.0 s an extra pulse at a random phase (15..85 %, 16 %) in every period for G s while the
    // engine accelerates from b0 at `rate` to 2.1 x S0; clean afterwards. Non-VALID rows from 0.15 s after the noise on.
    int n = 0, e06 = 0, e07 = 0, rows = 0, low = 0, high = 0, highRuns = 0; double lo = 9, hi = 0;
    for (const auto& s : {std::make_pair(31000.0, 65100.0), std::make_pair(35000.0, 73500.0)})
      for (double G : {0.3, 0.6, 1.0}) for (double rate : {30000.0, 50000.0, 100000.0}) for (int k = 0; k < 10; k++) {
        const double S0 = s.first, S2 = s.second, b0 = 4.0 + 0.01 * k, b1 = b0 + G, T = b1 + 4.0;
        const Fn rp = [=](double tUs) { const double t = tUs / 1e6; double v = t < 1.0 ? 300 + 19700 * t : std::min(S0, 20000 + 60000 * (t - 1));
                                        return (t >= b0) ? std::min(S2, S0 + rate * (t - b0)) : v; };
        auto iv = shaftIntervals(rp, 0, T * 1e6, {{0, 0.10}}, 0.001, 3 + k);
        std::mt19937 g(77u + (unsigned)k); std::uniform_real_distribution<double> u(0.15, 0.85);
        for (double t = b0 * 1e6; t < b1 * 1e6;) { const double Tp = 60e6 / rp(t), x = t + u(g) * Tp; iv.push_back({x, x + 0.16 * Tp}); t += Tp; }
        RpmV2 r; r.configure(1, 40, 152000.0f, true);
        ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
        const ERun R = runEdges(r, fromIntervals(iv), T * 1e6, c);
        int h = 0;
        for (const ERow& w : R.rows) {
          if (w.t < b1 + 0.15 || w.st == RpmV2::VALID) continue;
          const double q = w.e06 / rp(w.t * 1e6);
          rows++; low += q < 0.9; h += q > 1.1; lo = std::min(lo, q); hi = std::max(hi, q);
        }
        n++; e06 += R.e06 >= 0; e07 += R.e07 >= 0; high += h; highRuns += h > 0;
      }
    info(o, "P18ak", "[known limit] ppr 1, qualified at 31k / 35k, 0.3 / 0.6 / 1.0 s of an extra pulse at random phases while accelerating at 30k..100k RPM/s to 2.1 x: E07, and the E06 value of the non-VALID rows after the noise against the true speed",
         fmt("%d runs: E07 %d, E06 %d; non-VALID rows %d, E06 value < 0.9 x the true speed %d, > 1.1 x %d (in %d runs), ratio %.3f..%.3f",
             n, e07, e06, rows, low, high, highRuns, rows ? lo : 0.0, rows ? hi : 0.0));
  }
}

// ------------------------------------------------------------------------------------------------------------
// P18al..P18ao: ppr 1, a disturbance before or during an acceleration to over-speed.
// ppr 1 (pulse 10 %, floor 40), VALID at the idle speed S0 (limit L). From t0 = tS + 0.0137 k s for D s a disturbance:
//   DI_PAIR  an extra pulse at 68 % of the period (width 12 %) in every period (a pair),
//   DI_ONE   one extra pulse per period at a random phase 0.15..0.85 (width 8 %),
//   DI_SHARE as DI_ONE, in a share of the periods only,
//   DI_THREE three extra pulses per period at random phases 0.10..0.90 (width 4 %),
//   DI_NONE  no disturbance;
// with `thru` the disturbance continues to the end of the run. Random pulse loss p from t0 + D on. From
// tA = t0 + D + q the engine accelerates at `rate` to 1.1 x L (q < 0: the disturbance starts during the rise); the run
// ends `tail` s (default 2) after it reaches 1.1 x L. tLim: the true speed crosses L. With `clearEarly` an E06 before
// tLim is recorded (early, from t0 on) and cleared, so that e06 is the first E06 after the crossing; e07: first E07 from
// t0 on. Options (DistOpt): wr = width of the real pulse (fraction of the period, default 0.10), nwUs = fixed width of
// every extra pulse in us (default 0: the fractions of the period above), tail.
enum Dist { DI_PAIR = 0, DI_ONE, DI_SHARE, DI_THREE, DI_NONE };
struct DistRun { ERun R; Fn rp; double t0 = 0, tA = 0, tLim = 0, early = -1, e06 = -1, e07 = -1; };
struct DistOpt { double wr = 0.10, nwUs = 0.0, tail = 2.0; };
static DistRun distRun(double L, double S0, Dist md, bool thru, double share, double D, double q, double p, double rate,
                       double tS, int k, bool clearEarly, const DistOpt& o = DistOpt()) {
  DistRun X; X.t0 = tS + 0.0137 * k; X.tA = X.t0 + D + q;
  const double S2 = 1.1 * L, t0 = X.t0, tA = X.tA, T = tA + (S2 - S0) / rate + o.tail;
  X.tLim = tA + (L - S0) / rate;
  X.rp = [=](double tUs) { const double t = tUs / 1e6; double v = t < 1.0 ? 300 + (std::min(S0, 20000.0) - 300) * t : std::min(S0, std::min(S0, 20000.0) + 60000 * (t - 1));
                           return (t >= tA) ? std::min(S2, S0 + rate * (t - tA)) : v; };
  std::mt19937 gl(11u + (unsigned)k), gz(77u + (unsigned)k); std::uniform_real_distribution<double> ul(0, 1), uz(0, 1);
  std::mt19937_64 rng(3u + (unsigned)k); std::normal_distribution<double> gn(0, 1);
  std::vector<std::pair<double, double>> iv;
  for (double t = 0; t < T * 1e6;) {
    const double Tp = 60e6 / X.rp(t);
    const bool drop = t >= (t0 + D) * 1e6 && ul(gl) < p;
    if (!drop) { const double j = gn(rng) * 0.001 * Tp; iv.push_back({t + j, t + j + o.wr * Tp}); }
    if (t >= t0 * 1e6 && (thru || t < (t0 + D) * 1e6)) {
      auto end = [&](double z, double w) { return o.nwUs > 0 ? t + z * Tp + o.nwUs : t + (z + w) * Tp; };
      if (md == DI_PAIR) iv.push_back({t + 0.68 * Tp, o.nwUs > 0 ? t + 0.68 * Tp + o.nwUs : t + 0.80 * Tp});
      else if (md == DI_ONE) { const double z = 0.15 + 0.70 * uz(gz); iv.push_back({t + z * Tp, end(z, 0.08)}); }
      else if (md == DI_SHARE) { const double z = 0.15 + 0.70 * uz(gz); if (uz(gz) < share) iv.push_back({t + z * Tp, end(z, 0.08)}); }
      else if (md == DI_THREE) for (int m = 0; m < 3; m++) { const double z = 0.10 + 0.80 * uz(gz); iv.push_back({t + z * Tp, end(z, 0.04)}); }
    }
    t += Tp;
  }
  RpmV2 r; r.configure(1, 40, (float)L, true);
  ECfg c = fuelCfg(0.5); c.loopJitterMs = 1.0; c.seed = (unsigned)k + 1;
  c.hook = [&X, clearEarly](double t, RpmV2& rr) {
    if (t >= X.t0 && X.e07 < 0 && rr.rpmLostTrip()) X.e07 = t;
    if (clearEarly && t < X.tLim && rr.overspeedTrip()) { if (X.early < 0 && t >= X.t0) X.early = t; rr.clearTrips(); }
    if (t >= X.tLim && X.e06 < 0 && rr.overspeedTrip()) X.e06 = t;
  };
  X.R = runEdges(r, fromIntervals(iv), T * 1e6, c);
  return X;
}
static void tNoiseThrough(TestOut& o) {
  int amN = 0, amBad = 0, apN = 0, apBad = 0, awN = 0, awBad = 0; double amLatest = -9, apLatest = -9, awLatest = -9;   // P18aq
  {
    // Not qualified (idle 12k..25k): one extra pulse at a random phase in a share of the periods from t0 on, continuing
    // through the acceleration 2 s later, no pulse loss.
    // The engine can qualify during the rise (VALID, trusted, >= 30,000 RPM for 2 s); E07 can then trip.
    std::string d;
    for (double share : {0.10, 0.20, 0.30, 0.50, 1.00}) {
      int n = 0, late1s = 0, none = 0, noneEarly = 0, early = 0, e07 = 0, w07 = 0, qual = 0; double worst = -1;
      for (double L : {60000.0, 100000.0}) for (double fr : {0.20, 0.25}) for (int k = 0; k < 8; k++) {
        const DistRun X = distRun(L, fr * L, DI_SHARE, true, share, 1.0, 1.0, 0.0, 50000.0, 3.0, k, true);
        n++; early += X.early >= 0; e07 += X.e07 >= 0; qual += X.R.qual >= 0;
        w07 += std::count_if(X.R.w07.begin(), X.R.w07.end(), [&X](double t) { return t >= X.t0; }) > 0;
        if (X.e06 < 0) { none++; noneEarly += X.early >= 0; }
        else { late1s += X.e06 - X.tLim > 1.0; worst = std::max(worst, X.e06 - X.tLim); }
      }
      d += fmt("%.0f %%: E06 > 1 s late %d, none %d (%d of them after an early E06), early E06 %d, worst %s, qualified during the run %d, E07 %d, W07 in %d of %d runs; ",
               share * 100, late1s, none, noneEarly, early, none < n ? fmt("%.0f ms", worst * 1e3).c_str() : "n/a", qual, e07, w07, n);
    }
    info(o, "P18al", "[known limit] ppr 1, not qualified at the start of the run, idle 0.20 / 0.25 x limit (60k / 100k): an extra pulse (8 % of the period, >= 43 us up to 1.1 x limit) at a random phase in 10..100 % of the periods that continues while the engine accelerates at 50k RPM/s to 1.1 x limit: E06 after the true speed crosses the limit (E06 value 0 without a self-consistent train or pair candidate; worst n/a: no run with an E06 after the crossing)", d);
  }
  {
    // Qualified (running at 31k..45k RPM with fuel on from 0.5 s, qualified at about 3.3 s), limit 80k / 100k: the real
    // pulse and the extra pulse stay above the 40 us floor up to 1.1 x limit. The same noise from 6.0 s on, acceleration
    // at 50k / 150k RPM/s 2 s later. No trip is cleared: the first E06 or E07 cuts the fuel.
    std::string d;
    for (double share : {0.10, 0.20, 0.30, 0.50, 1.00}) {
      int n = 0, late = 0, notQual = 0, byE06 = 0, byE07 = 0, before = 0, before06 = 0, before07 = 0; double worst = -9;
      for (double rate : {50000.0, 150000.0}) for (double L : {80000.0, 100000.0})
        for (double S0 : {31000.0, 35000.0, 40000.0, 45000.0}) for (int k = 0; k < 16; k++) {
          const DistRun X = distRun(L, S0, DI_SHARE, true, share, 1.0, 1.0, 0.0, rate, 6.0, k, false);
          const double t06 = X.R.e06 >= 0 ? X.R.e06 : 1e9, t07 = X.R.e07 >= 0 ? X.R.e07 : 1e9, cut = std::min(t06, t07);
          const bool bad = !(X.R.qual >= 0 && X.R.qual < X.t0) || cut < X.t0;
          n++; notQual += bad;
          late += cut > X.tLim + 1.0; before += cut < X.tLim; worst = std::max(worst, cut - X.tLim);
          if (cut < 1e8) (t06 <= t07 ? byE06 : byE07)++;
          if (cut < X.tLim) (t06 <= t07 ? before06 : before07)++;
          amN++; amBad += bad; amLatest = std::max(amLatest, cut - X.tLim);
        }
      d += fmt("%.0f %%: cut later than 1 s after the crossing or missing %d (latest %.0f ms after the crossing), cut by E07 %d, by E06 %d, before the crossing %d (by E07 %d, by E06 %d), not qualified or tripped before the noise %d, of %d runs; ",
               share * 100, late, worst * 1e3, byE07, byE06, before, before07, before06, notQual, n);
    }
    info(o, "P18am", "[known limit] ppr 1, qualified (31k..45k, limit 80k / 100k), an extra pulse (8 % of the period, >= 43 us up to 1.1 x limit) at a random phase in 10..100 % of the periods continuing through an acceleration at 50k / 150k RPM/s to 1.1 x limit: time from the true speed crossing the limit to the first E07 or E06. E07: at the first LOST / NO_SIGNAL evaluation more than 1.5 s after the first one of an uninterrupted run of such evaluations (a VALID or STALE evaluation ends the run, so STALE evaluations - up to 0.3 s after a VALID one - do not count and a sporadic VALID one restarts it), or at the 2nd consecutive non-VALID evaluation with edges continuing once the last VALID value reached 85 % of the limit", d);
  }
  {
    // Qualified as above (idle 31k, limit 60k / 80k / 100k); the acceleration at 50k / 100k / 150k RPM/s to 1.1 x limit
    // starts before 8 s, and the same noise (no pulse loss) starts at t0 = 8.0 + 0.0137 k s, when the true speed passes
    // f x limit (f 0.60..0.95), and continues. Offsets k 16..23. No trip is cleared.
    struct Worst { double lat = -9, L = 0, S0 = 0, sh = 0, rate = 0, f = 0; int k = 0; bool e07 = false; } w;
    std::string d; double repro = -9; bool reproE07 = false;
    for (double rate : {50000.0, 100000.0, 150000.0}) {
      int n = 0, by06 = 0, by07 = 0, before = 0, late1 = 0, late15 = 0, bad = 0; double latest = -9;
      for (double L : {60000.0, 80000.0, 100000.0}) for (double S0 : {31000.0}) for (double sh : {0.20, 0.25, 0.30, 0.50})
        for (double f : {0.60, 0.70, 0.80, 0.90, 0.95}) for (int k = 16; k < 24; k++) {
          const DistRun X = distRun(L, S0, DI_SHARE, true, sh, 0.0, -(f * L - S0) / rate, 0.0, rate, 8.0, k, false);
          const double t06 = X.R.e06 >= 0 ? X.R.e06 : 1e9, t07 = X.R.e07 >= 0 ? X.R.e07 : 1e9, cut = std::min(t06, t07), lat = cut - X.tLim;
          const bool b = !(X.R.qual >= 0 && X.R.qual < X.t0) || cut < X.t0;
          n++; bad += b; apN++; apBad += b; apLatest = std::max(apLatest, lat);
          if (cut < 1e8) (t06 <= t07 ? by06 : by07)++;
          before += lat < 0; late1 += lat > 1.0; late15 += lat > 1.5; latest = std::max(latest, lat);
          if (lat > w.lat) w = {lat, L, S0, sh, rate, f, k, t07 < t06};
          if (L == 60000.0 && S0 == 31000.0 && sh == 0.25 && rate == 150000.0 && f == 0.80 && k == 21) { repro = lat; reproE07 = t07 < t06; }
        }
      d += fmt("%.0fk RPM/s: %d runs, cut by E07 %d, by E06 %d, before the crossing %d, later than 1 s %d, later than 1.5 s %d, latest %.0f ms, not qualified or tripped before the noise %d; ",
               rate / 1000, n, by07, by06, before, late1, late15, latest * 1e3, bad);
    }
    d += fmt("latest: %.0f ms by %s (limit %.0fk, idle %.0fk, %.0f %%, %.0fk RPM/s, noise from %.2f x limit, offset %d); limit 60k, idle 31k, 25 %%, 150k RPM/s, noise from 0.80 x limit, offset 21: %.0f ms by %s",
             w.lat * 1e3, w.e07 ? "E07" : "E06", w.L / 1000, w.S0 / 1000, w.sh * 100, w.rate / 1000, w.f, w.k, repro * 1e3, reproE07 ? "E07" : "E06");
    info(o, "P18ap", "[known limit] ppr 1, qualified (idle 31k, limit 60k / 80k / 100k), an extra pulse (8 % of the period, >= 43 us up to 1.1 x limit) at a random phase in 20 / 25 / 30 / 50 % of the periods that STARTS during an acceleration at 50k / 100k / 150k RPM/s (when the true speed passes 0.60..0.95 x limit) and continues: time from the true speed crossing the limit to the first E07 or E06 (E07 rule: P18am)", d);
  }
  {
    // Qualified as in P18am, limit 60k (idle 31k / 35k): the same noise, or extra pulses of a fixed 60 us, in 20 / 25 /
    // 30 % of the periods from 6.0 s on; the acceleration at 100k / 150k / 200k RPM/s starts 0.5 / 1 / 2 s after the noise.
    // No trip is cleared.
    struct Worst { double lat = -9, S0 = 0, sh = 0, rate = 0, q = 0, nw = 0; int k = 0; bool e07 = false; } w;
    std::string d;
    for (double rate : {100000.0, 150000.0, 200000.0}) {
      int n = 0, by06 = 0, by07 = 0, before = 0, late1 = 0, late15 = 0, bad = 0; double latest = -9;
      for (double S0 : {31000.0, 35000.0}) for (double sh : {0.20, 0.25, 0.30}) for (double q : {0.5, 1.0, 2.0})
        for (double nw : {0.0, 60.0}) for (int k = 0; k < 16; k++) {
          DistOpt op; op.nwUs = nw;
          const DistRun X = distRun(60000.0, S0, DI_SHARE, true, sh, 0.0, q, 0.0, rate, 6.0, k, false, op);
          const double t06 = X.R.e06 >= 0 ? X.R.e06 : 1e9, t07 = X.R.e07 >= 0 ? X.R.e07 : 1e9, cut = std::min(t06, t07), lat = cut - X.tLim;
          const bool b = !(X.R.qual >= 0 && X.R.qual < X.t0) || cut < X.t0;
          n++; bad += b; awN++; awBad += b; awLatest = std::max(awLatest, lat);
          if (cut < 1e8) (t06 <= t07 ? by06 : by07)++;
          before += lat < 0; late1 += lat > 1.0; late15 += lat > 1.5; latest = std::max(latest, lat);
          if (lat > w.lat) w = {lat, S0, sh, rate, q, nw, k, t07 < t06};
        }
      d += fmt("%.0fk RPM/s: %d runs, cut by E07 %d, by E06 %d, before the crossing %d, later than 1 s %d, later than 1.5 s %d, latest %.0f ms, not qualified or tripped before the noise %d; ",
               rate / 1000, n, by07, by06, before, late1, late15, latest * 1e3, bad);
    }
    d += fmt("latest: %.0f ms by %s (idle %.0fk, %.0f %%, %.0fk RPM/s, rise %.1f s after the noise started, extra pulse %s, offset %d)",
             w.lat * 1e3, w.e07 ? "E07" : "E06", w.S0 / 1000, w.sh * 100, w.rate / 1000, w.q, w.nw > 0 ? "60 us" : "8 % of the period", w.k);
    info(o, "P18aw", "[known limit] ppr 1, qualified (idle 31k / 35k, limit 60k), an extra pulse (8 % of the period, or 60 us) at a random phase in 20 / 25 / 30 % of the periods that starts 0.5 / 1 / 2 s BEFORE an acceleration at 100k / 150k / 200k RPM/s to 1.1 x limit and continues: time from the true speed crossing the limit to the first E07 or E06 (E07 rule: P18am)", d);
  }
  auto cutText = [](double lat) { return lat > 1e8 ? std::string("missing") : fmt("%.0f ms after the crossing", lat * 1e3); };
  check(o, "P18aq", "ppr 1, qualified, an extra pulse at a random phase in a share of the periods continuing through the acceleration (grids of P18am, P18ap and P18aw): every run qualified before the noise, no trip before the noise, fuel cut by E07 or E06 at most 2.0 s after the true speed crossed the limit",
        amN > 0 && apN > 0 && awN > 0 && amBad == 0 && apBad == 0 && awBad == 0 && amLatest <= 2.0 && apLatest <= 2.0 && awLatest <= 2.0,
        fmt("P18am: %d runs, latest cut %s; P18ap: %d runs, latest cut %s; P18aw: %d runs, latest cut %s; not qualified or tripped before the noise %d / %d / %d",
            amN, cutText(amLatest).c_str(), apN, cutText(apLatest).c_str(), awN, cutText(awLatest).c_str(), amBad, apBad, awBad));
}
static void tNoiseEnded(TestOut& o) {
  // Not qualified: a disturbance for 1 s that ends (one extra pulse per period at a random phase, the same in half of the
  // periods, three per period), then random pulse loss 10..40 %; acceleration 0 / 0.1 / 1.0 s after the end of the
  // disturbance, against the same pulse loss without a disturbance before it.
  std::string d;
  for (double p : {0.1, 0.2, 0.3, 0.4}) {
    int nN[2] = {0, 0}, noneN[2] = {0, 0}, nL[2] = {0, 0}, noneL[2] = {0, 0}; double wN[2] = {-1, -1}, wL[2] = {-1, -1};
    for (Dist md : {DI_ONE, DI_SHARE, DI_THREE, DI_NONE}) for (double q : {0.0, 0.1, 1.0})
      for (double L : {60000.0, 100000.0}) for (double fr : {0.20, 0.25}) for (int k = 0; k < 8; k++) {
        const DistRun X = distRun(L, fr * L, md, false, 0.5, 1.0, q, p, 50000.0, 3.0, k, true);
        const int qi = q > 0.5;
        int& n = md == DI_NONE ? nL[qi] : nN[qi]; int& none = md == DI_NONE ? noneL[qi] : noneN[qi]; double& w = md == DI_NONE ? wL[qi] : wN[qi];
        n++;
        if (X.e06 < 0) none++; else w = std::max(w, X.e06 - X.tLim);
      }
    d += fmt("loss %.0f %%: after noise - acceleration 0 / 0.1 s later: worst %.0f ms, none %d of %d; 1 s later: worst %.0f ms, none %d of %d | loss alone - %.0f ms, none %d of %d; %.0f ms, none %d of %d; ",
             p * 100, wN[0] * 1e3, noneN[0], nN[0], wN[1] * 1e3, noneN[1], nN[1], wL[0] * 1e3, noneL[0], nL[0], wL[1] * 1e3, noneL[1], nL[1]);
  }
  info(o, "P18an", "[known limit] ppr 1, not qualified, idle 0.20 / 0.25 x limit (60k / 100k): extra pulses at random phases for 1 s that END, then 10..40 % random pulse loss and +50k RPM/s to 1.1 x limit: E06 latency after the true speed crosses the limit, next to the same pulse loss alone", d);
}
// P18ar..P18au (INFO only): the same generator on wider grids and with longer windows. The run ends `tail` s after the
// true speed reaches 1.1 x L; "none" = no E06 after the crossing within the run. The real pulse is 10 % of the period,
// 20 % at limits above 120k (so that it stays above the 40 us floor up to 1.1 x L).
static DistOpt wideOpt(double L, double tail) { DistOpt op; op.wr = L > 120000 ? 0.20 : 0.10; op.tail = tail; return op; }
static std::string msOrNa(bool any, double s) { return any ? fmt("%.0f ms", s * 1e3) : std::string("n/a"); }
static void tPairLoss(TestOut& o) {
  // As P18aj: a pair for 1 s from t0 = 3 s, random pulse loss from the end of the pair, +50k RPM/s from 1 / 3 s after the
  // pair; limits 60k / 100k / 152k, idle 0.15..0.30 x L, offsets 0..31, window 6 s. E06 before the crossing is cleared.
  std::string d;
  for (double p : {0.2, 0.3, 0.4}) {
    int n = 0, late2 = 0, none = 0; double worst = -1;
    for (double L : {60000.0, 100000.0, 152000.0}) for (double fr : {0.15, 0.20, 0.25, 0.30}) for (double q : {1.0, 3.0})
      for (int k = 0; k < 32; k++) {
        const DistRun X = distRun(L, fr * L, DI_PAIR, false, 0.0, 1.0, q, p, 50000.0, 3.0, k, true, wideOpt(L, 6.0));
        n++;
        if (X.e06 < 0) none++; else { late2 += X.e06 - X.tLim > 2.0; worst = std::max(worst, X.e06 - X.tLim); }
      }
    d += fmt("loss %.0f %%: E06 later than 2 s %d, none %d, worst %s, of %d runs; ", p * 100, late2, none, msOrNa(none < n, worst).c_str(), n);
  }
  info(o, "P18ar", "[known limit] ppr 1 at 0.15..0.30 x limit (60k / 100k / 152k), a pair for 1 s, 1 / 3 s later +50k RPM/s to 1.1 x limit with 20 / 30 / 40 % random pulse loss from the end of the pair: E06 after the true speed crosses the limit, window 6 s after reaching 1.1 x limit", d);
}
static void tNoiseEndedLong(TestOut& o) {
  // As P18an: one extra pulse per period at a random phase (8 %), the same in half of the periods, or three per period (4 %)
  // for 1 s from t0 = 3 s (at idle wider than the 40 us floor: 8 % >= 105 us, 4 % >= 52 us), then random pulse loss;
  // +50k RPM/s 0 / 0.1 / 1.0 s after the end of the
  // noise; limits 60k / 100k / 152k, idle 0.15..0.30 x L, offsets 0..15, window 6 s; next to the same loss alone.
  std::string d;
  for (double p : {0.3, 0.4}) {
    int nN = 0, lateN = 0, noneN = 0, nL = 0, lateL = 0, noneL = 0; double wN = -1, wL = -1, r1 = -2, r2 = -2;
    std::string at;
    for (Dist md : {DI_ONE, DI_SHARE, DI_THREE, DI_NONE}) for (double q : {0.0, 0.1, 1.0})
      for (double L : {60000.0, 100000.0, 152000.0}) for (double fr : {0.15, 0.20, 0.25, 0.30}) for (int k = 0; k < 16; k++) {
        const DistRun X = distRun(L, fr * L, md, false, 0.5, 1.0, q, p, 50000.0, 3.0, k, true, wideOpt(L, 6.0));
        const double lat = X.e06 >= 0 ? X.e06 - X.tLim : -1;
        if (md == DI_ONE && q == 0.0 && L == 100000.0 && fr == 0.25 && k == 14) r1 = lat;
        if (md == DI_SHARE && q == 1.0 && L == 100000.0 && fr == 0.15 && k == 7) r2 = lat;
        if (md == DI_NONE) { nL++; if (lat < 0) noneL++; else { lateL += lat > 1.0; wL = std::max(wL, lat); } continue; }
        nN++;
        if (lat < 0) noneN++;
        else {
          lateN += lat > 1.0;
          if (lat > wN) { wN = lat; at = fmt("mode %d, rise %.1f s after the noise, limit %.0fk, idle %.2f x, offset %d", (int)md, q, L / 1000, fr, k); }
        }
      }
    d += fmt("loss %.0f %%: after noise - E06 later than 1 s %d, none %d, worst %s (%s), of %d runs | loss alone - later than 1 s %d, none %d, worst %s, of %d runs | "
             "one extra pulse per period, limit 100k, idle 0.25 x, rise right after the noise, offset 14: %s; half of the periods, limit 100k, idle 0.15 x, rise 1 s after the noise, offset 7: %s; ",
             p * 100, lateN, noneN, msOrNa(noneN < nN, wN).c_str(), at.c_str(), nN, lateL, noneL, msOrNa(noneL < nL, wL).c_str(), nL,
             r1 >= 0 ? fmt("%.0f ms", r1 * 1e3).c_str() : "none", r2 >= 0 ? fmt("%.0f ms", r2 * 1e3).c_str() : "none");
  }
  info(o, "P18as", "[known limit] ppr 1, not qualified, idle 0.15..0.30 x limit (60k / 100k / 152k): extra pulses at random phases for 1 s that END (modes 1 = one per period, 2 = in half of the periods, 3 = three per period), then 30 / 40 % random pulse loss and +50k RPM/s 0 / 0.1 / 1.0 s later to 1.1 x limit: E06 after the true speed crosses the limit, window 6 s after reaching 1.1 x limit, next to the same loss alone", d);
}
static void tNoiseWithThrottle(TestOut& o) {
  // Not qualified, idle 0.20 / 0.25 x L (60k / 100k): one extra pulse at a random phase (8 %) in half of the periods that
  // starts together with the acceleration (t0 = 6 s, 20k / 50k RPM/s to 1.1 x L) and continues; window 10 s. Lead time
  // before the true speed crosses the limit of the first evaluation that is not VALID and of the first W07 from t0 on.
  std::string d;
  for (double rate : {50000.0, 20000.0}) {
    int n = 0, none = 0, early = 0, noNv = 0, noW = 0; double nvLo = 1e9, nvHi = -1e9, wLo = 1e9, wHi = -1e9;
    for (double L : {60000.0, 100000.0}) for (double fr : {0.20, 0.25}) for (int k = 0; k < 8; k++) {
      const DistRun X = distRun(L, fr * L, DI_SHARE, true, 0.5, 0.0, 0.0, 0.0, rate, 6.0, k, true, wideOpt(L, 10.0));
      n++; none += X.e06 < 0; early += X.early >= 0;
      double nv = -1, w7 = -1;
      for (const ERow& w : X.R.rows) if (w.t >= X.t0 && w.st != RpmV2::VALID) { nv = w.t; break; }
      for (double t : X.R.w07) if (t >= X.t0) { w7 = t; break; }
      if (nv < 0) noNv++; else { nvLo = std::min(nvLo, X.tLim - nv); nvHi = std::max(nvHi, X.tLim - nv); }
      if (w7 < 0) noW++; else { wLo = std::min(wLo, X.tLim - w7); wHi = std::max(wHi, X.tLim - w7); }
    }
    d += fmt("%.0fk RPM/s: first evaluation not VALID %.1f..%.1f s before the crossing (never in %d runs), first W07 %.1f..%.1f s before the crossing (none in %d runs), no E06 after the crossing within the window %d, early E06 %d, of %d runs; ",
             rate / 1000, nvLo, nvHi, noNv, wLo, wHi, noW, none, early, n);
  }
  info(o, "P18at", "[known limit] ppr 1, not qualified, idle 0.20 / 0.25 x limit (60k / 100k): an extra pulse (8 % of the period) at a random phase in 50 % of the periods that starts together with an acceleration at 50k / 20k RPM/s to 1.1 x limit and continues: how long before the true speed crosses the limit the first evaluation is not VALID and the first W07 is reported; E06 within 10 s after reaching 1.1 x limit", d);
}
static void tDenseWidth(TestOut& o) {
  // Not qualified, idle 0.20 / 0.25 x L: three extra pulses per period at random phases (0.10..0.90) from t0 = 3 s on,
  // continuing; +20k / 50k RPM/s from 2 s later to 1.1 x L, window 2 s. Noise width fixed at 60 / 100 us (above the 40 us
  // floor at every speed); for comparison 4 % of the period, which falls below the floor above 60,000 RPM.
  std::string d;
  auto cell = [](double L, double rate, double nwUs) {
    int none = 0;
    for (double fr : {0.20, 0.25}) for (int k = 0; k < 8; k++) {
      DistOpt op = wideOpt(L, 2.0); op.nwUs = nwUs;
      const DistRun X = distRun(L, fr * L, DI_THREE, true, 0.5, 1.0, 1.0, 0.0, rate, 3.0, k, true, op);
      none += X.e06 < 0 && X.early < 0;
    }
    return none;
  };
  for (double nw : {60.0, 100.0}) {
    d += fmt("%.0f us:", nw);
    for (double L : {60000.0, 100000.0, 120000.0, 140000.0}) for (double rate : {20000.0, 50000.0})
      d += fmt(" %.0fk %.0fk RPM/s %d", L / 1000, rate / 1000, cell(L, rate, nw));
    d += "; ";
  }
  d += "4 % of the period:";
  for (double L : {60000.0, 100000.0}) for (double rate : {20000.0, 50000.0}) d += fmt(" %.0fk %.0fk RPM/s %d", L / 1000, rate / 1000, cell(L, rate, 0.0));
  info(o, "P18au", "[known limit] ppr 1, not qualified, idle 0.20 / 0.25 x limit (60k..140k): three extra pulses per period at random phases, width fixed at 60 / 100 us, continuing through an acceleration at 20k / 50k RPM/s to 1.1 x limit: runs without any E06 (of 16 per limit and rate; window 2 s after reaching 1.1 x limit)", d);
}
static void tPairState(TestOut& o) {
  // A pair for 1 s at the idle speed S0 (10k..40k RPM in steps of 2.5k, S0 <= 0.45 x L; limits 60k / 100k / 152k), then a
  // clean single train for 1 / 3 s, then +50k / 100k / 150k RPM/s to 1.1 x L, no pulse loss, offsets 0..7. "Held": no
  // VALID evaluation after the pair (the halving state of an established pair lasts to the end of the run).
  std::string d;
  for (double rate : {50000.0, 100000.0, 150000.0}) {
    std::map<double, std::pair<int, int>> held;                    // S0 -> (held runs, runs)
    double hLo = 9, hHi = 0, vMax = 0, lateMax = -9; int other = 0, miss = 0, hMiss = 0;
    for (double L : {60000.0, 100000.0, 152000.0}) for (double S0 = 10000; S0 <= 40000; S0 += 2500) for (double q : {1.0, 3.0})
      for (int k = 0; k < 8; k++) {
        if (S0 > 0.45 * L) continue;
        const DistRun X = distRun(L, S0, DI_PAIR, false, 0.0, 1.0, q, 0.0, rate, 3.0, k, false, wideOpt(L, 2.0));
        double fv = -1;
        for (const ERow& w : X.R.rows) if (w.t > X.t0 + 1.0 && w.st == RpmV2::VALID) { fv = w.t; break; }
        auto& h = held[S0]; h.second++;
        if (fv < 0) {
          h.first++;
          if (X.R.e06 >= 0) { const double r = X.rp(X.R.e06 * 1e6) / L; hLo = std::min(hLo, r); hHi = std::max(hHi, r); } else hMiss++;
        } else {
          other++; vMax = std::max(vMax, X.rp(fv * 1e6) / S0);
          if (X.R.e06 < 0) miss++; else lateMax = std::max(lateMax, X.R.e06 - X.tLim);
        }
      }
    d += fmt("%.0fk RPM/s: held / runs by idle speed", rate / 1000);
    for (const auto& h : held) d += fmt(" %.1fk %d/%d", h.first / 1000, h.second.first, h.second.second);
    d += fmt("; E06 in the held runs at %s x limit (none in %d); in the %d others the first VALID at up to %.1f x the idle speed, E06 at most %.0f ms after the crossing, none %d; ",
             hHi > 0 ? fmt("%.2f..%.2f", hLo, hHi).c_str() : "n/a", hMiss, other, vMax, lateMax * 1e3, miss);
  }
  info(o, "P18av", "[known limit] ppr 1, a pair for 1 s at the idle speed (10k..40k), 1 / 3 s of a clean single train, then +50k / 100k / 150k RPM/s to 1.1 x limit (60k / 100k / 152k), no pulse loss: runs that stay in the halving state of the established pair (no VALID evaluation after the pair), E06 in them, and the first VALID in the others", d);
}
static void tPairHold(TestOut& o) {
  // A pair (extra pulse at 68 %) for 1 s at the idle speed, then a clean single train at the same speed for 3 s. Rows from
  // the end of the pair to the start of the acceleration: VALID rows above 1.25 x the true speed, rows with the E06
  // value at 2 x, and rows with an E06 value below the true speed (time after the end of the pair).
  int n = 0, valid = 0, hi = 0, rows = 0, low = 0, lowRuns = 0, twice = 0, shown = 0; double lastLow = 0; std::string d;
  for (double L : {60000.0, 100000.0, 152000.0}) for (double fr : {0.15, 0.20, 0.25, 0.30}) for (int k = 0; k < 8; k++) {
    const DistRun X = distRun(L, fr * L, DI_PAIR, false, 0.0, 1.0, 3.0, 0.0, 50000.0, 3.0, k, false);
    const double e = X.t0 + 1.0;
    int l = 0;
    for (const ERow& w : X.R.rows) {
      if (w.t <= e || w.t >= X.tA) continue;
      const double tr = X.rp(w.t * 1e6);
      rows++;
      if (w.st == RpmV2::VALID) { valid++; hi += w.rpm > 1.25 * tr; }
      if (w.e06 < 0.98 * tr) {
        l++; lastLow = std::max(lastLow, w.t - e);
        if (w.t - e > 0.21 && shown++ < 3) d += fmt("FAIL E06 value %.0f at %.2f s, true %.0f, %.2f s after the pair; ", w.e06, w.t, tr, w.t - e);
      }
      twice += w.st != RpmV2::VALID && w.e06 > 1.9 * tr && w.e06 < 2.1 * tr;
    }
    n++; low += l; lowRuns += l > 0;
  }
  d += fmt("%d runs, %d rows: VALID %d (above 1.25 x the true speed %d), not VALID with the E06 value at 2 x %d; E06 value below the true speed in %d rows of %d runs, latest %.0f ms after the end of the pair",
           n, rows, valid, hi, twice, low, lowRuns, lastLow * 1e3);
  check(o, "P18ao", "ppr 1 at 0.15..0.30 x limit (60k / 100k / 152k), a pair for 1 s, then a clean single train at constant speed for 3 s: never VALID above 1.25 x the true speed, E06 value below the true speed only within 0.2 s after the end of the pair",
        hi == 0 && lastLow <= 0.21, d);
}

// ------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv) {
  struct T { const char* name; void (*fn)(TestOut&); };
  const T tests[] = {{"fx", tFx}, {"discriminator", tDiscriminator}, {"asym", tAsym}, {"tones", tTones}, {"duty", tDuty},
                     {"loss", tLoss}, {"e07", tE07}, {"rules", tRules}, {"storm", tStormGuard}, {"wraps", tWraps}, {"tonerun", tToneRun},
                     {"pairSpacing", tPairSpacing}, {"pairNarrow", tPairNarrow}, {"pairAnalog1", tPairAnalog1}, {"pairAnalog2", tPairAnalog2},
                     {"pairAnalog3", tPairAnalog3}, {"pairPhase", tPairPhase}, {"pairHazards", tPairHazards}, {"bounce", tBounce},
                     {"lossRamp", tLossRamp}, {"bounds", tBounds}, {"holds", tHolds}, {"pairRules", tPairRules},
                     {"burstShort1", tBurstShort1}, {"burstShort2", tBurstShort2}, {"burstTwo", tBurstTwo}, {"burstLong", tBurstLong},
                     {"pairFact", tPairFact}, {"burstLoss", tBurstThenLoss}, {"fuzzCases", tFuzzCases},
                     {"noiseLead", tNoiseLead}, {"isolated", tIsolated}, {"accelPair", tAccelPair}, {"latePins", tLatePins},
                     {"noiseIdle", tNoiseIdle}, {"midTrain", tMidTrain}, {"bandEdges", tBandEdges}, {"holdEdges", tHoldEdges},
                     {"afterPair", tAfterPair}, {"episodePins", tEpisodePins}, {"ppr2Limits", tPpr2Limits},
                     {"doubledLead", tDoubledLead}, {"ppr1Limits", tPpr1Limits}, {"noiseThrough", tNoiseThrough},
                     {"noiseEnded", tNoiseEnded}, {"pairHold", tPairHold}, {"pairLoss", tPairLoss}, {"noiseEndedLong", tNoiseEndedLong},
                     {"noiseWithThrottle", tNoiseWithThrottle}, {"denseWidth", tDenseWidth}, {"pairState", tPairState}};
  const size_t nT = sizeof tests / sizeof tests[0];
  std::vector<TestOut> outs(nT); std::vector<double> secs(nT); std::atomic<size_t> next{0};
  unsigned nth = std::max(1u, std::thread::hardware_concurrency());
  if (argc > 1) nth = (unsigned)std::max(1, atoi(argv[1]));
  std::vector<std::thread> pool;
  const char* only = getenv("RPM_POLICY_ONLY");          // optional: comma-separated test names (default: all)
  // Groups whose rows are all INFO (none can FAIL): skipped with RPM_POLICY_SKIP_INFO=1 (mutate.sh). A listed group that
  // prints a PASS / FAIL row fails the run.
  const char* const infoOnly[] = {"ppr1Limits", "noiseEnded", "pairLoss", "noiseEndedLong", "noiseWithThrottle", "denseWidth", "pairState"};
  auto isInfoOnly = [&](const char* n) { for (const char* g : infoOnly) if (!strcmp(g, n)) return true; return false; };
  const char* si = getenv("RPM_POLICY_SKIP_INFO");
  const bool skipInfo = si && !strcmp(si, "1");
  auto selected = [&](const char* n) {
    if (skipInfo && isInfoOnly(n)) return false;
    if (!only || !*only) return true;
    const std::string l = std::string(",") + only + ",";
    return l.find(std::string(",") + n + ",") != std::string::npos;
  };
  for (unsigned i = 0; i < nth; i++) pool.emplace_back([&] {
    for (size_t k; (k = next++) < nT;) {
      if (!selected(tests[k].name)) continue;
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
  for (size_t k = 0; k < nT; k++) if (isInfoOnly(tests[k].name)) for (const Check& c : outs[k].checks)
    if (c.st != INFO) { printf("FAIL: group %s is listed as INFO only but prints the row %s\n", tests[k].name, c.id.c_str()); fail++; }
  if (skipInfo) { printf("\nSkipped (RPM_POLICY_SKIP_INFO=1, INFO rows only):"); for (const char* g : infoOnly) printf(" %s", g); printf("\n"); }
  printf("\nMeasured:\n");
  for (size_t k = 0; k < nT; k++) for (const std::string& n : outs[k].notes) printf("  %s\n", n.c_str());
  printf("\nTest CPU time:");
  for (size_t k = 0; k < nT; k++) printf(" %s=%.1fs", tests[k].name, secs[k]);
  printf("\n\nRESULT: %d PASS, %d FAIL, %d INFO\n", pass, fail, inf);
  return fail ? 1 : 0;
}
