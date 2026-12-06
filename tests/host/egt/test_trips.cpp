// Trip evaluators: E02 over-temperature (fast ramp, slow approach, gaps, fault patterns, 2-of-3 votes) and E03
// (continuous invalid time and the flapping-sensor read window).
#include "egt_test.h"

#include <algorithm>
#include <string.h>

namespace {

const uint32_t P = 120;

// The OLD updateEgt() trip logic (before the fix), reduced to what decides E02: a sample is only checked when the
// previous read was valid, and the check uses the PREVIOUS value for the absolute limit.
struct OldFirmware {
  bool ok = false; double c = NAN; uint32_t lastGoodMs = 0;
  bool trip = false; double projAtTrip = NAN;
  void read(bool fault, double tc, uint32_t now, bool pumpOn, double egtMax, double pegt) {
    if (fault) { ok = false; return; }
    if (ok && !isnan(c)) {
      double dt = (uint32_t)(now - lastGoodMs) / 1000.0;
      if (dt > 0.05) {
        double g = (tc - c) / dt;
        if (!pumpOn && fabs(g) > 25.0) g = g > 0 ? 8.0 : -8.0;
        double proj = tc + 3.0 * g;
        if (pumpOn && ((c > 100.0 && proj > pegt) || c > egtMax) && !trip) { trip = true; projAtTrip = proj; }
      }
    }
    c = tc; ok = true; lastGoodMs = now;
  }
};

struct RampResult { int kCross = -1, kTrip = -1; double cAtTrip = NAN, projAtTrip = NAN; };

// Fuel on, 20 C for 10 frames, then a ramp of `rate` C/s starting `phaseMs` after a frame, capped at 900 C.
// faultEvery > 0: every faultEvery-th frame is a SHORT_GND fault frame.
RampResult runRamp(double rate, uint32_t phaseMs, float egtMax, float pegt, int faultEvery) {
  EgtGuard g; RampResult r;
  const uint32_t t0 = 5000, tr = t0 + 10 * P + phaseMs;
  for (int k = 0; k < 80; k++) {
    uint32_t t = t0 + (uint32_t)k * P;
    double T = t < tr ? 20.0 : std::min(900.0, 20.0 + rate * (t - tr) / 1000.0);
    bool fault = faultEvery > 0 && k > 12 && k % faultEvery == 0;
    if (!fault && r.kCross < 0 && quant(T) > egtMax) r.kCross = k;
    uint8_t ev = g.update(fault ? mkFault(EgtFrame::SHORT_GND) : mkFrame(T), t, true, egtMax, pegt);
    if ((ev & EgtGuard::EV_E02) && r.kTrip < 0) { r.kTrip = k; r.cAtTrip = g.c(); r.projAtTrip = g.projected3s(); }
  }
  return r;
}

}  // namespace

void testTrips() {
  beginTest("E02: 1500 C/s ramp 20->900 trips <= 2 samples after crossing");
  {
    int worstAbs = -99, worstDef = -99, worstAlt = -99;
    double cDef = 0, pDef = 0;
    for (uint32_t ph = 0; ph < P; ph += 10) {
      RampResult a = runRamp(1500.0, ph, 800.0f, 1.0e9f, 0);   // absolute limit only (PEGT disabled)
      RampResult d = runRamp(1500.0, ph, 800.0f, 740.0f, 0);   // defaults: PEGT trips earlier
      RampResult x = runRamp(1500.0, ph, 800.0f, 1.0e9f, 2);   // every 2nd frame faulted, absolute only
      CHECKM(a.kCross >= 0 && a.kTrip >= 0 && a.kTrip <= a.kCross + 2, "abs ph %u: cross %d trip %d", ph, a.kCross, a.kTrip);
      CHECKM(d.kTrip >= 0 && d.kTrip <= d.kCross + 2, "def ph %u: cross %d trip %d", ph, d.kCross, d.kTrip);
      CHECKM(x.kTrip >= 0 && x.kTrip <= x.kCross + 4, "alt ph %u: cross %d trip %d", ph, x.kCross, x.kTrip);
      worstAbs = std::max(worstAbs, a.kTrip - a.kCross);
      worstAlt = std::max(worstAlt, x.kTrip - x.kCross);
      if (d.kTrip - d.kCross > worstDef) { worstDef = d.kTrip - d.kCross; cDef = d.cAtTrip; pDef = d.projAtTrip; }
    }
    note("1500 C/s: absolute-only trip at crossing%+d samples (worst of 12 phases); with PEGT 740 at crossing%+d "
         "(EGT %.0f C, PEGT %.0f C); every 2nd frame faulted: crossing%+d frames", worstAbs, worstDef, cDef, pDef, worstAlt);
    // Slower real ramps also trip in time.
    const double rates[] = {800.0, 300.0, 100.0};
    for (double rate : rates) {
      RampResult a = runRamp(rate, 37, 800.0f, 1.0e9f, 0);
      CHECKM(a.kTrip >= 0 && a.kTrip <= a.kCross + 2, "rate %.0f: cross %d trip %d", rate, a.kCross, a.kTrip);
    }
  }

  beginTest("E02: slow approach with +-0.5 C noise, 2-of-3 rule");
  {
    int edgesNaive = 0, edgesGuard = 0; double earliestGuardT = 1e9, latestGuardT = -1e9, earliestNaiveT = 1e9;
    for (uint64_t seed = 1; seed <= 20; seed++) {
      EgtGuard g; Lcg rng(seed);
      bool prevNaive = false, prevGuard = false, firstG = false, firstN = false;
      uint32_t t = 1000;
      for (int k = 0; k < 600; k++, t += P) {                     // 798 -> 805.2 C at 0.1 C/s
        double T = 798.0 + 0.1 * k * 0.12;
        double raw = quant(T + (rng.uni() - 0.5));
        uint8_t ev = g.update(mkFrame(raw), t, true, 800.0f, 1.0e9f);
        bool naive = raw > 800.0, guard = (ev & EgtGuard::EV_E02) != 0;
        if (naive && !prevNaive) edgesNaive++;
        if (guard && !prevGuard) edgesGuard++;
        if (naive && !firstN) { firstN = true; earliestNaiveT = std::min(earliestNaiveT, T); }
        if (guard && !firstG) { firstG = true; earliestGuardT = std::min(earliestGuardT, T); latestGuardT = std::max(latestGuardT, T); }
        prevNaive = naive; if (ev & EgtGuard::EV_SAMPLE) prevGuard = guard;
      }
      CHECKM(firstG, "seed %llu: never tripped", (unsigned long long)seed);
    }
    // Raw <= T + 0.5 + 0.125 (LSB rounding): no frame can exceed 800 before T > 799.375.
    CHECKM(earliestGuardT > 799.375, "first trip at true %.3f C", earliestGuardT);
    CHECKM(latestGuardT <= 800.625 + 3 * 0.012, "latest first trip at true %.3f C", latestGuardT);
    CHECKM(edgesGuard * 2 < edgesNaive, "rising edges guard %d naive %d", edgesGuard, edgesNaive);
    note("slow approach (20 seeds): first trip at true EGT %.2f..%.2f C (naive 1-sample rule from %.2f C); "
         "trip-signal rising edges guard %d vs naive %d", earliestGuardT, latestGuardT, earliestNaiveT, edgesGuard, edgesNaive);

    // PEGT path: 0.5 C/s towards PEGT 740 (ideal trip at true 738.5 C), old 2-point projection for comparison.
    double newMin = 1e9, newMax = -1e9, oldMin = 1e9, oldMax = -1e9;
    for (uint64_t seed = 1; seed <= 20; seed++) {
      EgtGuard g; OldFirmware o; Lcg rng(100 + seed);
      bool doneN = false;
      uint32_t t = 1000;
      for (int k = 0; k < 1200 && !(doneN && o.trip); k++, t += P) {
        double T = 700.0 + 0.5 * k * 0.12;
        double raw = quant(T + (rng.uni() - 0.5));
        uint8_t ev = g.update(mkFrame(raw), t, true, 800.0f, 740.0f);
        bool oldWas = o.trip;
        o.read(false, raw, t, true, 800.0, 740.0);
        if ((ev & EgtGuard::EV_E02) && !doneN) { doneN = true; newMin = std::min(newMin, T); newMax = std::max(newMax, T); }
        if (o.trip && !oldWas) { oldMin = std::min(oldMin, T); oldMax = std::max(oldMax, T); }
      }
      CHECKM(doneN, "PEGT seed %llu never tripped", (unsigned long long)seed);
    }
    // c lags ~1 sample and the projection keeps ~1.8 C of noise (+-0.5 C uniform reads): early by a few C at most,
    // and at least 3x closer to the ideal 738.5 C than the old 2-point rule.
    CHECKM(newMin >= 733.5 && newMax <= 740.0, "PEGT first trip at true %.2f..%.2f C", newMin, newMax);
    CHECKM((738.5 - newMin) * 3.0 < (738.5 - oldMin), "new %.2f old %.2f", newMin, oldMin);
    note("PEGT 740 approached at 0.5 C/s with +-0.5 C noise: new trips at true %.2f..%.2f C (ideal 738.5), "
         "old 2-point rule at %.2f..%.2f C", newMin, newMax, oldMin, oldMax);
  }

  beginTest("E02: after a gap the provisional sample cannot complete a trip");
  {
    // C: last pre-gap sample already hot (1 vote); the provisional sample after the gap votes but cannot complete
    // the trip; the first confirmed sample (3rd frame) trips.
    EgtGuard g; uint32_t t = 1000;
    for (int i = 0; i < 10; i++, t += P) g.update(mkFrame(790.0), t, true, 800.0f, 1.0e9f);
    uint8_t e = 0;
    for (int i = 0; i < 2; i++, t += P) e = g.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f);
    CHECK((e & EgtGuard::EV_SAMPLE) && !(e & EgtGuard::EV_E02) && g.c() == 850.0f);
    for (int i = 0; i < 8; i++, t += P) g.update(mkFault(EgtFrame::SHORT_GND), t, true, 800.0f, 1.0e9f);
    CHECK(g.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f) == 0); t += P;   // restart: pending
    e = g.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f); t += P;           // provisional
    CHECKM(e == EgtGuard::EV_SAMPLE, "provisional sample after gap: ev %d", e);
    e = g.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f); t += P;           // confirmed
    CHECKM((e & EgtGuard::EV_SAMPLE) && (e & EgtGuard::EV_E02) && g.c() == 850.0f, "first confirmed: ev %d", e);
    // A: pre-gap cool, post-gap hot -> second accepted sample after the gap.
    EgtGuard a; t = 1000;
    for (int i = 0; i < 10; i++, t += P) a.update(mkFrame(790.0), t, true, 800.0f, 1.0e9f);
    for (int i = 0; i < 8; i++, t += P) a.update(mkFault(EgtFrame::SHORT_GND), t, true, 800.0f, 1.0e9f);
    uint8_t e1 = a.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f); t += P;
    uint8_t e2 = a.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f); t += P;
    uint8_t e3 = a.update(mkFrame(850.0), t, true, 800.0f, 1.0e9f); t += P;
    CHECK(e1 == 0 && e2 == EgtGuard::EV_SAMPLE && (e3 & EgtGuard::EV_E02));
    // Fuel turned on while the engine is already over the limit: trips at the next accepted sample.
    EgtGuard f; t = 1000;
    for (int i = 0; i < 20; i++, t += P) CHECK(!(f.update(mkFrame(900.0), t, false, 800.0f, 740.0f) & EgtGuard::EV_E02));
    CHECK(f.update(mkFrame(900.0), t, true, 800.0f, 740.0f) & EgtGuard::EV_E02); t += P;
    // Level output: repeats while fuel on and hot, silent with fuel off.
    int n = 0;
    for (int i = 0; i < 5; i++, t += P) n += (f.update(mkFrame(900.0), t, true, 800.0f, 740.0f) & EgtGuard::EV_E02) ? 1 : 0;
    CHECK(n == 5);
    CHECK(!(f.update(mkFrame(900.0), t, false, 800.0f, 740.0f) & EgtGuard::EV_E02)); t += P;
    // Cooling below both limits clears the run.
    for (int i = 0; i < 5; i++, t += P) f.update(mkFrame(600.0), t, false, 800.0f, 740.0f);
    CHECK(!(f.update(mkFrame(600.0), t, true, 800.0f, 740.0f) & EgtGuard::EV_E02));
    // Votes made with fuel off count: over, not over (fuel off), over with fuel on -> 2 of 3 -> trip at once.
    EgtOverTemp v;
    CHECK(!v.onSample(900.0f, 900.0f, false, 800.0f, 740.0f, true));
    CHECK(!v.onSample(600.0f, 600.0f, false, 800.0f, 740.0f, true));
    CHECK(v.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, true));
    // The trip needs the CURRENT sample over (the report shows the causing sample) and a confirmed sample.
    EgtOverTemp w;
    w.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, true); w.onSample(900.0f, 900.0f, false, 800.0f, 740.0f, true);
    CHECK(!w.onSample(600.0f, 600.0f, true, 800.0f, 740.0f, true));
    // Votes age out: after 3 samples below the limits a single hot sample does not trip.
    EgtOverTemp o;
    o.onSample(900.0f, 900.0f, false, 800.0f, 740.0f, true); o.onSample(900.0f, 900.0f, false, 800.0f, 740.0f, true);
    for (int i = 0; i < 3; i++) o.onSample(600.0f, 600.0f, true, 800.0f, 740.0f, true);
    CHECK(!o.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, true) && o.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, true));
    EgtOverTemp u;
    u.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, true);
    CHECK(!u.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, false) && u.onSample(900.0f, 900.0f, true, 800.0f, 740.0f, true));
  }

  beginTest("E02: 2 of the last 3 samples (every 2nd read low)");
  {
    // True EGT 850 C (absolute limit, PEGT off), every 2nd read 250 C low: the medians alternate 850/600; the old
    // 2-consecutive rule never tripped. Here: trip at the 3rd sample of the pattern, reporting the hot sample.
    EgtGuard g; uint32_t t = 1000; int kTrip = -1; float cTrip = NAN;
    for (int i = 0; i < 10; i++, t += P) g.update(mkFrame(790.0), t, true, 800.0f, 1.0e9f);
    for (int k = 0; k < 40 && kTrip < 0; k++, t += P) {
      uint8_t ev = g.update(mkFrame(k % 2 ? 600.0 : 850.0), t, true, 800.0f, 1.0e9f);
      if (ev & EgtGuard::EV_E02) { kTrip = k; cTrip = g.c(); }
    }
    CHECKM(kTrip >= 0 && kTrip <= 4 && cTrip == 850.0f, "abs: trip at read %d, c %.1f", kTrip, cTrip);
    const int kAbs = kTrip;
    // Projection limit, same pattern: 760 C (over PEGT 740, under 800) alternating with 500 C.
    EgtGuard h; t = 1000; kTrip = -1; cTrip = NAN; float pTrip = NAN;
    for (int i = 0; i < 10; i++, t += P) h.update(mkFrame(700.0), t, true, 800.0f, 740.0f);
    for (int k = 0; k < 40 && kTrip < 0; k++, t += P) {
      uint8_t ev = h.update(mkFrame(k % 2 ? 500.0 : 760.0), t, true, 800.0f, 740.0f);
      if (ev & EgtGuard::EV_E02) { kTrip = k; cTrip = h.c(); pTrip = h.projected3s(); }
    }
    CHECKM(kTrip >= 0 && kTrip <= 10 && cTrip == 760.0f && pTrip > 740.0f, "pegt: trip at read %d, c %.1f proj %.1f", kTrip, cTrip, pTrip);
    note("every 2nd read low (old 2-consecutive rule: never): absolute limit trips at read %d, projection limit at read %d",
         kAbs, kTrip);
  }

  beginTest("E02: projection gate c > 100 C (fast rise from cold)");
  {
    // 250 C/s from 60 C: the projection passes 740 C long before c does; it may only count once c > 100 C.
    EgtGuard g; uint32_t t = 1000; float cTrip = NAN, firstOver100 = NAN;
    for (int i = 0; i < 10; i++, t += P) g.update(mkFrame(60.0), t, true, 800.0f, 740.0f);
    for (int k = 1; k < 40 && isnan(cTrip); k++, t += P) {
      uint8_t ev = g.update(mkFrame(60.0 + 250.0 * k * 0.12), t, true, 800.0f, 740.0f);
      if ((ev & EgtGuard::EV_SAMPLE) && g.c() > 100.0f && isnan(firstOver100)) firstOver100 = g.c();
      if (ev & EgtGuard::EV_E02) cTrip = g.c();
    }
    CHECKM(cTrip > 100.0f && cTrip <= 200.0f, "trip at c %.1f (first sample above 100: %.1f)", cTrip, firstOver100);
    EgtOverTemp ot;  // proj only, c <= 100: never
    CHECK(!ot.onSample(100.0f, 5000.0f, true, 800.0f, 740.0f, true) && !ot.onSample(100.0f, 5000.0f, true, 800.0f, 740.0f, true));
    note("250 C/s from 60 C, PEGT 740: E02 at c = %.1f C", cTrip);
  }

  beginTest("E02: intermittent-fault patterns (old firmware blind)");
  {
    // fw-safety-4: 950 C, fuel on, every 2nd read faulted.
    EgtGuard g; OldFirmware o; uint32_t t = 1000; int kTrip = -1;
    for (int k = 0; k < 84; k++, t += P) {                       // 10 s
      bool fault = k % 2 == 1;
      uint8_t ev = g.update(fault ? mkFault(EgtFrame::SHORT_GND) : mkFrame(950.0), t, true, 800.0f, 740.0f);
      o.read(fault, 950.0, t, true, 800.0, 740.0);
      if ((ev & EgtGuard::EV_E02) && kTrip < 0) kTrip = k;
    }
    CHECKM(kTrip >= 0 && kTrip <= 6, "alternating faults: trip at frame %d", kTrip);
    CHECK(!o.trip);
    const int kAlt = kTrip;
    // ECU222-like bursts at 900 C: 28 faulted, 9 good, 19 faulted (2 Hz log rows -> x4 reads).
    EgtGuard b; OldFirmware ob; t = 1000; kTrip = -1;
    int k = 0;
    auto run = [&](bool fault, int n) {
      for (int i = 0; i < n; i++, k++, t += P) {
        uint8_t ev = b.update(fault ? mkFault(EgtFrame::SHORT_VCC) : mkFrame(900.0), t, true, 800.0f, 740.0f);
        ob.read(fault, 900.0, t, true, 800.0, 740.0);
        if ((ev & EgtGuard::EV_E02) && kTrip < 0) kTrip = k;
      }
    };
    run(true, 112); run(false, 36); run(true, 76);
    CHECKM(kTrip >= 112 && kTrip <= 112 + 3, "burst pattern: trip at frame %d (good window starts at 112)", kTrip);
    note("intermittent faults at 950/900 C: alternating -> trip at frame %d; ECU222-like burst -> trip at frame %d "
         "(good window starts at 112); old logic: alternating %s, burst %s", kAlt, kTrip,
         o.trip ? "tripped" : "never tripped in 10 s", ob.trip ? "tripped" : "never tripped");
  }

  beginTest("E02: non-finite limits fall back to 800/740");
  {
    EgtGuard g; uint32_t t = 1000; int n = 0;
    for (int i = 0; i < 10; i++, t += P) n += (g.update(mkFrame(745.0), t, true, NAN, NAN) & EgtGuard::EV_E02) ? 1 : 0;
    CHECK(n > 0);
    EgtGuard h; n = 0;
    for (int i = 0; i < 10; i++, t += P) n += (h.update(mkFrame(735.0), t, true, INFINITY, -INFINITY) & EgtGuard::EV_E02) ? 1 : 0;
    CHECK(n == 0);
    EgtOverTemp ot;
    CHECK(!ot.onSample(810.0f, 810.0f, true, NAN, 2000.0f, true) && ot.onSample(810.0f, 810.0f, true, NAN, 2000.0f, true));
    EgtOverTemp ot2;  // a NaN projection above 100 C counts as over
    CHECK(!ot2.onSample(300.0f, NAN, true, 800.0f, 740.0f, true) && ot2.onSample(300.0f, NAN, true, 800.0f, 740.0f, true));
  }

  beginTest("E03: fuel on and EGT invalid >= 1000 ms");
  {
    // No EGT at all, fuel on at t=1000, polled every 10 ms.
    EgtGuard g; uint32_t first = 0;
    for (uint32_t t = 1000; t <= 3000; t += 10) if (g.e03(t, true) && !first) first = t;
    CHECKM(first == 2000, "first E03 at %u", first);
    // Valid EGT, sensor dies (a fault frame every 120 ms): the 13th bad read (last good + 1560 ms) trips before the
    // continuous rule would (ok lost at +600, E03 at +1600).
    EgtGuard d; uint32_t t = 1000, lastGood = 0; first = 0;
    for (; t < 1000 + 20 * P; t += 10) {
      if ((t - 1000) % P == 0) { d.update(mkFrame(500.0), t, true, 800.0f, 740.0f); lastGood = t; }
      CHECK(!d.e03(t, true));
    }
    for (; t < lastGood + 3000; t += 10) {
      if ((t - 1000) % P == 0) d.update(mkFault(EgtFrame::OPEN), t, true, 800.0f, 740.0f);
      if (d.e03(t, true) && !first) first = t;
    }
    CHECKM(first == lastGood + 1560, "E03 at last good + %u ms", first - lastGood);
    CHECK(strcmp(d.faultText(), "OPEN") == 0);
    // Fuel interruptions restart the timer; trip 1000 ms after the last fuel-on edge.
    EgtGuard f; first = 0;
    for (uint32_t tt = 0; tt <= 4000; tt += 10) {
      bool fuel = !(tt >= 900 && tt < 950) && !(tt >= 1850 && tt < 1900);
      if (f.e03(10000 + tt, fuel) && !first) first = tt;
    }
    CHECKM(first == 2900, "after fuel interruptions: first E03 at +%u", first);
    // EGT recovers before 1000 ms: no trip, timer restarts.
    EgtGuard r; bool any = false;
    for (uint32_t tt = 0; tt <= 1500; tt += 10) {
      if (tt == 840 || tt == 960 || tt == 1080 || tt == 1200 || tt == 1320 || tt == 1440)
        r.update(mkFrame(300.0), 20000 + tt, true, 800.0f, 740.0f);
      any |= r.e03(20000 + tt, true);
    }
    CHECK(!any);
    // After a trip: fuel off clears it; fuel on again needs another full 1000 ms. Level while held.
    EgtGuard l; int held = 0; first = 0;
    for (uint32_t tt = 0; tt <= 1500; tt += 10) held += l.e03(30000 + tt, true) ? 1 : 0;
    CHECK(held == 51);                                            // 1000..1500 ms inclusive
    CHECK(!l.e03(31600, false));
    for (uint32_t tt = 0; tt <= 1200; tt += 10) if (l.e03(31610 + tt, true) && !first) first = tt;
    CHECK(first == 1000);
    // Polled only at the read period (worst case): trip within 1000..1120 ms.
    EgtGuard s; first = 0;
    for (uint32_t tt = 0; tt <= 2000; tt += P) if (s.e03(40000 + tt + 55, true) && !first) first = tt;
    CHECK(first >= 1000 && first <= 1120);
    // Pure timer: wrap-safe, latched while fuel stays on (even when the EGT comes back), cleared by fuel off.
    EgtInvalidTimer it;
    CHECK(!it.poll(0xFFFFFFFFu - 499u, true, false, 0));
    CHECK(!it.poll(499u, true, false, 0) && it.poll(500u, true, false, 0) && it.poll(0x80000000u, true, false, 0));
    CHECK(it.poll(0x80000001u, true, true, 0));
    CHECK(!it.poll(0x80000002u, false, true, 0) && !it.poll(0x80000003u, true, true, 0));
    CHECK(!it.poll(10u, true, true, 12) && it.poll(11u, true, true, 13));
  }

  beginTest("E03: flapping sensor (more than half of 24 reads bad)");
  {
    // Reference model: E03 = fuel on and (!ok >= 1000 ms or >= 13 of the last 24 reads since fuel-on FAULT/INVALID).
    // Random bursty patterns, fuel on after 2 s of good frames; e03() every 10 ms, a read every 120 ms.
    int mismatches = 0, trips = 0, cases = 0;
    for (uint64_t seed = 1; seed <= 300; seed++) {
      Lcg r(seed); EgtGuard g;
      double pBad = 0.2 + 0.6 * r.uni(); int burst = 1 + (int)(r.next() % 6);
      std::vector<int> win; bool ref = false, firedRef = false; uint32_t invalidSince = 0; bool inv = false;
      int k = 0; bool bad = false; int left = 0;
      for (uint32_t t = 10000; t < 22000; t += 10) {
        bool fuel = t >= 12000;
        if ((t - 10000) % P == 0) {
          if (left == 0) { bad = fuel && r.uni() < pBad; left = burst; }
          left--;
          g.update(bad ? mkFault(EgtFrame::SHORT_GND) : mkFrame(500.0 + (k++ % 3)), t, fuel, 800.0f, 740.0f);
          if (fuel) { win.push_back(bad ? 1 : 0); if (win.size() > 24) win.erase(win.begin()); }
        }
        if (!g.ok(t)) { if (!inv) { inv = true; invalidSince = t; } } else inv = false;
        int nb = 0; for (int b : win) nb += b;
        if (fuel && ((inv && t - invalidSince >= 1000) || nb >= 13)) firedRef = true;
        ref = fuel && firedRef;
        bool got = g.e03(t, fuel);
        if (got != ref) mismatches++;
        if (got) break;
      }
      cases++; trips += ref ? 1 : 0;
    }
    CHECKM(mismatches == 0, "%d mismatches vs the reference model (%d cases, %d tripped)", mismatches, cases, trips);
    // Pairs of good frames between fault bursts (EGT shown valid ~60 % of the time): the old timer never fired.
    for (int n = 6; n <= 13; n++) {
      EgtGuard g; uint32_t first = 0;
      for (int k = 0; k < 120; k++) {
        uint32_t t = 10000 + (uint32_t)k * P;
        bool fuel = k >= 10;
        bool good = k < 10 || (k - 10) % n < 2;
        g.update(good ? mkFrame(500.0) : mkFault(EgtFrame::SHORT_GND), t, fuel, 800.0f, 740.0f);
        if (g.e03(t, fuel) && !first) first = t - (10000 + 10 * P);
      }
      CHECKM(first > 0 && first <= 2600, "2 good + %d faults: E03 %u ms after fuel on", n - 2, first);
    }
    // 1 good read of 3 (EGT never shown invalid): E03.
    {
      EgtGuard g; bool any = false;
      for (int k = 0; k < 60; k++) {
        uint32_t t = 10000 + (uint32_t)k * P;
        g.update(k < 5 || k % 3 == 0 ? mkFrame(500.0) : mkFault(EgtFrame::OPEN), t, k >= 5, 800.0f, 740.0f);
        any |= g.e03(t, k >= 5);
      }
      CHECK(any);
    }
    // Exact alternation (12 of 24) for 60 s: no E03 (E02 works on the good half, see the intermittent-fault test).
    {
      EgtGuard g; bool any = false;
      for (int k = 0; k < 500; k++) {
        uint32_t t = 10000 + (uint32_t)k * P;
        g.update(k % 2 ? mkFault(EgtFrame::SHORT_GND) : mkFrame(500.0), t, true, 800.0f, 740.0f);
        any |= g.e03(t, true) || g.e03(t + 60, true);
      }
      CHECK(!any);
    }
    // Only reads made while fuel is on count: 20 bad reads with fuel off, then good reads with fuel on -> no E03.
    {
      EgtGuard g; bool any = false;
      for (int k = 0; k < 60; k++) {
        uint32_t t = 10000 + (uint32_t)k * P;
        bool fuel = k >= 22;
        g.update(k < 20 ? mkFault(EgtFrame::SHORT_GND) : mkFrame(500.0), t, fuel, 800.0f, 740.0f);
        any |= g.e03(t, fuel);
      }
      CHECK(!any);
    }
    // Latched while fuel stays on: the EGT comes back after an E03 -> still E03 until fuel goes off.
    {
      EgtGuard g; uint32_t t = 10000; bool fired = false;
      for (; t < 13000; t += P) { g.update(mkFault(EgtFrame::OPEN), t, true, 800.0f, 740.0f); fired |= g.e03(t, true); }
      for (int i = 0; i < 10; i++, t += P) g.update(mkFrame(400.0), t, true, 800.0f, 740.0f);
      CHECK(fired && g.ok(t - P) && g.e03(t, true));
      CHECK(!g.e03(t + 1, false) && !g.e03(t + 2, true));
    }
    note("2 good + 4..11 fault reads (EGT valid 41..100 %% of the time): E03 within 2.6 s of fuel on; 300 random bursty "
         "patterns match the reference model (%d tripped)", trips);
  }
}
