// sim.h - physical RPM sensor model + ESP32 CHANGE-interrupt emulation + loop emulation for the RpmV2 host tests.
//
// Signal (per 1 us step, physical model of the sensor chain):
//   v = amp*A(f*ppr)*sin(2*pi*ppr*theta) + aS*A(N f)*sin(2*pi*N*theta + phi(t)) + sigma*noise + ESC PWM spikes + tone
//   A(f) = f/sqrt(f^2+hpFc^2) (AC-coupled chain: at rest the comparator input sits on its threshold),
//   noise = 2-pole low-passed gaussian (rms sigma, corner noiseFc), starter field and PWM spikes only while the
//   starter is on, tone = periodic interferer (comparator oscillation). Comparator with hysteresis +-hyst around thr.
//   Optional overlays at the pin: sparse random pulses (Poisson), edge storm (pin toggles directly).
// Interrupt: GPIO CHANGE. An edge sets the (latched) status; the ISR runs latencyUs later, reads the pin level and
// micros() at that moment and calls RpmV2::onEdge(); it is busy for serviceUs; edges while busy re-trigger it once.
// While irqMasked (flash write) the status stays latched and the ISR runs once after unmasking.
// Loop: every 1 ms update(millis, micros, fuel, drive). micros()/millis() start at bootUs/bootMs (wrap tests).
// drive = the starter drives the shaft (Ctl::starterField or Ctl::drive).
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <functional>
#include <random>
#include <vector>

// Critical-section probe (thread-local: tests may run in parallel threads). Must precede RpmV2.h.
struct CsProbe { int depth = 0, maxDepth = 0; long enters = 0; };
inline thread_local CsProbe g_cs;
#define RPMV2_ENTER_CRITICAL() do { if (++g_cs.depth > g_cs.maxDepth) g_cs.maxDepth = g_cs.depth; ++g_cs.enters; } while (0)
#define RPMV2_EXIT_CRITICAL() do { --g_cs.depth; } while (0)
// Interrupt-storm guard hooks: masking the pin interrupt is emulated by the simulators (edges latch, the ISR runs once
// after unmasking).
struct IrqProbe { bool off = false; long disables = 0, enables = 0; };
inline thread_local IrqProbe g_irq;
#define RPMV2_IRQ_DISABLE() do { g_irq.off = true; ++g_irq.disables; } while (0)
#define RPMV2_IRQ_ENABLE() do { g_irq.off = false; ++g_irq.enables; } while (0)
// Loop-work counter (records copied/scanned, intervals, sort steps): a host-independent measure of the cost of update().
inline thread_local uint64_t g_cost = 0;
#define RPMV2_COST(n) (g_cost += (uint64_t)(n))
#include "../../../PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h"

struct SigCfg {
  double sigma = 0.0, noiseFc = 2500, hyst = 0.01, hpFc = 3.0, thr = 0.0, amp = 1.0;
  int N = 0; double aS = 0.0, phiHz = 0.05;              // starter field (pole pairs, amplitude, phase drift)
  double pwmHz = 16000, pwmAmp = 0.0, pwmTau = 2e-6;     // ESC PWM spikes
  double toneHz = 0.0, toneAmp = 0.0;                    // periodic interferer
  double sparseRate = 0.0, sparseWidthUs = 1000;         // Poisson pulses forced high at the pin
  double stormEdgesPerSec = 0.0; bool stormPeriodic = true;
  int ppr = 1;                                           // physical pulses per revolution
  bool invert = false;                                   // pin level inverted
  double latencyUs = 2, serviceUs = 3;
  uint32_t bootUs = 0, bootMs = 0;
  unsigned seed = 1;
};

struct Ctl { bool fuel = false, starterField = false, sensor = true, irqMasked = false, storm = false, drive = false; };

struct Row {
  double t, truth; float rpm, frpm, raw, fast; RpmV2::State st; uint8_t q; bool e06, e07, qual; uint32_t edgesPs;
};

struct Result {
  std::vector<Row> rows;                                 // every 10 ms, after update()
  double firstE06 = -1, firstE07 = -1, firstQual = -1, firstValid = -1;
  std::vector<double> w07;                               // times takeW07() returned true
  long rising = 0, isrCalls = 0, csErrors = 0;
  double maxUpdateNs = 0, T = 0;                        // maxUpdateNs: thread CPU time (information only)
  uint64_t maxUpdateCost = 0;                           // largest RPMV2_COST sum of one update() call
  float e06Rpm = 0;
};

using RpmFn = std::function<double(double)>;
using CtlFn = std::function<Ctl(double)>;
using HookFn = std::function<void(double, RpmV2&)>;

inline double rampv(double t, double t0, double t1, double v0, double v1) {
  if (t <= t0) return v0;
  if (t >= t1) return v1;
  return v0 + (v1 - v0) * (t - t0) / (t1 - t0);
}

inline Result simulate(RpmV2& r, const SigCfg& c, double T, const RpmFn& rpmOf, const CtlFn& ctlOf,
                       const HookFn& hook = nullptr, bool timeUpdates = false) {
  Result R; R.T = T;
  std::mt19937_64 rng(c.seed);
  std::normal_distribution<double> gauss(0.0, 1.0);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  const double dt = 1e-6;
  const double aN = 1.0 - std::exp(-2.0 * M_PI * c.noiseFc * dt);
  double k = 1.0;
  if (c.sigma > 0) {      // calibrate the 2-pole output to rms 1
    double y1 = 0, y2 = 0, s2 = 0; const int n = 400000;
    for (int i = 0; i < n; i++) { y1 += aN * (gauss(rng) - y1); y2 += aN * (y1 - y2); if (i > 1000) s2 += y2 * y2; }
    k = 1.0 / std::sqrt(s2 / (n - 1001));
  }
  const double spikeDecay = std::exp(-dt / c.pwmTau);
  double y1 = 0, y2 = 0, theta = uni(rng), spike = 0, nextPwm = 0, pwmSign = 1;
  double glitchUntil = -1, nextSparse = c.sparseRate > 0 ? -std::log(uni(rng)) / c.sparseRate : 1e99;
  double nextStorm = 0; bool stormLevel = false;
  int cmp = 0; bool pinPrev = c.invert; bool pend = false; double pendAt = 0, busyUntil = -1;
  Ctl ctl;
  g_irq = IrqProbe();
  const long steps = std::lround(T / dt);
  for (long i = 0; i < steps; i++) {
    const double t = (double)i / 1e6;                   // exact for decimal step times (hooks compare t)
    const uint32_t nowUs = (uint32_t)(c.bootUs + (uint64_t)i);
    if (i % 1000 == 0) {                                 // ---- loop() tick
      ctl = ctlOf(t);
      if (hook) hook(t, r);
      const uint32_t nowMs = (uint32_t)(c.bootMs + (uint64_t)(i / 1000));
      if (timeUpdates) {
        timespec a, b;                                   // thread CPU time: host preemption is not update() cost
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
        g_cost = 0;
        r.update(nowMs, nowUs, ctl.fuel, ctl.starterField || ctl.drive);
        R.maxUpdateCost = std::max(R.maxUpdateCost, g_cost);
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
        R.maxUpdateNs = std::max(R.maxUpdateNs, (double)(b.tv_sec - a.tv_sec) * 1e9 + (double)(b.tv_nsec - a.tv_nsec));
      } else {
        r.update(nowMs, nowUs, ctl.fuel, ctl.starterField || ctl.drive);
      }
      if (g_cs.depth != 0) R.csErrors++;
      if (r.overspeedTrip() && R.firstE06 < 0) { R.firstE06 = t; R.e06Rpm = r.tripRpm(); }
      if (r.rpmLostTrip() && R.firstE07 < 0) R.firstE07 = t;
      if (r.engineQualified() && R.firstQual < 0) R.firstQual = t;
      if (r.state() == RpmV2::VALID && R.firstValid < 0) R.firstValid = t;
      if (r.takeW07()) R.w07.push_back(t);
      if (i % 10000 == 0) {
        Row w{t, rpmOf(t), r.rpm(), r.rpmSmoothed(), r.rpmRaw(), r.fastRpm(), r.state(), r.quality(),
              r.overspeedTrip(), r.rpmLostTrip(), r.engineQualified(), r.edgesPerSec()};
        R.rows.push_back(w);
      }
    }
    // ---- physics
    const double f = rpmOf(t) / 60.0;
    theta += f * dt;
    double v = 0.0;
    if (ctl.sensor && f > 0) {
      const double fp = f * c.ppr, Ap = fp / std::sqrt(fp * fp + c.hpFc * c.hpFc);
      v = c.amp * Ap * std::sin(2.0 * M_PI * c.ppr * theta);
    }
    if (ctl.starterField && c.N > 0 && c.aS > 0 && f > 0) {
      const double fN = f * c.N, AN = fN / std::sqrt(fN * fN + c.hpFc * c.hpFc);
      v += c.aS * AN * std::sin(2.0 * M_PI * c.N * theta + 2.0 * M_PI * c.phiHz * t);
    }
    if (c.sigma > 0) { y1 += aN * (gauss(rng) * k - y1); y2 += aN * (y1 - y2); v += c.sigma * y2; }
    if (ctl.starterField && c.pwmAmp > 0) {
      if (t >= nextPwm) { spike += pwmSign * c.pwmAmp; pwmSign = -pwmSign; nextPwm += 1.0 / (2.0 * c.pwmHz); }
      v += spike; spike *= spikeDecay;
    } else nextPwm = t;
    if (c.toneAmp > 0) v += c.toneAmp * std::sin(2.0 * M_PI * c.toneHz * t);
    if (cmp == 0 && v > c.thr + c.hyst) { cmp = 1; R.rising++; }
    else if (cmp == 1 && v < c.thr - c.hyst) cmp = 0;
    bool pin = cmp != 0;
    if (c.sparseRate > 0) {
      if (t >= nextSparse) { glitchUntil = t + c.sparseWidthUs * 1e-6; nextSparse = t - std::log(uni(rng)) / c.sparseRate; }
      if (t < glitchUntil) pin = true;
    }
    if (ctl.storm && c.stormEdgesPerSec > 0) {
      if (t >= nextStorm) {
        stormLevel = !stormLevel;
        nextStorm = t + (c.stormPeriodic ? 1.0 / c.stormEdgesPerSec : -std::log(uni(rng)) / c.stormEdgesPerSec);
      }
      pin = stormLevel;
    }
    if (c.invert) pin = !pin;
    // ---- CHANGE interrupt
    if (pin != pinPrev) { pinPrev = pin; if (!pend) { pend = true; pendAt = std::max(t + c.latencyUs * 1e-6, busyUntil); } }
    if (pend && t >= pendAt - 1e-9 && !ctl.irqMasked && !g_irq.off) {
      pend = false;
      if (g_cs.depth != 0) R.csErrors++;              // an ISR can never run inside the critical section
      r.onEdge(pin, nowUs);
      R.isrCalls++;
      busyUntil = t + c.serviceUs * 1e-6;
    }
  }
  return R;
}

// ---- small helpers for checks
inline bool within(double x, double y, double tol) { return std::fabs(x - y) <= tol * std::max(1.0, std::fabs(y)); }
template <class P> inline bool allRows(const Result& R, P p) { for (const Row& w : R.rows) if (!p(w)) return false; return true; }
template <class P> inline int countRows(const Result& R, P p) { int n = 0; for (const Row& w : R.rows) if (p(w)) n++; return n; }
