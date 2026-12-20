// edges.h - event-driven harness for the RpmV2 policy tests: an explicit pin edge list (synthetic pulse trains, tones,
// analog waveforms through a comparator) -> GPIO CHANGE interrupt model -> loop() calling update().
// Interrupt model as in sim.h: an edge latches the status, the ISR runs latUs later (or when the previous ISR has
// finished), reads the pin and micros(); while the interrupt is masked (flash write or storm guard) the status stays
// latched and the ISR runs once after unmasking.
#pragma once
#include "sim.h"

#include <map>
#include <string>

struct Edge { double t; bool lvl; };          // t in microseconds of simulated time, pin level AFTER the edge

// Pin level sequence from (rise, fall) intervals in us (overlapping intervals are OR-ed).
inline std::vector<Edge> fromIntervals(std::vector<std::pair<double, double>> iv) {
  std::vector<std::pair<double, int>> ev;
  for (auto& p : iv) { if (p.second <= p.first) continue; ev.push_back({p.first, +1}); ev.push_back({p.second, -1}); }
  std::sort(ev.begin(), ev.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) {
    return a.first < b.first || (a.first == b.first && a.second < b.second); });
  std::vector<Edge> out; int c = 0;
  for (auto& e : ev) {
    const int prev = c; c += e.second;
    if (prev == 0 && c > 0) out.push_back({e.first, true});
    else if (prev > 0 && c == 0) out.push_back({e.first, false});
  }
  return out;
}

// Shaft pulse train: rpmOf(tUs) = true RPM; per revolution the pulses {phase, width} (fractions of a revolution);
// jitter = gaussian timing jitter (fraction of the revolution); keep(rev, k) = false drops pulse k of revolution rev.
struct PulseSpec { double phase, width; };
inline std::vector<std::pair<double, double>> shaftIntervals(const std::function<double(double)>& rpmOf, double t0, double t1,
                                                             const std::vector<PulseSpec>& ps, double jitter = 0.0, unsigned seed = 1,
                                                             const std::function<bool(long, int)>& keep = nullptr) {
  std::mt19937_64 rng(seed); std::normal_distribution<double> g(0, 1);
  std::vector<std::pair<double, double>> iv; double t = t0; long rev = 0;
  while (t < t1) {
    const double r = rpmOf(t);
    if (r <= 0) { t += 1000; continue; }
    const double T = 60e6 / r;
    for (int k = 0; k < (int)ps.size(); k++) {
      if (keep && !keep(rev, k)) continue;
      const double j = jitter > 0 ? g(rng) * jitter * T : 0;
      iv.push_back({t + ps[k].phase * T + j, t + ps[k].phase * T + j + ps[k].width * T});
    }
    t += T; rev++;
  }
  return iv;
}
// Square tone (comparator oscillation): frequency f Hz, duty, 0.2 % period jitter.
inline std::vector<std::pair<double, double>> toneIntervals(double f, double duty, double t0, double t1, unsigned seed = 7) {
  std::mt19937_64 rng(seed); std::normal_distribution<double> g(0, 1);
  std::vector<std::pair<double, double>> iv; const double P = 1e6 / f; double t = t0;
  while (t < t1) { const double p = P * (1 + 0.002 * g(rng)); iv.push_back({t, t + duty * p}); t += p; }
  return iv;
}
// Analog waveform v(tUs) sampled every 1 us through a comparator with hysteresis.
inline std::vector<Edge> analogEdges(const std::function<double(double)>& v, double t0, double t1, double thr, double hyst) {
  std::vector<Edge> out; int cmp = 0;
  for (double t = t0; t < t1; t += 1.0) {
    const double x = v(t);
    if (cmp == 0 && x > thr + hyst) { cmp = 1; out.push_back({t, true}); }
    else if (cmp == 1 && x < thr - hyst) { cmp = 0; out.push_back({t, false}); }
  }
  return out;
}
inline std::vector<Edge> mergeEdges(const std::vector<Edge>& a, double tSwitch, const std::vector<Edge>& b) {
  std::vector<Edge> out;
  for (const Edge& e : a) if (e.t < tSwitch) out.push_back(e);
  bool lvl = out.empty() ? false : out.back().lvl;
  for (const Edge& e : b) if (e.t >= tSwitch) { if (e.lvl != lvl) out.push_back(e); lvl = e.lvl; }
  return out;
}

struct ECtl { bool fuel = false, drive = false, masked = false; };
struct ECfg {
  double latUs = 2, svcUs = 3, loopMs = 1, loopJitterMs = 0;   // loop period 1 ms + uniform jitter [0, loopJitterMs]
  uint32_t bootUs = 0, bootMs = 0; unsigned seed = 1; bool initLevel = false;
  std::function<ECtl(double)> ctl = [](double) { return ECtl(); };   // argument: simulated time in s
  std::function<void(double, RpmV2&)> hook = nullptr;                // before update(), argument in s
  std::function<void(uint32_t, double, RpmV2&)> post = nullptr;      // after update(): the nowMs it was given, time in s
};
struct ERow {                                                          // one per 100 ms evaluation, after update()
  double t; RpmV2::State st; RpmV2::Shape sh; float rpm, e06, fast; bool amb, trusted, rot, e06Trip, e07Trip, qual;
  std::string noise;
};
struct ERun {
  std::vector<ERow> rows; double e06 = -1, e07 = -1, qual = -1; float e06Rpm = 0;
  std::vector<double> w07, w08; std::vector<float> w08Rpm; long isr = 0, irqOff = 0;
  int count(const std::function<bool(const ERow&)>& p, double from = -1, double to = 1e99) const {
    int n = 0; for (const ERow& w : rows) if (w.t >= from && w.t <= to && p(w)) n++; return n;
  }
  int n(double from = -1, double to = 1e99) const { return count([](const ERow&) { return true; }, from, to); }
};

// edges sorted by time; T = duration in us.
inline ERun runEdges(RpmV2& r, const std::vector<Edge>& edges, double T, const ECfg& c) {
  ERun R; size_t i = 0; bool pin = c.initLevel, pend = false; double pendAt = 0, busy = -1, tick = 0; long nEval = 0;
  std::mt19937 rng(c.seed); std::uniform_real_distribution<double> u(0.0, 1.0);
  auto us32 = [&](double t) { return (uint32_t)(c.bootUs + (uint64_t)std::floor(t)); };
  g_irq = IrqProbe();
  ECtl k = c.ctl(0);
  bool masked = k.masked; double unmaskAt = 0;
  while (tick <= T) {
    for (;;) {                                                       // edges and ISR runs before this loop tick
      const double ne = i < edges.size() ? edges[i].t : 1e300;
      const double ni = (pend && !masked) ? std::max(pendAt, unmaskAt) : 1e300;
      const double nx = std::min(ne, ni);
      if (nx >= tick) break;
      if (ni <= ne) { pend = false; r.onEdge(pin, us32(ni)); R.isr++; busy = ni + c.svcUs; }
      else { if (edges[i].lvl != pin) { pin = edges[i].lvl; if (!pend) { pend = true; pendAt = std::max(edges[i].t + c.latUs, busy); } } i++; }
    }
    k = c.ctl(tick / 1e6);
    if (c.hook) c.hook(tick / 1e6, r);
    const uint32_t nowMs = (uint32_t)(c.bootMs + (uint64_t)std::floor(tick / 1000.0));
    const bool wasOff = g_irq.off;
    r.update(nowMs, us32(tick), k.fuel, k.drive);
    if (c.post) c.post(nowMs, tick / 1e6, r);
    if (!wasOff && g_irq.off) R.irqOff++;
    const bool m = k.masked || g_irq.off;
    if (masked && !m) unmaskAt = tick;                               // a latched edge is serviced after unmasking
    masked = m;
    if (r.overspeedTrip() && R.e06 < 0) { R.e06 = tick / 1e6; R.e06Rpm = r.tripRpm(); }
    if (r.rpmLostTrip() && R.e07 < 0) R.e07 = tick / 1e6;
    if (r.engineQualified() && R.qual < 0) R.qual = tick / 1e6;
    if (r.takeW07()) R.w07.push_back(tick / 1e6);
    if (r.takeW08()) { R.w08.push_back(tick / 1e6); R.w08Rpm.push_back(r.w08Rpm()); }
    const long ev = (long)std::floor(tick / 100000.0 + 1e-9);
    if (ev != nEval) {
      nEval = ev;
      R.rows.push_back({tick / 1e6, r.state(), r.shape(), r.rpm(), r.e06Rpm(), r.fastRpm(), r.ambiguous(), r.trusted(),
                        r.rotationProven(), r.overspeedTrip(), r.rpmLostTrip(), r.engineQualified(), r.noiseName()});
    }
    tick += c.loopMs * 1000.0 + (c.loopJitterMs > 0 ? u(rng) * c.loopJitterMs * 1000.0 : 0.0);
  }
  return R;
}
