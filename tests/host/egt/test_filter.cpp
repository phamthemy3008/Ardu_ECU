// Filter / validity state machine: glitch gate, ramps, gap/restart, ok timeout, CJ check, gradient, noise gain, wrap.
#include "egt_test.h"

#include <algorithm>
#include <string.h>

namespace {

const uint32_t P = 120;  // read period (ms)

// Drives one guard with a frame every P ms and records what the firmware would see.
struct Sim {
  EgtGuard g;
  uint32_t t;
  bool fuel = false;
  float egtMax = 800.0f, pegt = 740.0f;
  uint32_t samples = 0, e02 = 0;
  double maxC = -1e9, minC = 1e9;
  explicit Sim(uint32_t t0 = 1000) : t(t0) {}
  uint8_t feed(uint32_t raw) {
    uint8_t ev = g.update(raw, t, fuel, egtMax, pegt);
    if (ev & EgtGuard::EV_SAMPLE) { samples++; maxC = std::max(maxC, (double)g.c()); minC = std::min(minC, (double)g.c()); }
    if (ev & EgtGuard::EV_E02) e02++;
    t += P;
    return ev;
  }
  void feedN(uint32_t raw, int n) { for (int i = 0; i < n; i++) feed(raw); }
};

double stddev(const std::vector<double>& v) {
  if (v.size() < 2) return 0;
  double m = 0; for (double x : v) m += x; m /= v.size();
  double s = 0; for (double x : v) s += (x - m) * (x - m);
  return sqrt(s / (v.size() - 1));
}

}  // namespace

void testFilter() {
  // ------------------------------------------------------------------------------------------------
  beginTest("glitch: ECU222 burst + 2047.75 + isolated 177.0");
  {
    Sim s; const double cj = 28.0;
    s.feedN(mkFrame(45.25, cj), 20);
    s.feedN(mkFault(EgtFrame::SHORT_GND, cj), 58);                 // 7 s fault burst
    CHECK(!s.g.ok(s.t) && strcmp(s.g.faultText(), "SHORT_GND") == 0);
    uint8_t e1 = s.feed(mkFields(0x1FFF, (uint32_t)lround(cj * 16), 0));  // 2047.75 C, first frame after the burst
    CHECK(e1 == 0 && s.g.lastFrame().reason == EgtFrame::R_TC_RANGE);
    uint8_t e2 = s.feed(mkFrame(45.25, cj));                       // restart: pending
    uint8_t e3 = s.feed(mkFrame(45.25, cj));                       // agrees -> first sample
    CHECK(e2 == 0 && (e3 & EgtGuard::EV_SAMPLE) && s.g.ok(s.t - 1) && s.g.c() == 45.25f);
    s.feed(mkFrame(177.0, cj));                                    // isolated +132 C (ECU222 365479)
    CHECK(s.g.c() == 45.25f);
    s.feedN(mkFrame(45.25, cj), 3);
    s.feedN(mkFault(EgtFrame::SHORT_GND, cj), 2);
    s.feedN(mkFrame(45.75, cj), 10);
    CHECKM(s.maxC <= 45.75 && s.minC >= 45.25, "filtered range %.2f..%.2f", s.minC, s.maxC);
    CHECK(s.g.ok(s.t - 1) && s.g.invalidFrames() == 1 && s.g.faultFrames() == 60);
    note("ECU222 pattern: filtered stayed %.2f..%.2f C (raw had 2047.75 and 177.0)", s.minC, s.maxC);

    Sim s2; // 177.0 as the FIRST good frame after a long burst (restart path)
    s2.feedN(mkFrame(45.25, cj), 10);
    s2.feedN(mkFault(EgtFrame::SHORT_GND, cj), 20);
    CHECK(s2.feed(mkFrame(177.0, cj)) == 0);
    CHECK(s2.feed(mkFrame(45.25, cj)) == 0);   // disagrees by > 100 C -> becomes the pending frame
    CHECK(s2.feed(mkFrame(45.25, cj)) & EgtGuard::EV_SAMPLE);
    s2.feedN(mkFrame(45.25, cj), 5);
    CHECKM(s2.maxC <= 45.25, "max %.2f", s2.maxC);
  }

  beginTest("glitch: ECU220 all-zero words (0.0 C)");
  {
    Sim s;
    s.feedN(mkFrame(44.5), 20);
    uint32_t lastGood = s.t - P;
    CHECK(s.g.ok(lastGood + 599) && !s.g.ok(lastGood + 600));
    s.feedN(0x00000000u, 13);                                      // 1.5 s of all-zero words
    CHECK(!s.g.ok(s.t) && strcmp(s.g.faultText(), "SPI/WIRING") == 0 && s.g.invalidFrames() == 13);
    s.feedN(mkFrame(44.25), 5);
    CHECK(s.g.ok(s.t - 1));
    CHECKM(s.minC >= 44.25, "min %.2f (0.0 must never pass)", s.minC);
  }

  beginTest("glitch: bit-shifted frames rejected by CJ check");
  {
    Sim s; const uint32_t base = mkFrame(44.25, 28.0);
    s.feedN(base, 10);
    s.feed(base << 2); s.feed(base << 2);                          // 177 C / CJ 112 twice in a row
    CHECK(s.g.lastFrame().cls == EgtFrame::INVALID && s.g.lastFrame().reason == EgtFrame::R_CJ_JUMP);
    s.feed(base << 1);                                             // 88.5 C / CJ 56
    s.feed(base >> 1);                                             // halved (reserved bit or CJ jump)
    s.feedN(base, 5);
    CHECKM(s.maxC <= 44.25 && s.minC >= 44.25, "filtered %.2f..%.2f", s.minC, s.maxC);
    CHECK(s.g.invalidFrames() == 4 && s.g.ok(s.t - 1));
    // Real, persistent CJ step (board warms / sensor swap): adopted after 3 frames, ok never lost.
    Sim r;
    r.feedN(mkFrame(300.0, 25.0), 10);
    uint8_t a = r.feed(mkFrame(300.0, 32.0)), b = r.feed(mkFrame(300.0, 32.0)), c = r.feed(mkFrame(300.0, 32.0));
    CHECK(a == 0 && b == 0 && (c & EgtGuard::EV_SAMPLE));
    CHECK(r.g.ok(r.t - 1) && r.g.invalidFrames() == 2);
    // A 5 C cold-junction jump at 28 C (limit 4 C) is a shifted frame.
    Sim j;
    j.feedN(mkFrame(300.0, 28.0), 10);
    j.feed(mkFrame(300.0, 33.0));
    CHECK(j.g.lastFrame().cls == EgtFrame::INVALID && j.g.lastFrame().reason == EgtFrame::R_CJ_JUMP);
    // Slow CJ drift (0.5 C per frame) is never rejected.
    Sim d;
    for (int i = 0; i < 60; i++) d.feed(mkFrame(300.0, 20.0 + 0.5 * i));
    CHECK(d.g.invalidFrames() == 0 && d.samples == 59);
  }

  beginTest("glitch: isolated +-300 C frames next to faults, hot, fuel on");
  {
    Sim s; s.fuel = true;
    s.feedN(mkFrame(650.0), 10);
    for (int cyc = 0; cyc < 300; cyc++) {                          // 2100 frames
      s.feed(mkFrame(650.0)); s.feed(mkFrame(650.0));
      s.feed(mkFault(EgtFrame::SHORT_VCC));
      s.feed(mkFrame(cyc % 2 ? 950.0 : 350.0));                    // wrong but plausible, between two faults
      s.feed(mkFault(EgtFrame::SHORT_GND));
      s.feed(mkFrame(650.0)); s.feed(mkFrame(650.0));
    }
    CHECKM(s.e02 == 0, "E02 fired %u times", s.e02);
    CHECKM(s.maxC == 650.0 && s.minC == 650.0, "visible spike: %.2f..%.2f", s.minC, s.maxC);
    CHECK(s.g.gradientKnown() && fabs(s.g.gradientCps()) < 0.01 && s.g.ok(s.t - 1));
    // Same at 720 C (20 C below PEGT 740): a +300 C frame must not reach the projection.
    Sim h; h.fuel = true;
    h.feedN(mkFrame(720.0), 10);
    double maxProj = 0;
    for (int i = 0; i < 400; i++) {
      h.feed(mkFrame(i % 9 == 4 ? 1020.0 : 720.0));
      maxProj = std::max(maxProj, (double)h.g.projected3s());
    }
    CHECKM(h.e02 == 0 && maxProj <= 720.01, "e02=%u maxProj=%.2f", h.e02, maxProj);
    // During a 100 C/s ramp: a +300 frame every 10th read never shows above the true current value.
    Sim r; r.fuel = false;
    double worst = -1e9;
    for (int k = 0; k < 40; k++) {
      double tr = 300.0 + 100.0 * k * 0.12;
      r.feed(mkFrame(k % 10 == 5 ? tr + 300.0 : tr));
      if (r.g.ok(r.t - 1)) worst = std::max(worst, (double)r.g.c() - quant(tr));
    }
    CHECKM(worst <= 0.0, "filtered exceeded the true value by %.2f C", worst);
    note("isolated +-300 C frames: 0 E02, no visible spike (filtered 650.00 flat; 720 C case max PEGT %.2f)", maxProj);
  }

  beginTest("glitch: documented limits of median-of-3");
  {
    // A plausible wrong value on 2 CONSECUTIVE reads (unshifted, CJ normal) is indistinguishable from a real step at
    // 120 ms resolution and passes for <= 2 samples. Pinned here so a change is noticed.
    Sim s;
    s.feedN(mkFrame(45.25, 28.0), 10);
    s.feed(mkFrame(177.0, 28.0)); s.feed(mkFrame(177.0, 28.0));
    s.feedN(mkFrame(45.25, 28.0), 5);
    CHECK(s.maxC == 177.0);
    // Every-other-frame glitches (50 %) are not removed by a median of 3 either.
    Sim a;
    a.feedN(mkFrame(400.0), 10);
    for (int i = 0; i < 20; i++) a.feed(mkFrame(i % 2 ? 700.0 : 400.0));
    CHECK(a.maxC == 700.0);
    note("median-3 limits: a 2-read plausible glitch passes (max %.1f); 50 %% alternating glitches pass (max %.1f)",
         s.maxC, a.maxC);
  }

  // ------------------------------------------------------------------------------------------------
  beginTest("ramp: monotonic ramps pass with exactly 1 sample lag");
  {
    const double rates[] = {1500.0, 800.0, 300.0, -1500.0, -300.0};
    for (double rate : rates) {
      Sim s;
      double start = rate > 0 ? 20.0 : 900.0;
      s.feedN(mkFrame(start), 10);
      std::vector<double> raw;
      int badLag = 0, n = 0;
      for (int k = 0; k < 60; k++) {
        double v = start + rate * (k + 1) * 0.12;
        v = std::min(900.0, std::max(20.0, v));
        raw.push_back(quant(v));
        uint8_t ev = s.feed(mkFrame(v));
        CHECKM(ev & EgtGuard::EV_SAMPLE, "rate %.0f k %d: no sample", rate, k);
        double prev = k > 0 ? raw[k - 1] : quant(start);
        n++;
        if (fabs(s.g.c() - prev) > 1e-3) badLag++;
      }
      CHECKM(badLag == 0, "rate %.0f: %d/%d samples not equal to the previous raw frame", rate, badLag, n);
    }
  }

  // ------------------------------------------------------------------------------------------------
  beginTest("restart: gap > 600 ms needs 2 frames within 100 C");
  {
    Sim s;
    s.feedN(mkFrame(400.0), 10);
    s.feedN(mkFault(EgtFrame::OPEN), 5);                           // last good at t0, next good at t0+720 -> gap
    CHECK(s.feed(mkFrame(400.0)) == 0 && !s.g.ok(s.t - P));
    CHECK(s.feed(mkFrame(400.0)) & EgtGuard::EV_SAMPLE);
    CHECK(strcmp(s.g.faultText(), "OPEN") == 0);                   // text of the last bad frame is kept

    Sim e;                                                         // 4 faults: next good exactly 600 ms later
    e.feedN(mkFrame(400.0), 10);
    e.feedN(mkFault(EgtFrame::OPEN), 4);
    CHECK(e.feed(mkFrame(400.0)) & EgtGuard::EV_SAMPLE);

    Sim d;                                                         // disagreeing frames never make it ok
    d.feedN(mkFault(EgtFrame::SHORT_GND), 3);
    for (int i = 0; i < 20; i++) CHECK(d.feed(mkFrame(i % 2 ? 600.0 : 400.0)) == 0);
    CHECK(!d.g.ok(d.t));
    CHECK(d.feed(mkFrame(600.0)) & EgtGuard::EV_SAMPLE);           // previous frame was 600 -> agree
    CHECK(d.g.c() == 600.0f);

    Sim b1; b1.feed(mkFrame(400.0));                               // boundary: exactly 100 C agrees
    CHECK(b1.feed(mkFrame(500.0)) & EgtGuard::EV_SAMPLE);
    CHECK(b1.g.c() == 500.0f);                                     // first sample = newer frame
    Sim b2; b2.feed(mkFrame(400.0));
    CHECK(b2.feed(mkFrame(500.25)) == 0);

    Sim p;                                                         // power-up state
    CHECK(!p.g.ok(0) && isnan(p.g.c()) && isnan(p.g.projected3s()) && isnan(p.g.gradientCps()) && !p.g.gradientKnown());
    CHECK(strcmp(p.g.faultText(), "SPI/WIRING") == 0);
    CHECK(p.feed(mkFrame(25.0)) == 0 && !p.g.ok(p.t));
    CHECK(p.feed(mkFrame(25.25)) & EgtGuard::EV_SAMPLE);
    CHECK(p.g.ok(p.t - P));

    Sim w;                                                         // pending frame older than 600 ms is dropped
    w.feed(mkFrame(300.0));
    w.feedN(mkFault(EgtFrame::OPEN), 6);
    CHECK(w.feed(mkFrame(300.0)) == 0);
    CHECK(w.feed(mkFrame(300.0)) & EgtGuard::EV_SAMPLE);

    // reset() returns to the exact power-up state (nothing survives).
    Sim r; r.fuel = true;
    r.feedN(mkFrame(900.0), 10);
    r.g.reset();
    CHECK(!r.g.ok(r.t) && r.g.goodFrames() == 0 && r.g.faultFrames() == 0 && r.g.invalidFrames() == 0);
    CHECK(isnan(r.g.c()) && strcmp(r.g.faultText(), "SPI/WIRING") == 0);
    CHECK(r.feed(mkFrame(900.0)) == 0);                            // needs a new agreeing pair
    uint8_t ev = r.feed(mkFrame(900.0));
    CHECK((ev & EgtGuard::EV_SAMPLE) && !(ev & EgtGuard::EV_E02)); // E02 counter was cleared by reset()
  }

  beginTest("restart: provisional first sample (glitch right after a fault burst)");
  {
    // Steady T, fuel on, 5 faulted reads (gap 720 ms), then T+X, T, T, ...: the unfiltered 2nd frame after the burst
    // is shown once but never enters the gradient and cannot complete an E02 on its own.
    int falseTrips = 0; double worstGrad = 0;
    const double temps[] = {300.0, 500.0, 650.0, 700.0, 735.0};
    for (double T : temps) for (int x = 1; x < 100; x += 2) {
      Sim s; s.fuel = true;
      s.feedN(mkFrame(T), 12);
      s.feedN(mkFault(EgtFrame::SHORT_GND), 5);
      s.feed(mkFrame(T));                                          // pending
      uint8_t ev = s.feed(mkFrame(T + x));                         // provisional
      CHECK((ev & EgtGuard::EV_SAMPLE) && !s.g.gradientKnown() && s.g.projected3s() == s.g.c());
      for (int i = 0; i < 10; i++) {
        s.feed(mkFrame(T));
        if (s.g.gradientKnown()) worstGrad = std::max(worstGrad, fabs((double)s.g.gradientCps()));
      }
      falseTrips += s.e02 ? 1 : 0;
    }
    CHECKM(falseTrips == 0, "%d false E02", falseTrips);
    CHECKM(worstGrad < 1e-3, "gradient after the restart reached %.2f C/s", worstGrad);
    // A gradient from before the gap is never reused: 200 C/s ramp, burst, then steady -> projection = value.
    Sim m;
    for (int k = 0; k < 12; k++) m.feed(mkFrame(300.0 + 200.0 * k * 0.12));
    CHECK(m.g.gradientKnown() && m.g.gradientCps() > 150.0f);
    m.feedN(mkFault(EgtFrame::SHORT_GND), 5);
    m.feed(mkFrame(560.0));
    m.feed(mkFrame(560.0));
    CHECKM(m.g.ok(m.t - P) && !m.g.gradientKnown() && m.g.projected3s() == 560.0f, "proj %.1f", m.g.projected3s());
    // A real step that stays: the 3rd frame confirms it (E02 at the first confirmed sample, not the provisional one).
    Sim h; h.fuel = true;
    h.feedN(mkFrame(790.0), 12);
    h.feedN(mkFault(EgtFrame::SHORT_GND), 5);
    CHECK(h.feed(mkFrame(850.0)) == 0);
    uint8_t p1 = h.feed(mkFrame(850.0));
    uint8_t c1 = h.feed(mkFrame(850.0));
    CHECKM((p1 & EgtGuard::EV_SAMPLE) && !(p1 & EgtGuard::EV_E02) && (c1 & EgtGuard::EV_E02), "ev %d %d", p1, c1);
    note("glitch +1..+99 C as the 2nd frame after a 5-read fault burst at 300..735 C: 0 false E02, gradient stays 0");
  }

  beginTest("glitch: bit-shifted frames at cold ambient (CJ -5..10 C)");
  {
    // One SCK edge too many (frame << 1) or missed (frame >> 1, D31 repeated) at TC 20..1300 C: the guard must not
    // accept a frame whose TC is off by more than 100 C; at CJ >= 3 C it must not accept any TC-changing shift.
    const double cjs[] = {-5.0, -1.0, 0.0, 0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 10.0};
    int accepted = 0, bigErr = 0, anyErrAbove3 = 0, words = 0;
    for (double cj : cjs) for (double tc = 20.0; tc <= 1300.0; tc += 7.25) for (int kind = 0; kind < 2; kind++) {
      uint32_t w = mkFrame(tc, cj);
      uint32_t r = kind == 0 ? (w << 1) : ((w >> 1) | (w & 0x80000000u));
      if (r == w) continue;
      Sim s;
      s.feedN(w, 6);
      s.feed(r); words++;
      if (s.g.lastFrame().cls != EgtFrame::GOOD) continue;
      accepted++;
      double e = fabs(s.g.lastFrame().tcC - tc);
      if (e > 100.0) bigErr++;
      if (cj >= 3.0 && e > 0.0) anyErrAbove3++;
    }
    CHECKM(bigErr == 0 && anyErrAbove3 == 0, "accepted %d of %d shifted words: %d with TC error > 100 C, %d TC-changing at CJ >= 3",
           accepted, words, bigErr, anyErrAbove3);
    // Real data near 0 C is not rejected: CJ drifting -2..+4 C with 1 LSB jitter, TC ramps up to 800 C/s.
    Sim d; Lcg rng(5); int rej = 0;
    for (int i = 0; i < 3000; i++) {
      double cj = -2.0 + 0.002 * i + ((int)(rng.next() % 3) - 1) * 0.0625;
      double ph = fmod(800.0 * i * 0.12, 2400.0);
      d.feed(mkFrame(20.0 + (ph < 1200.0 ? ph : 2400.0 - ph), cj));
      if (d.g.lastFrame().cls != EgtFrame::GOOD) rej++;
    }
    CHECKM(rej == 0, "%d real frames rejected", rej);
    // A real > 100 C step at cold ambient is adopted after 3 agreeing frames, and the frames after it are tracked.
    Sim j;
    j.feedN(mkFrame(100.0, 0.5), 10);
    uint8_t a = j.feed(mkFrame(260.0, 0.5)), b = j.feed(mkFrame(262.0, 0.5)), c = j.feed(mkFrame(264.0, 0.5));
    CHECKM(a == 0 && b == 0 && (c & EgtGuard::EV_SAMPLE) && j.g.lastFrame().reason == EgtFrame::R_NONE, "%d %d %d", a, b, c);
    for (int i = 0; i < 10; i++) j.feed(mkFrame(266.0 + 2.0 * i, 0.5));
    CHECKM(j.g.invalidFrames() == 2 && j.g.ok(j.t - P) && j.g.c() == 282.0f, "after the step: %u rejected, c %.1f",
           j.g.invalidFrames(), j.g.c());
    // 3 rejected frames re-baseline only if they agree with each other in TC too (within 100 C), not in CJ alone.
    Sim m;
    m.feedN(mkFrame(100.0, 0.5), 10);
    m.feed(mkFrame(300.0, 0.5)); m.feed(mkFrame(500.0, 0.5)); m.feed(mkFrame(700.0, 0.5));
    CHECK(m.g.lastFrame().cls == EgtFrame::INVALID && m.g.lastFrame().reason == EgtFrame::R_TC_STEP && m.g.invalidFrames() == 3);
    note("cold ambient: %d of %d single-bit-shifted words accepted, all with TC error <= 100 C (none at CJ >= 3 C)",
         accepted, words);
  }

  beginTest("restart: cold junction (|CJ| < 3 C), TC step check also right after a gap");
  {
    // CJ 0.25..2 C, fuel on at 300..600 C, a 720 ms OPEN burst, then 2 consecutive clock-slipped words (one SCK edge
    // too many: TC doubled; or missed: TC halved) that pass the decoder: both are rejected (TC step against the last
    // passed frame, or CJ jump), the real frames after them restart the filter; no wrong value is shown and no E02.
    const double cjs[] = {0.25, 0.5, 1.0, 2.0};
    const double tcs[] = {300.0, 450.0, 600.0};
    int cases = 0, bad = 0;
    for (double cj : cjs) for (double tc : tcs) for (int kind = 0; kind < 2; kind++) {
      Sim s; s.fuel = true;
      s.feedN(mkFrame(tc, cj), 30);
      s.feedN(mkFault(EgtFrame::OPEN, cj), 6);
      const uint32_t w = mkFrame(tc, cj), slip = kind == 0 ? (w << 1) : (w >> 1);
      if (egtDecodeFrame(slip).cls != EgtFrame::GOOD) continue;   // caught by the decoder already
      s.maxC = -1e9; s.minC = 1e9; cases++;
      s.feed(slip); const uint8_t r1 = s.g.lastFrame().reason;
      s.feed(slip); const uint8_t r2 = s.g.lastFrame().reason;
      s.feedN(w, 8);
      auto rejected = [](uint8_t why) { return why == EgtFrame::R_TC_STEP || why == EgtFrame::R_CJ_JUMP; };
      const bool okCase = rejected(r1) && rejected(r2) && s.e02 == 0 && s.maxC == quant(tc) &&
                          s.minC == quant(tc) && s.g.ok(s.t - P);
      if (!okCase) bad++;
      CHECKM(okCase, "CJ %.2f TC %.0f %s: reasons %d %d, shown %.1f..%.1f, E02 %u", cj, tc, kind ? ">>1" : "<<1", r1, r2,
             s.minC, s.maxC, s.e02);
    }
    CHECK(cases >= 20);
    // Cost: a real change > 100 C during the gap rejects 2 frames; the 3rd re-baselines and restarts the filter
    // (valid with the new value 360 ms after the first good frame), then the value is tracked.
    Sim r;
    r.feedN(mkFrame(300.0, 1.0), 20);
    r.feedN(mkFault(EgtFrame::OPEN, 1.0), 6);
    const uint32_t t0 = r.t;
    int rej = 0; uint32_t okAt = 0;
    for (int i = 0; i < 10; i++) {
      r.feed(mkFrame(450.0 + i, 1.0));
      if (r.g.lastFrame().cls != EgtFrame::GOOD) rej++;
      if (!okAt && r.g.ok(r.t - P)) okAt = r.t - P - t0;
    }
    CHECKM(rej == 2 && okAt == 360 && r.g.c() == 458.0f, "rejected %d, valid after %u ms, c %.1f", rej, okAt, r.g.c());
    // A run of rejected frames longer than 600 ms is a gap like a fault burst: the next good frame restarts the filter.
    Sim g;
    g.feedN(mkFrame(300.0, 25.0), 10);
    for (int i = 0; i < 6; i++) g.feed(mkFrame(300.0, i % 2 ? 45.0 : 35.0));   // CJ jumps that never agree
    CHECK(g.g.invalidFrames() == 6 && g.g.lastFrame().reason == EgtFrame::R_CJ_JUMP);
    CHECK(g.feed(mkFrame(300.0, 25.0)) == 0 && (g.feed(mkFrame(300.0, 25.0)) & EgtGuard::EV_SAMPLE));
    note("cold CJ 0.25..2 C: %d cases of 2 slipped words after a 720 ms burst, %d shown wrong / E02; a real step "
         "> 100 C during the gap: 2 frames rejected, valid after %u ms", cases, bad, okAt);
  }

  beginTest("ok: 600 ms timeout, stale value cleared");
  {
    Sim s;
    s.feedN(mkFrame(300.0), 10);
    uint32_t last = s.t - P;
    CHECK(s.g.ok(last + 599) && !s.g.ok(last + 600));
    s.feedN(mkFault(EgtFrame::SHORT_VCC), 4);                      // updates at last+120..+480
    CHECK(s.g.ok(s.t - 1) && s.g.c() == 300.0f && !s.g.ok(s.t));    // s.t == last+600
    s.feed(mkFault(EgtFrame::SHORT_VCC));                          // at last+600: expires
    CHECK(!s.g.ok(s.t) && isnan(s.g.c()) && isnan(s.g.projected3s()) && isnan(s.g.gradientCps()));
    // e03() also expires it (used when no frames arrive at all).
    Sim e;
    e.feedN(mkFrame(300.0), 10);
    uint32_t l2 = e.t - P;
    e.g.e03(l2 + 700, false);
    CHECK(isnan(e.g.c()) && !e.g.ok(l2 + 700));
  }

  // ------------------------------------------------------------------------------------------------
  beginTest("gradient: LSQ accuracy, sample count, 1 s window");
  {
    const double rates[] = {10.0, 50.0, 200.0, -100.0, 0.0};
    for (double rate : rates) {
      Sim s;
      int k = 0;
      double worst = 0;
      for (; k < 40; k++) {
        s.feed(mkFrame(400.0 + rate * k * 0.12));
        if (k >= 8) worst = std::max(worst, fabs(s.g.gradientCps() - rate));
        if (s.g.ok(s.t - P) && s.g.gradientKnown()) CHECK_NEAR(s.g.projected3s(), s.g.c() + 3.0f * s.g.gradientCps(), 1e-3);
        else if (s.g.ok(s.t - P)) CHECK(s.g.projected3s() == s.g.c() && isnan(s.g.gradientCps()));
      }
      CHECKM(worst <= std::max(0.01 * fabs(rate), 0.6), "rate %.0f: gradient error %.3f C/s", rate, worst);
    }
    // Sample count at power-up: the provisional sample (2nd frame) and the first 2 confirmed samples have no gradient,
    // the 3rd confirmed has; unknown means NAN and projected3s() == c (never a silent 0).
    Sim p;
    p.feed(mkFrame(100.0)); p.feed(mkFrame(110.0));
    CHECK(!p.g.gradientKnown() && isnan(p.g.gradientCps()) && p.g.projected3s() == p.g.c());
    p.feed(mkFrame(120.0));
    CHECK(!p.g.gradientKnown() && p.g.projected3s() == p.g.c());
    p.feed(mkFrame(130.0));
    CHECK(!p.g.gradientKnown() && p.g.projected3s() == p.g.c());
    p.feed(mkFrame(140.0));
    CHECK(p.g.gradientKnown() && fabs(p.g.gradientCps() - 83.333f) < 0.01f);
    // Good frames every 4th read (480 ms spacing): 3 samples within 1 s -> slope; every 5th (600 ms): 2 -> unknown.
    for (int every = 3; every <= 5; every++) {
      Sim s; double lastGrad = -1; bool known = false;
      for (int k = 0; k < 60; k++) {
        if (k % every == 0) s.feed(mkFrame(400.0 + 100.0 * k * 0.12)); else s.feed(mkFault(EgtFrame::SHORT_GND));
        lastGrad = s.g.gradientCps(); known = s.g.gradientKnown();
      }
      if (every < 5) CHECKM(known && fabs(lastGrad - 100.0) < 1.0, "every %d: grad %.2f", every, lastGrad);
      else CHECKM(!known && isnan(lastGrad) && s.g.projected3s() == s.g.c(), "every 5: grad %.2f (2 samples within 1 s)", lastGrad);
    }
    // Window edge with sparse samples (good frames 500 / 510 ms apart, 100 C/s): a sample exactly 1000 ms old still
    // counts (3 samples -> slope), one 1020 ms old does not (2 samples -> unknown), however long it runs.
    for (uint32_t sp = 500; sp <= 510; sp += 10) {
      EgtGuard e; bool known = false; float grad = NAN;
      for (uint32_t k = 0; k < 20; k++) {
        e.update(mkFrame(400.0 + 0.1 * k * sp), 1000 + k * sp, false, 800.0f, 740.0f);
        known = e.gradientKnown(); grad = e.gradientCps();
      }
      if (sp == 500) CHECKM(known && fabs(grad - 100.0f) < 0.5f, "500 ms apart: grad %.2f", grad);
      else CHECKM(!known && isnan(grad), "510 ms apart: grad %.2f", grad);
    }
    // Least squares, not a 2-point slope: samples 100,100,100,100,110 (120 ms apart) -> 16.67 C/s (2-point: 20.8).
    Sim q;
    q.feedN(mkFrame(100.0), 8);
    q.feed(mkFrame(110.0)); q.feed(mkFrame(110.0));
    CHECKM(fabs(q.g.c() - 110.0f) < 1e-3 && fabs(q.g.gradientCps() - 16.6667f) < 0.01f, "c %.2f grad %.3f",
           q.g.c(), q.g.gradientCps());
  }

  beginTest("gradient: noise gain vs old 2-point derivative (synthetic)");
  {
    const double sigmas[] = {0.1, 0.25, 0.5, 1.0};
    for (double sg : sigmas) {
      Sim s; OldDerivative old; Lcg rng(1234 + (uint64_t)(sg * 100));
      std::vector<double> gn, pn, go, po;
      for (int k = 0; k < 100000; k++) {
        double v = 600.0 + sg * rng.gauss();
        uint32_t ms = s.t;
        s.feed(mkFrame(v));
        old.feed(quant(v), ms);
        if (k > 10) { gn.push_back(s.g.gradientCps()); pn.push_back(s.g.projected3s()); go.push_back(old.grad); po.push_back(old.proj); }
      }
      double sgn = stddev(gn), spn = stddev(pn), sgo = stddev(go), spo = stddev(po);
      CHECKM(spn * 3.0 <= spo, "sigma %.2f: proj std new %.3f old %.3f", sg, spn, spo);
      note("read noise sigma %.2f C: dEGT std old %.2f / new %.2f C/s; PEGT std old %.2f / new %.2f C (gain %.1fx)",
           sg, sgo, sgn, spo, spn, spo / spn);
    }
  }

  // ------------------------------------------------------------------------------------------------
  beginTest("wrap: millis() 32-bit wrap");
  {
    const uint32_t t0 = 0xFFFFFFFFu - 2000u;
    Sim s(t0);
    s.feedN(mkFrame(300.0), 5);
    int noSample = 0; double worst = 0;
    for (int k = 0; k < 60; k++) {                                 // 50 C/s ramp straddling the wrap
      if (!(s.feed(mkFrame(300.0 + 50.0 * k * 0.12)) & EgtGuard::EV_SAMPLE)) noSample++;
      if (k >= 8) worst = std::max(worst, fabs(s.g.gradientCps() - 50.0));
    }
    CHECK(noSample == 0 && worst < 0.6 && s.t < t0);               // time really wrapped
    // Fault burst across the wrap -> restart detected.
    Sim b(0xFFFFFFFFu - 300u);
    b.feedN(mkFrame(300.0), 2);
    b.feedN(mkFault(EgtFrame::OPEN), 6);
    CHECK(b.t < 1000u && b.feed(mkFrame(300.0)) == 0 && (b.feed(mkFrame(300.0)) & EgtGuard::EV_SAMPLE));
    // ok() across the wrap.
    EgtGuard g;
    g.update(mkFrame(300.0), 0xFFFFFFFFu - 220u, false, 800, 740);
    g.update(mkFrame(300.0), 0xFFFFFFFFu - 100u, false, 800, 740);
    CHECK(g.ok(50u) && g.ok(0xFFFFFFFFu - 100u + 599u) && !g.ok(0xFFFFFFFFu - 100u + 600u));
    // A value never comes back to life 2^32 ms later when e03()/update() ran in between.
    EgtGuard h;
    h.update(mkFrame(300.0), 5000, false, 800, 740);
    h.update(mkFrame(300.0), 5120, false, 800, 740);
    CHECK(h.ok(5200));
    h.e03(20000, false);
    CHECK(!h.ok(5120u + 100u));                                    // == 2^32 ms later on a wrapped clock
    // A gap seen by e03() is remembered: a frame 2^32 ms later restarts the filter (nothing is mixed with the old
    // window).
    EgtGuard q;
    for (uint32_t tt = 5000; tt <= 5480; tt += P) q.update(mkFrame(300.0), tt, false, 800, 740);
    q.e03(20000, false);
    CHECK(q.update(mkFrame(300.0), 5600u, false, 800, 740) == 0 && (q.update(mkFrame(300.0), 5720u, false, 800, 740) & EgtGuard::EV_SAMPLE));
  }
}
