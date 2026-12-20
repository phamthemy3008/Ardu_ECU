// RpmV2.h - RPM measurement + over-speed (E06) / RPM-loss (E07) protection for the turbine shaft sensor.
// Pure C++, header only, host-testable: timestamps are passed in, no Arduino calls.
//
// ISR (GPIO CHANGE): rpmV2.onEdge(levelHigh, tUs). Run-length debouncer at the CONFIGURED floor only: every run (time
//   between two edges) >= floor is stored as a record {start, length, level, pulse flag} in a 256-entry ring.
//   Integer only, no loop, no call; per edge at most one record (a 32-bit and a 16-bit store) plus counters.
// Loop: rpmV2.update(millis(), micros(), fuelOn, driveOn) every pass. Each call copies the new records (critical
//   section, bounded by the ring size) and runs the interrupt-storm guard; every 10 ms the fast over-speed check,
//   every 100 ms the evaluation. Two pulse trains are built from the SAME records: (a) at the configured floor and
//   (b) re-debounced at the relative floor: 1/5 of the 80th-percentile a-interval, capped at half the typical
//   (75th-percentile) active and inactive run. Same trains -> measurement as before. Different -> classified:
//     SPORADIC (extra a-pulses on <= 1/4 of the b-intervals) or CHATTER (every extra run hugs an edge of an accepted
//     run: within 15 % of the period and outside 30..70 % of it; at ppr 1 also any extra run within max(12 % of the
//     period, 2 x floor + 10 us), at most 20 %, of an edge) -> measured on (b);
//     DUTY ((b) has <= 1/4 of the a-pulses and (a) is regular: narrow pulses) -> measured on (a);
//     AMBIG (anything else, e.g. a second pulse near mid-period; at ppr 1 also alternating pulse widths) -> not VALID
//     (reported as LOST, RPM 0, RNOISE=AMBIG).
//   Pair candidate (not VALID, not CHATTER; at ppr 1 only when no train is self-consistent): train (a) alternates
//     (even / odd interval medians differ >= 15 %) and the 8 sums of neighbouring intervals agree within +-15 % -> two
//     pulses per period at unequal spacing (shape PAIR unless AMBIG). Reported like AMBIG, never VALID. Its value (2
//     pulses per sum: the true speed at ppr 2, 2 x at ppr 1; at ppr 2 a bounce beyond the chatter window also reads
//     2 x) is the E06 candidate (window and fast path) and extends the step reference. Against a live reference set by
//     VALID evaluations, a pair 1.6..4 x it and not reachable at 150,000 RPM/s (for 1.8..2.2 x: at ppr 1 always, at
//     ppr 2 not reachable within at most PAIR_AGE_MS = 250 ms, however old the reference) is an occurrence: the first
//     is ambiguous with the reference kept (ppr 1: E06 on the higher single train; ppr 2: E06 also on the pair value,
//     below); a second within PAIR_HOLD_MS (700 ms) establishes it (the roles above) while occurrences recur within
//     700 ms; while established a measurement 1.6..2.5 x the kept reference is another occurrence (never VALID; a pair
//     followed by an evenly spaced 2 x train that does not end stays non-VALID: E07 when qualified). Released
//     (reference = the measurement again) when none occurred for 700 ms, the occurrences spanned < PAIR_FACT_MS
//     (800 ms) and a single train agrees with the kept reference (0.625..1.6 x, plausible step); also when the kept
//     reference is a ppr-2 half-speed reading (second pulse not seen): a second pulse seen for < 800 ms in total
//     returns the reading to half speed. At ppr 1 an ambiguous self-consistent train that contradicts the reference
//     the same way (an extra pulse near mid-period) is not taken as the new reference.
//     Limit at ppr 1 (a doubling contradicts whatever its age): a real rise of 1.8..2.2 x across a disturbance (a
//     signal gap, noise) gives such a train at the true speed; it is not believed until the reference expires
//     (RELOCK_MS after it was last set). The reading stays non-VALID meanwhile (E07 when qualified; qualification is
//     delayed); E06 uses the higher candidate, on a clean train the true speed. Likewise, while a pair is established
//     a measurement 1.6..2.5 x the kept reference is an occurrence also when it is a real rise. After a pair that
//     lasted PAIR_FACT_MS or longer the single train that follows reads as a lost every-2nd pulse of the pair value
//     (step check below): not VALID, E06 value 2 x, and every such evaluation renews the reference at 2 x. This lasts
//     as long as the train continues and each value is 0.8..1.25 x the one before (0.4..0.625 x the renewed
//     reference): at constant speed without end (P18ao); during a rise while the measured speed grows by less than
//     about 25 % per evaluation, so it depends on rate and speed. Measured on the grid of P18av (second pulse at 68 %
//     of the period, no pulse loss): +50k RPM/s from an idle of 22,500 RPM or more stays in it in every run (20,000
//     RPM: 38 of 48 runs; 15,000 RPM or less: none), +100k RPM/s from 35,000..40,000 RPM in 58 of 96, +150k RPM/s
//     from 40,000 RPM or less in none; while it lasts E06 trips at about half the limit (0.51..0.56 x; a wider
//     measurement gave 0.50..0.58 x, and with the second pulse at 80 % of the period and limit 152k the state did not
//     last at all). A value outside the band ends it; a measurement 1.6..2.5 x the kept reference is still an
//     occurrence, and other checks (up-step, acquisition during a fast rise) can delay VALID further: the first VALID
//     came at up to 8.3 x the idle speed (the kept reference) at +150k RPM/s. The E06 value follows the candidate
//     meanwhile: E06 at most 39 ms after the crossing at +50k RPM/s (90 ms at +150k; 95 ms in the wider measurement),
//     none missing. Random pulse loss in this state leaves evaluations without a candidate (E06 value 0) and can let
//     the reference expire; re-acquisition needs 8 loss-free periods: E06 several seconds late or absent. Measured
//     (P18ar: a 1 s pair at 0.15..0.30 x the limit, 1 / 3 s later +50k RPM/s to 1.1 x the limit, 768 runs per loss
//     level, window 6 s): 20 % loss - up to 3.7 s late, none missing (4.2 s in a wider measurement: pair at
//     0.12..0.35 x the limit, rise 0.5..3 s later); 30 % - up to 6.2 s, later than 2 s in 145, none within 6 s in 10;
//     40 % - none within 6 s in 238. Extra pulses at random phases that ended before the loss set in usually give the
//     latencies of pulse loss alone (at most 0.7 s at 40 % loss), but such noise can itself establish a pair, or
//     extend the step reference to about 2 x (a halving without a pair): in rare runs E06 is several seconds late or
//     absent (P18as, 40 % loss: later than 1 s in 8 of 1728 runs, worst 5.7 s, none within 6 s in 2; 30 % loss: worst
//     2.8 s; a wider measurement: 0.8..2.1 % of the runs at 40 % loss).
//   Acquisition: newest 8 intervals (<= 500 ms) all single periods within +-15 %. Tracking (window 6 periods, 100..400 ms):
//   >= 80 % of the window explained as 1..4 periods of its median, else of the last period; newest pulse <= 3
//   periods old. Re-lock within 2 s of the last VALID: >= 80 % explained as 1..4 periods of the last period, or of the
//   window median when that lies within the plausible-step envelope of the last VALID (>= 50 % singles of it).
//   Step reference = the last VALID, extended by ambiguous evaluations while the train continues (<= 2 s old; it counts
//   as set by VALID evaluations while each extension is 0.625..1.6 x the previous value): a value 0.4..0.625 x of
//   it (or of the kept reference while a pair is established) is AMBIG (a lost every-2nd pulse is never accepted as
//   half speed; E06 then uses 2 x), a
//   1.6..2.5 x rise faster than 20,000 RPM/s is AMBIG (extra pulse).
//   States: VALID, STALE (pulses stopped, held <= 300 ms, capped by 60e6/(age*ppr)), LOST_NOISY, NO_SIGNAL.
//   rpm() = VALID value / STALE hold / 0. Never a model, a ceiling or an older value.
// Trust: a VALID episode is trusted when acquired at <= 25,000 RPM, kept by tracking / re-lock while every step is
//   physically plausible (<= 150,000 RPM/s + 3 %). It becomes untrusted when it shows no decay (>= 95 % of the value
//   2 s before) with fuel AND drive off. Untrusted: shown (SIG=OK, RNOISE=UNTRUSTED, takeW08()), but no proof of
//   rotation (rotationProven()), no E07 qualification, W07 not suppressed. E06 counts every VALID.
// Protection (fuelOn only): E06 = over-speed on 2 consecutive evaluations, or fast path (armed at >= 85 % of the
//   limit: median of the newest 8 intervals - pair candidate: sums of neighbouring intervals - in 50 ms above the limit
//   on 3 consecutive 10 ms checks). Evaluated on the measured value; while AMBIG / not VALID on the HIGHER
//   self-consistent or pair candidate (2 x the value after a halving). Consequence: at ppr 1 an ambiguous 2-pulse
//   train trips E06 at about HALF the limit. ppr 2: the pair value of every pair candidate counts for E06 (a first
//   occurrence too: window path above the limit, fast path armed at >= 85 %, which under dense burst noise below half
//   the limit can rarely over-read), and a pair value above the limit within LOSS_MS of an earlier one trips E06 even
//   when the two are not consecutive evaluations; so a structured burst (one extra pulse per period) on an evenly
//   spaced train above half the limit can trip E06. E07: qualified (trusted VALID >= 30000 for 2 s) and LOST/NONE
//   > 1500 ms (at the first LOST_NOISY / NO_SIGNAL evaluation more than 1.5 s after the first one of an uninterrupted
//   run of them; a VALID or STALE evaluation ends the run); or qualified, last VALID >= 85 % of the limit and not
//   VALID on 2 consecutive evaluations while edges continue. Trips latch until clearTrips() or reset().
//   A non-VALID evaluation while edges continue keeps the E06 window count and the qualification run (<= 500 ms).
//   Limit: the E06 value is 0 (below) in a non-VALID evaluation that is stormed (no candidate is considered), or that
//   has no measurement, no self-consistent train with a value <= PLAUSIBLE_MAX_RPM (self-consistent: the newest 8
//   intervals of the train are single periods within +-15 % and its newest pulse is at most 3 periods old) and no
//   pair candidate (none is formed for CHATTER), or that is the first occurrence of a pair contradicting a reference
//   set by VALID evaluations: at ppr 1 always; at ppr 2 the pair value of such an occurrence counts when it is
//   >= 85 % of the limit (above), below that the value is 0 as well when no single train is self-consistent (a pair
//   value below 85 % of the limit is not an over-speed). Neither E06 path can then trip, however fast the shaft turns.
//   Continuing noise does this: at ppr 1 one extra pulse at a random phase in about a third or more of the periods
//   (P18al: from 0.20 / 0.25 x the limit, +50k RPM/s to 1.1 x, not qualified at the start, 32 runs per share: 20 % of
//   the periods - E06 up to 1.3 s late; 30 % - none within 2 s in 21 runs; 50 % - none in 32; 100 % - none in 20, a
//   false E06 before the crossing in 5); three extra pulses per period, wider than the floor, likewise (P18au: no E06
//   in 15..16 of 16 runs per limit 60k..140k and rate). Over-speed protection is then E07, which needs a qualified
//   engine: every qualified run was cut by E07 or E06, at most 1.9 s after the true speed crossed the limit (latest
//   1874 ms in the widest measurement). By grid: noise present before the rise, limits 80k / 100k, +50k / +150k RPM/s
//   (P18am): at most 1.5 s (1476 ms); the same with limit 60k and +100k..+200k RPM/s (P18aw): up to 1774 ms, later
//   than 1.5 s in 32 / 39 / 62 of 576 runs at 100k / 150k / 200k RPM/s; noise starting during the rise (P18ap): up to
//   1862 ms, later than 1.5 s in 3 / 29 / 89 of 480 runs at 50k / 100k / 150k RPM/s. P18aq checks <= 2.0 s on these
//   three grids. The latest cuts come when the last VALID value lags the true speed and stays below 85 % of the limit
//   (no fast E07), the STALE evaluations after it do not count for the 1.5 s run and a sporadic VALID evaluation
//   restarts it. Not qualified, only W07 (fuel on without a trusted VALID, every 5 s); when the noise starts with the
//   acceleration the first non-VALID evaluation comes only 0.7..1.5 s (W07 0.8..1.6 s) before the crossing at +50k
//   RPM/s, 2.0..3.9 s at +20k RPM/s (P18at: extra pulses 8 % of the period wide; with 100 us pulses in 30 % of the
//   periods as little as 0.5 s at +50k RPM/s and 1.8 s at +20k RPM/s were measured).
// ppr: ppr 1 errs on over-read (two pulses per revolution read 2x -> false E06 = fail-safe), ppr 2 errs on
//   under-read (an evenly spaced single train can be half the true speed; the pair value is then the true speed, which
//   is why at ppr 2 it counts for E06 from its first occurrence; for the same reason a doubling there is judged as a
//   possible step: a random-phase noise lead-in at about 0.20..0.25 x the limit, typical idle, can lock the reading and
//   end in E07). Choose ppr 2 only when a scope shows two near-equal pulses per revolution at several speeds.
// Storm guard: > 60,000 edges/s within an evaluation window -> RPMV2_IRQ_DISABLE() until the next window, LOST_NOISY.
// Config: configure(ppr 1|2, minPulseUs 20..250, maxRpm 5000..250000, risingEdge). minPulseUs is clamped to
//   0.30*60e6/(maxRpm*1.15*ppr). A ppr/edge change resets the measurement; the rest does not.
// Concurrency: onEdge() touches only ISR members (not volatile). The loop reads/writes them only between
//   RPMV2_ENTER_CRITICAL()/RPMV2_EXIT_CRITICAL(); the ISR must hold the same lock and the hooks must be compiler
//   barriers (portENTER_CRITICAL[_ISR] are). Define the hooks before including this file; default: nothing.
// Time: every difference is unsigned 32-bit (micros wrap 71.6 min, millis wrap 49.7 days are harmless).
#ifndef RPMV2_H
#define RPMV2_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#ifndef RPMV2_ENTER_CRITICAL
#define RPMV2_ENTER_CRITICAL()
#endif
#ifndef RPMV2_EXIT_CRITICAL
#define RPMV2_EXIT_CRITICAL()
#endif
#ifndef RPMV2_IRQ_DISABLE
#define RPMV2_IRQ_DISABLE()
#endif
#ifndef RPMV2_IRQ_ENABLE
#define RPMV2_IRQ_ENABLE()
#endif
#ifndef RPMV2_COST                                     // host tests: counts loop work of update() (bounded-cost check)
#define RPMV2_COST(n) ((void)0)
#endif

class RpmV2 {
public:
  enum State : uint8_t { NO_SIGNAL = 0, LOST_NOISY = 1, STALE = 2, VALID = 3 };
  // Relation of the two pulse trains at the last evaluation (diagnostic, shapeName()).
  enum Shape : uint8_t { SH_NONE = 0, SH_SAME, SH_SPORADIC, SH_CHATTER, SH_DUTY, SH_AMBIG, SH_STEP, SH_STORM, SH_PAIR };

  static constexpr uint32_t RING = 256;           // run records (power of two)
  static constexpr uint32_t TN = 64;              // pulse-train buffers (power of two, > NMAX)
  static constexpr uint32_t NMAX = 48, ACQ_N = 8, NCLS = 24;
  static constexpr uint32_t EVAL_MS = 100, FAST_MS = 10, STALE_HOLD_MS = 300, HOLD_MS = 500;
  static constexpr uint32_t QUAL_RPM = 30000, QUAL_MS = 2000, LOSS_MS = 1500, W07_FUEL_MS = 3000, W07_GAP_MS = 5000;
  static constexpr uint32_t W08_GAP_FUEL_MS = 5000, W08_GAP_REST_MS = 30000, RELOCK_MS = 2000, REST_MS = 2000;
  static constexpr uint32_t STORM_EDGES_PS = 60000, PAIR_HOLD_MS = 700, PAIR_FACT_MS = 800, PAIR_AGE_MS = 250;
  static constexpr float PLAUSIBLE_MAX_RPM = 400000.0f;  // 1.6 x highest legal limit: faster trains are not a shaft
  static constexpr float TRUST_MAX_RPM = 25000.0f;       // trusted only if acquired at or below this
  static constexpr float DRPM_MAX = 150000.0f;           // plausible |dRPM/dt| (RPM/s)
  static constexpr float STEP2X_RPM_PS = 20000.0f;       // a 1.6..2.5 x rise faster than this is an extra pulse

  RpmV2() { initConfig(); initIsr(); mHead_ = 0; validFrom_ = 0; initLoop(0, 0, 0, 0); }

  // ---------------- configuration (main loop) ----------------
  void configure(uint8_t ppr, uint32_t minPulseUs, float maxRpm, bool risingEdge) {
    const uint8_t p = (ppr == 2) ? 2 : 1;
    float lim = maxRpm;
    if (lim != lim) lim = 160000.0f;                 // NaN -> default
    else if (lim < 5000.0f) lim = 5000.0f;
    else if (lim > 250000.0f) lim = 250000.0f;
    const uint32_t req = minPulseUs < 20 ? 20 : (minPulseUs > 250 ? 250 : minPulseUs);
    const uint32_t cap = (uint32_t)(18000000.0 / (1.15 * (double)lim * (double)p));  // 30 % of the period at 1.15 x limit
    const bool structural = (p != ppr_) || (risingEdge != rising_);
    ppr_ = p; maxRpm_ = lim; reqMinUs_ = req; rising_ = risingEdge;
    minUs_ = (req <= cap) ? req : cap;
    clamped_ = req > cap;
    if (structural) { reset(); return; }
    if (relUs_ < minUs_) relUs_ = minUs_;
    RPMV2_ENTER_CRITICAL();
    isrFloorUs_ = minUs_;
    RPMV2_EXIT_CRITICAL();
  }

  // Power-up state of the measurement, trips, qualification and statistics (configuration kept).
  void reset() {
    RPMV2_ENTER_CRITICAL();
    isrHave_ = false; isrLevel_ = false; isrPrevAct_ = true;
    isrActiveHigh_ = rising_; isrFloorUs_ = minUs_;
    const uint32_t h = isrHead_, e = isrEdges_, s = isrShort_, p = isrPulses_;
    RPMV2_EXIT_CRITICAL();
    if (irqOff_) { RPMV2_IRQ_ENABLE(); }
    mHead_ = h; validFrom_ = h;
    initLoop(h, e, s, p);
  }

  // Statistics only (edge/pulse/short-run counts since now). Never touches validity, trips or the records.
  void resetStats() {
    RPMV2_ENTER_CRITICAL();
    const uint32_t e = isrEdges_, s = isrShort_, p = isrPulses_;
    RPMV2_EXIT_CRITICAL();
    baseEdges_ = e; basePulses_ = p; baseShort_ = s; stormBase_ = stormCount_;
    snapEdges_ = e; snapPulses_ = p; snapShort_ = s;
  }

  // ---------------- ISR entry ----------------
  // levelHigh = pin level read inside the ISR, tUs = 32-bit microseconds at that moment.
  IRAM_ATTR void onEdge(bool levelHigh, uint32_t tUs) {
    const bool act = (levelHigh == isrActiveHigh_);
    if (!isrHave_) { isrHave_ = true; isrLastUs_ = tUs; isrLevel_ = act; isrEdges_ = isrEdges_ + 1u; return; }
    const uint32_t start = isrLastUs_;
    const bool runAct = isrLevel_;                     // level of the run that just ended
    const uint32_t len = tUs - start;
    if (len >= isrFloorUs_) {                          // qualified run -> record
      const bool pulse = runAct && !isrPrevAct_;       // active run after an inactive one = pulse (configured floor)
      const uint32_t i = isrHead_ & (RING - 1u);
      isrTs_[i] = start;
      isrRun_[i] = (uint16_t)((len < RUN_LEN ? len : RUN_LEN) | (runAct ? RUN_ACT : 0u) | (pulse ? RUN_PULSE : 0u));
      isrHead_ = isrHead_ + 1u;
      if (pulse) isrPulses_ = isrPulses_ + 1u;
      isrPrevAct_ = runAct;
    } else {
      isrShort_ = isrShort_ + 1u;
    }
    if (act == runAct) {                               // two edges coalesced: opposite glitch shorter than the latency
      isrShort_ = isrShort_ + 1u;
      isrEdges_ = isrEdges_ + 2u;
    } else {
      isrEdges_ = isrEdges_ + 1u;
    }
    isrLastUs_ = tUs; isrLevel_ = act;
  }

  // ---------------- main loop ----------------
  // fuelOn: fuel evaluators active (firmware: fuelOn() && !escCalActive). driveOn: the starter drives the shaft.
  void update(uint32_t nowMs, uint32_t nowUs, bool fuelOn, bool driveOn = false) {
    takeSnapshot(nowMs);
    if (!started_) {                                   // rates start now (edges seen before the loop ran are not a rate)
      started_ = true; lastEvalMs_ = nowMs; lastFastMs_ = nowMs; lastEvalUs_ = nowUs; lastHeadMs_ = nowMs;
      lastEdges_ = snapEdges_; lastPulses_ = snapPulses_; lastShort_ = snapShort_;
    }
    stormGuard(nowUs);
    if (fuelOn && !fuelPrev_) { fuelSinceMs_ = nowMs; fuel3s_ = false; }
    if (!fuelOn) { qualified_ = false; qualRun_ = false; lostRun_ = false; lostFast_ = 0; osWin_ = 0; osFast_ = 0; osPair_ = false; fuel3s_ = false; }
    fuelPrev_ = fuelOn;
    if (fuelOn && !fuel3s_ && (uint32_t)(nowMs - fuelSinceMs_) > W07_FUEL_MS) fuel3s_ = true;
    const bool doFast = (uint32_t)(nowMs - lastFastMs_) >= FAST_MS;
    const bool doEval = (uint32_t)(nowMs - lastEvalMs_) >= EVAL_MS;
    if (doFast) {                                      // trains are rebuilt only while the fast path is armed
      lastFastMs_ = nowMs;
      if (fuelOn && fastArmed_) buildTrains(nowUs, 0u, false);
      fastPath(nowUs, fuelOn);
    }
    if (doEval) { lastEvalMs_ = nowMs; evaluate(nowMs, nowUs, fuelOn, driveOn); }
  }

  // ---------------- results ----------------
  State state() const { return state_; }
  const char* sigName() const {                      // telemetry SIG=
    return state_ == VALID ? "OK" : state_ == STALE ? "STALE" : state_ == LOST_NOISY ? "LOST" : "NONE";
  }
  const char* noiseName() const {                    // telemetry RNOISE=
    if (ambig_) return "AMBIG";
    if (state_ == NO_SIGNAL) return "NO_SIGNAL";
    if (state_ == LOST_NOISY) return "NOISY";
    if (state_ == VALID && !trusted_) return "UNTRUSTED";
    return (state_ == VALID && shape_ == SH_SAME && quality_ >= 95 && shortPs_ <= pulsesPs_) ? "CLEAN" : "WARN";
  }
  const char* shapeName() const {
    static const char* const n[] = {"NONE", "SAME", "SPORADIC", "CHATTER", "DUTY", "AMBIG", "STEP", "STORM", "PAIR"};
    return shape_ <= SH_PAIR ? n[shape_] : "?";
  }
  Shape shape() const { return (Shape)shape_; }
  bool ambiguous() const { return ambig_; }          // pulse train ambiguous (state LOST_NOISY, RNOISE=AMBIG)
  bool trusted() const { return state_ == VALID && trusted_; }
  bool rotationProven() const { return state_ == VALID && trusted_ && rpm_ > 1000.0f; }   // A5 rotation evidence
  float rpm() const { return rpm_; }                 // validated RPM (STALE: held value), 0 for LOST/NONE
  float rpmSmoothed() const { return frpm_; }        // EMA 0.5 per 100 ms of validated values, 0 for LOST/NONE
  float rpmRaw() const { return rawRpm_; }           // raw edge rate as RPM (edges/s * 30 / ppr), unvalidated
  float rpmCfgFloor() const { return candA_; }       // configured-floor train value (0 = not self-consistent)
  float rpmRelFloor() const { return candB_; }       // relative-floor train value (0 = not self-consistent)
  float e06Rpm() const { return e06v_; }             // value the E06 window path used at the last evaluation (0: none)
  uint8_t quality() const { return quality_; }       // % of window intervals explained as 1..4 periods
  uint32_t edgesPerSec() const { return edgesPs_; }
  uint32_t pulsesPerSec() const { return pulsesPs_; }
  uint32_t shortRunsPerSec() const { return shortPs_; }
  uint32_t edgeCount() const { return snapEdges_ - baseEdges_; }     // since resetStats()
  uint32_t pulseCount() const { return snapPulses_ - basePulses_; }
  uint32_t shortRunCount() const { return snapShort_ - baseShort_; }
  uint32_t stormCount() const { return stormCount_ - stormBase_; }  // windows masked by the storm guard
  bool irqMasked() const { return irqOff_; }
  uint32_t medianPeriodUs() const { return medianUs_; }
  uint32_t floorUs() const { return relUs_; }        // relative floor of train (b) in use now
  uint32_t minPulseUs() const { return minUs_; }     // configured floor after the clamp rule (ISR, train (a))
  uint32_t requestedMinPulseUs() const { return reqMinUs_; }
  bool minPulseClamped() const { return clamped_; }
  uint8_t ppr() const { return ppr_; }
  float maxRpm() const { return maxRpm_; }
  bool risingEdge() const { return rising_; }
  float fastRpm() const { return rpmFast_; }         // last fast-path value (0 when not armed)
  bool overspeedTrip() const { return overspeed_; }  // E06
  float tripRpm() const { return tripRpm_; }
  bool engineQualified() const { return qualified_; }
  bool rpmLostTrip() const { return lossTrip_; }     // E07
  float lastValidRpm() const { return lastValid_; }
  bool w07Active() const { return w07Cond_; }        // W07 condition at the last evaluation
  bool takeW07() { const bool r = w07Pending_; w07Pending_ = false; return r; }
  bool takeW08() { const bool r = w08Pending_; w08Pending_ = false; return r; }   // EV:W08|RPM_UNTRUSTED|RPM=w08Rpm()
  float w08Rpm() const { return w08Rpm_; }
  void clearTrips() {
    overspeed_ = false; lossTrip_ = false; tripRpm_ = 0.0f; osWin_ = 0; osFast_ = 0; osPair_ = false; lostRun_ = false; lostFast_ = 0;
  }

private:
  static constexpr uint16_t RUN_ACT = 0x8000u, RUN_PULSE = 0x4000u, RUN_LEN = 0x3FFFu;  // record: level|pulse|length
  struct Fit { uint32_t good, singles, sumK; uint64_t sumD; };
  struct Est { bool ok; float v; uint32_t per; };

  // ISR-shared (written by the ISR unless noted). Not volatile: the loop touches them only inside the critical-section
  // hooks, which must also be compiler barriers (portENTER_CRITICAL is), and the ISR holds the same lock.
  uint32_t isrTs_[RING];
  uint16_t isrRun_[RING];
  uint32_t isrHead_, isrEdges_, isrShort_, isrPulses_, isrLastUs_;
  bool isrHave_, isrLevel_, isrPrevAct_;
  uint32_t isrFloorUs_;                              // written by the loop (inside the critical section)
  bool isrActiveHigh_;                               // written by the loop (inside the critical section)

  // configuration
  uint8_t ppr_; bool rising_, clamped_; float maxRpm_; uint32_t reqMinUs_, minUs_;

  // loop side: record mirror and pulse trains
  uint32_t mTs_[RING]; uint16_t mRun_[RING]; uint32_t mHead_, validFrom_;
  uint32_t aTs_[TN], bTs_[TN], bFall_[TN], aCnt_, bCnt_, relUs_;
  uint16_t aW_[TN], aGap_[TN];
  // loop side: state
  uint32_t snapEdges_, snapShort_, snapPulses_, lastHead_, lastHeadMs_;
  uint32_t lastEdges_, lastPulses_, lastShort_, baseEdges_, basePulses_, baseShort_, stormCount_, stormBase_;
  uint32_t lastEvalMs_, lastFastMs_, lastEvalUs_, staleSinceMs_, fuelSinceMs_, qualSinceMs_, qualLastMs_, lostSinceMs_;
  uint32_t w07LastMs_, w08LastMs_, lastValidMs_, osWinMs_, restRefMs_, refMs_;
  float refV_, keptV_; bool refOn_, chain_, refValid_, osPair_; uint8_t pairHyp_; uint32_t pairOccMs_, pairSinceMs_, keptMs_, osPairMs_;
  uint32_t edgesPs_, pulsesPs_, shortPs_, medianUs_, period_, edgesAtValid_;
  float rpm_, frpm_, rawRpm_, rpmFast_, lastValid_, tripRpm_, candA_, candB_, e06v_, fastMul_, restRef_, w08Rpm_;
  State state_; uint8_t shape_, quality_, osWin_, osFast_, lostFast_;
  bool fastArmed_, fastOnA_, fastPair_, haveAnchor_, trusted_, ambig_, restArmed_, irqOff_, stormed_;
  bool started_, fuelPrev_, fuel3s_, qualified_, qualRun_, lostRun_, overspeed_, lossTrip_;
  bool w07Cond_, w07Pending_, w07Block_, w08Pending_, w08Have_;

  void initConfig() { ppr_ = 1; rising_ = true; maxRpm_ = 160000.0f; reqMinUs_ = 40; minUs_ = 40; clamped_ = false; }
  void initIsr() {
    for (uint32_t i = 0; i < RING; i++) { isrTs_[i] = 0; isrRun_[i] = 0; }
    isrHead_ = 0; isrEdges_ = 0; isrShort_ = 0; isrPulses_ = 0; isrLastUs_ = 0;
    isrHave_ = false; isrLevel_ = false; isrPrevAct_ = true;
    isrFloorUs_ = minUs_; isrActiveHigh_ = rising_;
  }
  void initLoop(uint32_t h, uint32_t e, uint32_t s, uint32_t p) {
    memset(mTs_, 0, sizeof(mTs_)); memset(mRun_, 0, sizeof(mRun_));
    memset(aTs_, 0, sizeof(aTs_)); memset(bTs_, 0, sizeof(bTs_)); memset(bFall_, 0, sizeof(bFall_));
    memset(aW_, 0, sizeof(aW_)); memset(aGap_, 0, sizeof(aGap_));
    aCnt_ = bCnt_ = 0; relUs_ = minUs_;
    snapEdges_ = e; snapShort_ = s; snapPulses_ = p; lastHead_ = h; lastHeadMs_ = 0;
    lastEdges_ = e; lastPulses_ = p; lastShort_ = s; baseEdges_ = e; basePulses_ = p; baseShort_ = s;
    stormCount_ = stormBase_ = 0;
    lastEvalMs_ = lastFastMs_ = lastEvalUs_ = staleSinceMs_ = fuelSinceMs_ = qualSinceMs_ = qualLastMs_ = lostSinceMs_ = 0;
    w07LastMs_ = w08LastMs_ = lastValidMs_ = osWinMs_ = restRefMs_ = refMs_ = 0;
    refV_ = keptV_ = 0.0f; refOn_ = chain_ = refValid_ = osPair_ = false; pairHyp_ = 0; pairOccMs_ = pairSinceMs_ = keptMs_ = osPairMs_ = 0;
    edgesPs_ = pulsesPs_ = shortPs_ = medianUs_ = period_ = edgesAtValid_ = 0;
    rpm_ = frpm_ = rawRpm_ = rpmFast_ = lastValid_ = tripRpm_ = candA_ = candB_ = e06v_ = restRef_ = w08Rpm_ = 0.0f;
    fastMul_ = 1.0f;
    state_ = NO_SIGNAL; shape_ = SH_NONE; quality_ = 0; osWin_ = 0; osFast_ = 0; lostFast_ = 0;
    fastArmed_ = fastOnA_ = fastPair_ = haveAnchor_ = trusted_ = ambig_ = restArmed_ = irqOff_ = stormed_ = false;
    started_ = fuelPrev_ = fuel3s_ = qualified_ = qualRun_ = lostRun_ = overspeed_ = lossTrip_ = false;
    w07Cond_ = w07Pending_ = w07Block_ = w08Pending_ = w08Have_ = false;
  }

  static uint32_t ageUs(uint32_t nowUs, uint32_t t) {       // records stamped after nowUs was read count as age 0
    const uint32_t a = nowUs - t;
    return (a & 0x80000000u) ? 0u : a;
  }
  static bool notBefore(uint32_t t, uint32_t ref) { return (int32_t)(t - ref) >= 0; }   // wrap-safe t >= ref
  static uint32_t perSec(uint32_t n, uint32_t dtUs) {      // saturating
    const uint64_t r = ((uint64_t)n * 1000000u) / (dtUs ? dtUs : 1u);
    return r > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)r;
  }
  static float toRpm(uint64_t sumK, uint64_t sumD, uint8_t ppr) {
    return (float)(60000000.0 * (double)sumK / ((double)sumD * (double)ppr));
  }
  // |v - ref| reachable at rate (RPM/s) within dtMs (at least 100 ms), plus 3 % measurement margin.
  static bool plausibleStep(float v, float ref, uint32_t dtMs, float rate = DRPM_MAX) {
    const float dtS = (float)(dtMs > 100u ? dtMs : 100u) * 0.001f;
    const float dv = v > ref ? v - ref : ref - v;
    return dv <= rate * dtS + 0.03f * ref;
  }

  // Copies the records added since the last call (the only place the loop reads ISR records). Bounded: <= RING.
  void takeSnapshot(uint32_t nowMs) {
    uint32_t h, e, s, p;
    RPMV2_ENTER_CRITICAL();
    h = isrHead_; e = isrEdges_; s = isrShort_; p = isrPulses_;
    uint32_t n = h - mHead_;
    if (n > RING) n = RING;
    RPMV2_COST(n);
    for (uint32_t i = h - n; i != h; i++) { mTs_[i & (RING - 1u)] = isrTs_[i & (RING - 1u)]; mRun_[i & (RING - 1u)] = isrRun_[i & (RING - 1u)]; }
    RPMV2_EXIT_CRITICAL();
    mHead_ = h; snapEdges_ = e; snapShort_ = s; snapPulses_ = p;
    if (h != lastHead_) { lastHead_ = h; lastHeadMs_ = nowMs; }
    else if ((uint32_t)(nowMs - lastHeadMs_) > 2000u) validFrom_ = h;   // old records never reused
  }

  // More than STORM_EDGES_PS edges/s since the window start: mask the interrupt for the rest of the window.
  void stormGuard(uint32_t nowUs) {
    if (irqOff_) return;
    const uint32_t el = nowUs - lastEvalUs_;
    if ((uint64_t)(snapEdges_ - lastEdges_) * 1000000u > (uint64_t)STORM_EDGES_PS * (el > 2000u ? el : 2000u)) {
      RPMV2_IRQ_DISABLE();
      irqOff_ = true; stormed_ = true; stormCount_++;
    }
  }

  // Trains (a) and (b) from the records of the last second (chronological ring buffers of TN stamps).
  // newFloor: recompute the relative floor (evaluation); otherwise keep it (fast path).
  void buildTrains(uint32_t nowUs, uint32_t spanUs, bool newFloor) {
    const uint32_t h = mHead_;
    uint32_t avail = h - validFrom_;
    if (avail > RING) avail = RING;
    uint32_t lo = h;
    while (lo != h - avail && ageUs(nowUs, mTs_[(lo - 1u) & (RING - 1u)]) <= 1000000u) lo--;
    RPMV2_COST(3u * (h - lo));
    uint32_t act[32], ina[32], nAct = 0, nIna = 0;
    uint16_t prevLen = (lo != h - avail) ? (uint16_t)(mRun_[(lo - 1u) & (RING - 1u)] & RUN_LEN) : RUN_LEN;
    aCnt_ = 0;
    for (uint32_t i = lo; i != h; i++) {
      const uint16_t r = mRun_[i & (RING - 1u)];
      const uint32_t t = mTs_[i & (RING - 1u)];
      if (r & RUN_PULSE) {                          // pulse of train (a): start, own width, preceding gap
        const uint32_t q = aCnt_ & (TN - 1u);
        aTs_[q] = t; aW_[q] = (uint16_t)(r & RUN_LEN); aGap_[q] = prevLen; aCnt_++;
      }
      prevLen = (uint16_t)(r & RUN_LEN);
      if (newFloor && ageUs(nowUs, t) <= spanUs) {
        if (r & RUN_ACT) act[nAct++ & 31u] = r & RUN_LEN; else ina[nIna++ & 31u] = r & RUN_LEN;
      }
    }
    if (newFloor) {
      // Relative floor: 1/5 of the 80th-percentile a-interval (the period, even with up to 3 extra pulses per period),
      // capped at half the typical (75th percentile) active and inactive run; runs shorter than half that floor
      // (chatter, noise) do not count for the caps.
      uint32_t d[NMAX];
      const uint32_t n = collect(aTs_, aCnt_, nowUs, spanUs, NMAX, d);
      uint32_t f = minUs_;
      if (n >= 3u) {
        sortIns(d, n);
        uint32_t rel = d[(4u * n) / 5u] / 5u;
        const uint32_t minLen = rel / 2u;
        rel = capRuns(act, nAct < 32u ? nAct : 32u, minLen, rel);
        rel = capRuns(ina, nIna < 32u ? nIna : 32u, minLen, rel);
        if (rel > f) f = rel;
        if (f > RUN_LEN - 1u) f = RUN_LEN - 1u;
      }
      relUs_ = f;
    }
    bCnt_ = 0;
    bool prevAct = true, fallOpen = false;
    for (uint32_t i = lo; i != h; i++) {
      const uint16_t r = mRun_[i & (RING - 1u)];
      if ((uint32_t)(r & RUN_LEN) < relUs_) continue;
      const bool a = (r & RUN_ACT) != 0;
      const uint32_t t = mTs_[i & (RING - 1u)];
      if (a && !prevAct) { bTs_[bCnt_ & (TN - 1u)] = t; bFall_[bCnt_ & (TN - 1u)] = t; bCnt_++; fallOpen = true; }
      else if (!a && prevAct && fallOpen) { bFall_[(bCnt_ - 1u) & (TN - 1u)] = t; fallOpen = false; }
      prevAct = a;
    }
  }

  static uint32_t at(const uint32_t* buf, uint32_t cnt, uint32_t k) { return buf[(cnt - 1u - k) & (TN - 1u)]; }  // k-th newest
  static uint32_t availOf(uint32_t cnt) { return cnt < TN ? cnt : TN; }

  // Up to nmax intervals (newest first) whose END lies within spanUs before nowUs.
  static uint32_t collect(const uint32_t* buf, uint32_t cnt, uint32_t nowUs, uint32_t spanUs, uint32_t nmax, uint32_t* d) {
    const uint32_t av = availOf(cnt);
    uint32_t n = 0;
    for (uint32_t j = 0; j + 1u < av && n < nmax; j++) {
      const uint32_t t = at(buf, cnt, j);
      if (ageUs(nowUs, t) > spanUs) break;
      d[n++] = t - at(buf, cnt, j + 1u);
    }
    RPMV2_COST(n);
    return n;
  }
  static uint32_t sinceLastOf(const uint32_t* buf, uint32_t cnt, uint32_t nowUs) {
    return cnt ? ageUs(nowUs, at(buf, cnt, 0)) : 0xFFFFFFFFu;
  }
  static void sortIns(uint32_t* b, uint32_t n) {
    for (uint32_t i = 1; i < n; i++) { const uint32_t v = b[i]; uint32_t j = i; while (j > 0 && b[j - 1u] > v) { b[j] = b[j - 1u]; j--; RPMV2_COST(1); } b[j] = v; }
    RPMV2_COST(n);
  }
  static uint32_t median(const uint32_t* d, uint32_t n) {
    uint32_t b[NMAX];
    if (n > NMAX) n = NMAX;
    for (uint32_t i = 0; i < n; i++) b[i] = d[i];
    sortIns(b, n);
    return n ? b[n / 2u] : 0u;
  }
  // min(rel, half the 75th percentile of the runs >= minLen); rel when there is no such run. Reorders v.
  static uint32_t capRuns(uint32_t* v, uint32_t n, uint32_t minLen, uint32_t rel) {
    uint32_t k = 0;
    RPMV2_COST(n);
    for (uint32_t i = 0; i < n; i++) if (v[i] >= minLen) v[k++] = v[i];
    if (k == 0u) return rel;
    sortIns(v, k);
    const uint32_t c = v[(3u * k) / 4u] / 2u;
    return c < rel ? c : rel;
  }
  // interval explained if |d - k*m| <= 15 % of m for k = 1..4
  static Fit explain(const uint32_t* d, uint32_t n, uint32_t m) {
    Fit f = {0, 0, 0, 0};
    if (m == 0) return f;
    RPMV2_COST(n);
    for (uint32_t i = 0; i < n; i++) {
      const uint64_t di = d[i];
      const uint64_t k = (di + m / 2u) / m;
      if (k < 1u || k > 4u) continue;
      const uint64_t km = k * m;
      const uint64_t err = di > km ? di - km : km - di;
      if (err * 100u > 15u * (uint64_t)m) continue;
      f.good++; f.sumK += (uint32_t)k; f.sumD += di;
      if (k == 1u) f.singles++;
    }
    return f;
  }

  // Strict acquisition rule: newest 8 intervals all single periods within +-15 % of their median, fresh. Window 500 ms:
  // 8 periods at 1150 RPM (ppr 1) plus the record delay of a 90 % duty pulse (a pulse is recorded when it ends).
  Est fitAcq(const uint32_t* buf, uint32_t cnt, uint32_t nowUs) const {
    Est e = {false, 0.0f, 0};
    uint32_t d[ACQ_N];
    if (collect(buf, cnt, nowUs, 500000u, ACQ_N, d) < ACQ_N) return e;
    const uint32_t m = median(d, ACQ_N);
    const Fit f = explain(d, ACQ_N, m);
    if (f.singles == ACQ_N && f.sumD > 0u && (uint64_t)sinceLastOf(buf, cnt, nowUs) <= 3ull * m) {
      e.ok = true; e.v = toRpm(ACQ_N, f.sumD, ppr_); e.per = m;
    }
    return e;
  }
  // Tracking rule: >= 80 % of the window explained as 1..4 periods of its median, fresh.
  Est fitTrack(const uint32_t* d, uint32_t n, uint32_t sinceLast) const {
    Est e = {false, 0.0f, 0};
    if (n < 3u) return e;
    const uint32_t m = median(d, n);
    const Fit f = explain(d, n, m);
    if (f.good >= 3u && f.good * 100u >= 80u * n && f.sumD > 0u && (uint64_t)sinceLast <= 3ull * m) {
      e.ok = true; e.v = toRpm(f.sumK, f.sumD, ppr_); e.per = m;
    }
    return e;
  }
  // Anchored rule (tracking fallback / re-lock): >= 80 % explained as 1..4 x the last period, >= 50 % singles, fresh.
  Est fitAnchor(const uint32_t* d, uint32_t n, uint32_t sinceLast, uint32_t per) const {
    Est e = {false, 0.0f, 0};
    if (n < 4u || per == 0u) return e;
    const Fit f = explain(d, n, per);
    if (f.good * 100u >= 80u * n && f.singles * 2u >= n && f.sumK > 0u && (uint64_t)sinceLast <= 3ull * per) {
      e.ok = true; e.v = toRpm(f.sumK, f.sumD, ppr_); e.per = (uint32_t)(f.sumD / f.sumK);
    }
    return e;
  }

  // Re-lock on the window median (speed changed while pulses were lost): tracking rule with >= 50 % singles of the median,
  // and the median speed within the plausible-step envelope of the last VALID.
  Est fitRelock(const uint32_t* d, uint32_t n, uint32_t sinceLast, uint32_t nowMs) const {
    Est e = {false, 0.0f, 0};
    if (n < 4u) return e;
    const uint32_t m = median(d, n);
    const Fit f = explain(d, n, m);
    if (m == 0u || f.good * 100u < 80u * n || f.singles * 2u < n || f.sumK == 0u || (uint64_t)sinceLast > 3ull * m) return e;
    if (!plausibleStep((float)(60000000.0 / ((double)m * (double)ppr_)), lastValid_, nowMs - lastValidMs_)) return e;
    e.ok = true; e.v = toRpm(f.sumK, f.sumD, ppr_); e.per = m;
    return e;
  }

  // Pair rule (measurement not VALID): the newest 9 intervals alternate (even / odd medians differ >= 15 %) and the 8
  // sums of neighbouring intervals lie within +-15 % of their median, fresh: two pulses per period at unequal spacing.
  // Value: two pulses per pair sum (the true speed at ppr 2, 2 x at ppr 1).
  Est fitPair(const uint32_t* buf, uint32_t cnt, uint32_t nowUs) const {
    Est e = {false, 0.0f, 0};
    uint32_t d[ACQ_N + 1u], s[ACQ_N], ev[ACQ_N / 2u + 1u], od[ACQ_N / 2u], ne = 0, no = 0;
    if (collect(buf, cnt, nowUs, 500000u, ACQ_N + 1u, d) < ACQ_N + 1u) return e;
    uint64_t sum = 0;
    for (uint32_t i = 0; i < ACQ_N; i++) { s[i] = d[i] + d[i + 1u]; sum += s[i]; }
    const uint32_t m = median(s, ACQ_N);
    if (m == 0u) return e;
    for (uint32_t i = 0; i < ACQ_N; i++) {
      const uint64_t err = s[i] > m ? s[i] - m : m - s[i];
      if (err * 100u > 15u * (uint64_t)m) return e;
    }
    for (uint32_t i = 0; i <= ACQ_N; i++) { if (i & 1u) od[no++] = d[i]; else ev[ne++] = d[i]; }
    sortIns(ev, ne); sortIns(od, no);
    const uint64_t a = ev[ne / 2u], b = od[no / 2u];
    if (a * 100u < b * 115u && b * 100u < a * 115u) return e;                 // not alternating
    if (2ull * sinceLastOf(buf, cnt, nowUs) > 3ull * m) return e;              // fresh: <= 3 mean intervals
    e.ok = true; e.v = toRpm(2u * ACQ_N, sum, ppr_); e.per = m / 2u;
    return e;
  }

  // ppr 1: pulse widths of train (a) alternate (even / odd medians differ >= 1.3 x) -> two different pulses per turn.
  bool widthsAlternate(uint32_t nowUs, uint32_t spanUs) const {
    uint32_t ev[NMAX / 2u], od[NMAX / 2u], ne = 0, no = 0;
    const uint32_t av = availOf(aCnt_);
    for (uint32_t j = 0; j < av && ne + no < NMAX; j++) {
      const uint32_t k = (aCnt_ - 1u - j) & (TN - 1u);
      if (ageUs(nowUs, aTs_[k]) > spanUs) break;
      if (j & 1u) od[no++] = aW_[k]; else ev[ne++] = aW_[k];
      RPMV2_COST(1);
    }
    if (ne < 4u || no < 4u) return false;
    sortIns(ev, ne); sortIns(od, no);
    const uint64_t a = ev[ne / 2u], b = od[no / 2u];
    return a * 10u >= b * 13u || b * 10u >= a * 13u;
  }

  // Relation between train (a) and train (b) over the newest b-intervals (see header comment).
  uint8_t classify(uint32_t nowUs, uint32_t spanUs) const {
    const uint32_t aAv = availOf(aCnt_), bAv = availOf(bCnt_);
    uint32_t dA[NMAX], dB[NMAX];
    const uint32_t nA = collect(aTs_, aCnt_, nowUs, spanUs, NMAX, dA);
    const uint32_t nB = collect(bTs_, bCnt_, nowUs, spanUs, NMAX, dB);
    if (nA < 3u) return SH_SAME;
    if (nB * 4u <= nA) {                               // (b) collapsed: narrow pulses if (a) is a regular train
      const Fit fa = explain(dA, nA, median(dA, nA));
      if (fa.good * 100u >= 80u * nA) return SH_DUTY;
    }
    // b-intervals [r0, r1) covered by the a buffer. In each interval the a-pulse AT r0 is r0's own pulse; an a-pulse
    // within 15 % of the period before r1 is r1's pulse when r1 itself is not an a-pulse (run merged across a short
    // gap). Every other a-pulse is an extra pulse. Its structure = the pulse plus the gap before it, each part only
    // when shorter than the relative floor (the runs train (b) skipped). Near an edge = the whole structure lies within
    // 15 % of the period of r0, of the (b) fall or of r1 (ppr-1 rule: within max(12 % of the period, 2 x floor + 10 us),
    // at most 20 %, of an edge; a bounce that passed the floor spans at least 2 x floor).
    const uint32_t aOld = at(aTs_, aCnt_, aAv - 1u);
    uint32_t ai = 0, nInt = 0, extras = 0;
    bool allHug = true, allNear = true, r1IsA = false;
    const uint32_t rNew = at(bTs_, bCnt_, 0);
    while (ai < aAv && notBefore(at(aTs_, aCnt_, ai), rNew)) { if (at(aTs_, aCnt_, ai) == rNew) r1IsA = true; ai++; RPMV2_COST(1); }
    for (uint32_t k = 0; k + 1u < bAv && nInt < NCLS; k++) {
      const uint32_t r1 = at(bTs_, bCnt_, k), r0 = at(bTs_, bCnt_, k + 1u);
      if (ageUs(nowUs, r1) > spanUs || !notBefore(r0, aOld)) break;
      const uint32_t T = r1 - r0, fx = at(bFall_, bCnt_, k + 1u) - r0;
      uint64_t nearX = 100ull * (2u * minUs_ + 10u);  // ppr-1 near window x 100
      if (nearX < 12ull * T) nearX = 12ull * T;
      if (nearX > 20ull * T) nearX = 20ull * T;
      uint32_t x[10], lo[10], hi[10], c = 0;          // offsets from r0, newest first; structure [lo, hi]
      while (ai < aAv && notBefore(at(aTs_, aCnt_, ai), r0)) {
        if (c < 10u) {
          const uint32_t q = (aCnt_ - 1u - ai) & (TN - 1u);
          x[c] = aTs_[q] - r0;
          lo[c] = (aGap_[q] < relUs_) ? (x[c] > aGap_[q] ? x[c] - aGap_[q] : 0u) : x[c];
          hi[c] = (aW_[q] < relUs_) ? x[c] + aW_[q] : x[c];
        }
        c++; ai++; RPMV2_COST(1);
      }
      nInt++;
      const bool r0IsA = c > 0u && c <= 10u && x[c - 1u] == 0u;
      uint32_t j0 = 0, j1 = (c > 10u) ? 10u : c;
      if (j1 > 0u && r0IsA) j1--;
      if (!r1IsA && j0 < j1 && (uint64_t)(T - x[0]) * 100u <= 15u * (uint64_t)T) j0++;
      r1IsA = r0IsA;
      if (c > 10u) { extras += c; allHug = allNear = false; continue; }
      if (j1 <= j0) continue;
      extras += j1 - j0;
      for (uint32_t j = j0; j < j1; j++) {
        RPMV2_COST(3);
        const uint32_t edges[3] = {0u, fx, T};
        uint64_t best = 0xFFFFFFFFu;
        for (uint32_t m = 0; m < 3u; m++) {
          const uint32_t e = edges[m];
          const uint32_t a = lo[j] > e ? lo[j] - e : e - lo[j], b = hi[j] > e ? hi[j] - e : e - hi[j];
          const uint32_t far = a > b ? a : b;
          if (far < best) best = far;
        }
        const uint32_t ph = (uint32_t)((uint64_t)x[j] * 1000u / (T ? T : 1u));
        const bool mid = ph >= 300u && ph <= 700u;
        if (best * 100u > nearX) allNear = false;
        if (best * 100u > 15u * (uint64_t)T || mid) allHug = false;
      }
    }
    if (extras == 0u) return (ppr_ == 1u && widthsAlternate(nowUs, spanUs)) ? (uint8_t)SH_AMBIG : (uint8_t)SH_SAME;
    if (extras * 4u <= nInt) return SH_SPORADIC;
    if (allHug) return SH_CHATTER;
    if (ppr_ == 1u && allNear) return SH_CHATTER;   // bounce at a mid-period edge (ppr 1: train (b) cannot under-read)
    return SH_AMBIG;
  }

  void tripOverspeed(float v) { if (!overspeed_) { overspeed_ = true; tripRpm_ = v; } }
  // v is 1.6..4 x a live reference set by VALID evaluations (one to three extra pulses per period) and not physically
  // reachable since. A doubling (1.8..2.2 x) contradicts at ppr 1 always. It is applied to a pair candidate (at ppr 1
  // the pair value is the over-read) and, on the ppr-1 path for ambiguous trains, to a self-consistent single train
  // (an extra pulse near mid-period). That single train can also be the real speed after a fast 1.8..2.2 x rise across
  // a signal gap or noise: it is then not taken as the reference, the reading stays non-VALID until the reference
  // expires (RELOCK_MS; E07 when qualified, qualification delayed), and E06 uses the higher candidate, which on a
  // clean train is the true speed (header comment: limit at ppr 1). At ppr 2 the time since the reference counts at
  // most PAIR_AGE_MS for a doubling, so a reference that aged while nothing could be measured does not make it
  // plausible.
  bool contradicts(float v, bool refLive, uint32_t nowMs) const {
    if (!(refLive && refValid_)) return false;
    const float k = v / refV_;
    const uint32_t age = nowMs - refMs_;
    if (ppr_ == 1u && k >= 1.8f && k <= 2.2f) return true;
    return k >= 1.6f && k <= 4.0f && !plausibleStep(v, refV_, (k >= 1.8f && k <= 2.2f && age > PAIR_AGE_MS) ? PAIR_AGE_MS : age);
  }

  // Fast over-speed path (every 10 ms). Armed by the last evaluation (value >= 85 % of the limit, fuel on).
  void fastPath(uint32_t nowUs, bool fuelOn) {
    rpmFast_ = 0.0f;
    if (!(fuelOn && fastArmed_)) { osFast_ = 0; return; }
    const uint32_t* buf = fastOnA_ ? aTs_ : bTs_;
    const uint32_t cnt = fastOnA_ ? aCnt_ : bCnt_;
    uint32_t d[9];
    uint32_t n = collect(buf, cnt, nowUs, 50000u, fastPair_ ? 9u : 8u, d);
    double k = 1.0;
    if (fastPair_) {                                   // pair candidate: sums of neighbouring intervals, 2 pulses each
      if (n >= 6u) { for (uint32_t i = 0; i + 1u < n; i++) d[i] += d[i + 1u]; n--; k = 2.0; }
      else n = 0;
    }
    if (n >= 5u) {
      const uint32_t m = median(d, n);
      const Fit f = explain(d, n, m);
      if (f.good >= 5u && m > 0u) rpmFast_ = fastMul_ * (float)(k * 60000000.0 / ((double)m * (double)ppr_));
    }
    if (rpmFast_ > maxRpm_ && rpmFast_ <= PLAUSIBLE_MAX_RPM) {
      if (osFast_ < 255u) osFast_++;
      if (osFast_ >= 3u) tripOverspeed(rpmFast_);
    } else osFast_ = 0;
  }

  // 100 ms evaluation: rates, trains, validity state, trust, E06 window path, E07, W07, W08.
  void evaluate(uint32_t nowMs, uint32_t nowUs, bool fuelOn, bool driveOn) {
    const uint32_t dtUs = nowUs - lastEvalUs_;
    lastEvalUs_ = nowUs;
    edgesPs_ = perSec(snapEdges_ - lastEdges_, dtUs);
    pulsesPs_ = perSec(snapPulses_ - lastPulses_, dtUs);
    shortPs_ = perSec(snapShort_ - lastShort_, dtUs);
    lastEdges_ = snapEdges_; lastPulses_ = snapPulses_; lastShort_ = snapShort_;
    rawRpm_ = (float)edgesPs_ * 30.0f / (float)ppr_;
    const bool stormed = stormed_;
    stormed_ = false;
    if (irqOff_) { RPMV2_IRQ_ENABLE(); irqOff_ = false; }

    const State prev = state_;
    uint32_t span = 400000u;                                  // acquisition window
    if (prev == VALID) {                                      // tracking window: 6 periods (>= 4 intervals until the
      const uint64_t s6 = 6ull * period_;                     // 3-period freshness limit), 100..400 ms
      span = s6 < 100000u ? 100000u : (s6 > 400000u ? 400000u : (uint32_t)s6);
    }
    buildTrains(nowUs, span, true);
    const bool anchor = haveAnchor_ && (uint32_t)(nowMs - lastValidMs_) <= RELOCK_MS && period_ > 0u;
    const Est ea = fitAcq(aTs_, aCnt_, nowUs), eb = fitAcq(bTs_, bCnt_, nowUs);
    candA_ = ea.ok ? ea.v : 0.0f; candB_ = eb.ok ? eb.v : 0.0f;
    shape_ = stormed ? (uint8_t)SH_STORM : classify(nowUs, span);
    const bool onA = shape_ == SH_DUTY;
    const uint32_t* buf = onA ? aTs_ : bTs_;
    const uint32_t cnt = onA ? aCnt_ : bCnt_;
    uint32_t d[NMAX];
    const uint32_t n = collect(buf, cnt, nowUs, span, NMAX, d);
    const uint32_t sinceLast = sinceLastOf(buf, cnt, nowUs);
    uint32_t m = 0;
    if (n >= 3u) { m = median(d, n); const Fit f = explain(d, n, m); quality_ = (uint8_t)(f.good * 100u / n); }
    else quality_ = 0;

    Est e = {false, 0.0f, 0};
    if (shape_ != SH_AMBIG && shape_ != SH_STORM) {
      if (prev == VALID) {                                    // tracking, else anchored on the last period
        e = fitTrack(d, n, sinceLast);
        if (!e.ok) e = fitAnchor(d, n, sinceLast, period_);
      } else {                                                // re-lock within RELOCK_MS (anchored on the last period,
        if (anchor) e = fitAnchor(d, n, sinceLast, period_);  // else on the window median), else acquisition; the
        if (!e.ok && anchor) e = fitRelock(d, n, sinceLast, nowMs);   // step check below still applies
        if (!e.ok) e = fitAcq(buf, cnt, nowUs);
      }
      if (e.ok && !(e.v <= PLAUSIBLE_MAX_RPM)) e.ok = false;
    }
    // Candidate of this evaluation: the measurement, else the higher self-consistent train.
    // An alternating train (two pulses per period at unequal spacing) gives the pair candidate, reported ambiguous. Not
    // for chatter; at ppr 1 only when no train is self-consistent (there a self-consistent train never under-reads).
    float cand = e.ok ? e.v : 0.0f, single = 0.0f, pairV = 0.0f, occV = 0.0f;
    bool candOnA = onA, singleOnA = onA, candPair = false, pair = false;
    if (!e.ok && !stormed) {
      if (ea.ok && ea.v <= PLAUSIBLE_MAX_RPM) { cand = ea.v; candOnA = true; }
      if (eb.ok && eb.v > cand && eb.v <= PLAUSIBLE_MAX_RPM) { cand = eb.v; candOnA = false; }
      single = cand; singleOnA = candOnA;
      if (shape_ != SH_CHATTER && (ppr_ == 2u || cand <= 0.0f)) {
        const Est ep = fitPair(aTs_, aCnt_, nowUs);
        pair = ep.ok && ep.v <= PLAUSIBLE_MAX_RPM;
        if (pair && ep.v > cand) { cand = ep.v; candOnA = true; candPair = true; if (ppr_ == 2u) pairV = ep.v; }
        if (pair && shape_ != SH_AMBIG) shape_ = SH_PAIR;
      }
    }
    bool ambig = (shape_ == SH_AMBIG || pair) && cand > 0.0f;
    const bool refLive = refOn_ && (uint32_t)(nowMs - refMs_) <= RELOCK_MS && refV_ > 0.0f;
    // Pair hypothesis against a reference set by VALID evaluations: a pair candidate that contradicts it is first one
    // occurrence (ambiguous, reference kept, E06 without it at ppr 1; at ppr 2 its value still counts for E06, below);
    // a second one within PAIR_HOLD_MS establishes it (the pair takes every role, as without a VALID reference) while
    // occurrences recur within PAIR_HOLD_MS. While established, a measurement 1.6..2.5 x the kept reference is another
    // occurrence (never VALID). Released when none occurred for PAIR_HOLD_MS, the occurrences spanned < PAIR_FACT_MS (a
    // longer pair is a fact) and the measurement (a single train) agrees with the kept reference. At ppr 1 an ambiguous
    // self-consistent train that contradicts the reference (an extra pulse near mid-period) does not extend it either.
    bool keepRef = false;
    if (pairHyp_ != 0u && (!refLive || (pairHyp_ == 1u && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS))) pairHyp_ = 0;
    if (candPair && (pairHyp_ != 0u || contradicts(cand, refLive, nowMs))) {
      if (pairHyp_ < 2u && refValid_) { keptV_ = refV_; keptMs_ = refMs_; }
      if (pairHyp_ == 0u) {
        pairHyp_ = 1; pairSinceMs_ = nowMs; ambig = true; keepRef = true;
        if (ppr_ == 2u) occV = cand;                             // ppr 2: the pair value still counts for E06 (below)
        cand = single; candOnA = singleOnA; candPair = false;
      } else pairHyp_ = 2;
      pairOccMs_ = nowMs;
    } else if (ppr_ == 1u && !e.ok && !candPair && cand > 0.0f && pairHyp_ < 2u && contradicts(cand, refLive, nowMs)) {
      keepRef = true;                                            // ppr 1: a doubled train extends no VALID reference
    } else if (pairHyp_ == 2u && e.ok && keptV_ > 0.0f && e.v >= 1.6f * keptV_ && e.v <= 2.5f * keptV_) {
      e.ok = false; ambig = true; pairOccMs_ = nowMs;            // ~2 x the kept reference: another occurrence
    } else if (pairHyp_ == 2u && e.ok && (uint32_t)(nowMs - pairOccMs_) > PAIR_HOLD_MS &&
               (uint32_t)(pairOccMs_ - pairSinceMs_) < PAIR_FACT_MS) {
      const float k = e.v / keptV_;
      if (k > 0.625f && k < 1.6f && plausibleStep(e.v, keptV_, nowMs - keptMs_)) { pairHyp_ = 0; refV_ = e.v; refMs_ = nowMs; }
    }
    // Step check against the reference (last VALID or ambiguous value, <= RELOCK_MS old): 0.4..0.625 x is a lost
    // every-2nd pulse (or a vanished 2nd pulse; also of the kept reference while a pair is established), an implausible
    // ~2 x is an extra pulse -> ambiguous.
    float mul = 1.0f; bool upStep = false;
    if (cand > 0.0f && refLive) {
      const float ratio = cand / refV_, kr = (pairHyp_ == 2u && keptV_ > 0.0f) ? cand / keptV_ : 0.0f;
      if ((ratio >= 0.40f && ratio <= 0.625f) || (kr >= 0.40f && kr <= 0.625f)) { e.ok = false; ambig = true; mul = 2.0f; shape_ = SH_STEP; }
      else if (e.ok && ratio >= 1.6f && ratio <= 2.5f && !plausibleStep(e.v, refV_, nowMs - refMs_, STEP2X_RPM_PS)) {
        e.ok = false; ambig = true; upStep = true; shape_ = SH_STEP;   // the reference is kept (not extended)
      }
    }
    // Same episode (keeps trust) only when it follows the last VALID within the re-lock window plausibly.
    const bool fresh = !(anchor && plausibleStep(e.v, lastValid_, nowMs - lastValidMs_));

    // State and value.
    ambig_ = false;
    if (e.ok) {
      if (fresh) {                                            // new episode: trusted only when acquired low
        trusted_ = e.v <= TRUST_MAX_RPM; restArmed_ = false; frpm_ = e.v;
      } else {
        frpm_ = (prev == VALID || prev == STALE) ? 0.5f * e.v + 0.5f * frpm_ : e.v;
      }
      state_ = VALID; rpm_ = e.v; period_ = e.per; medianUs_ = e.per; lastValid_ = e.v; lastValidMs_ = nowMs;
      haveAnchor_ = true; edgesAtValid_ = edgesPs_;
    } else if (stormed) {
      state_ = LOST_NOISY; rpm_ = 0.0f; frpm_ = 0.0f; medianUs_ = m;
    } else if (ambig) {
      ambig_ = true; state_ = LOST_NOISY; rpm_ = 0.0f; frpm_ = 0.0f; medianUs_ = m;
    } else if ((prev == VALID || (prev == STALE && (uint32_t)(nowMs - staleSinceMs_) < STALE_HOLD_MS)) &&
               period_ > 0u && (uint64_t)sinceLast > 3ull * period_) {
      if (prev == VALID) staleSinceMs_ = nowMs;
      state_ = STALE; medianUs_ = m;
      const float ub = (float)(60000000.0 / ((double)sinceLast * (double)ppr_));
      rpm_ = lastValid_ < ub ? lastValid_ : ub;
      if (frpm_ > rpm_) frpm_ = rpm_;
    } else {
      state_ = (edgesPs_ >= 40u) ? LOST_NOISY : NO_SIGNAL;
      rpm_ = 0.0f; frpm_ = 0.0f; medianUs_ = m;
    }
    if (state_ != VALID) restArmed_ = false;

    // Rest check: with fuel and drive off a real rotor decays.
    if (state_ == VALID && !fuelOn && !driveOn) {
      if (!restArmed_) { restArmed_ = true; restRef_ = rpm_; restRefMs_ = nowMs; }
      else if ((uint32_t)(nowMs - restRefMs_) >= REST_MS) {
        if (rpm_ >= 0.95f * restRef_) trusted_ = false;
        restRef_ = rpm_; restRefMs_ = nowMs;
      }
    } else restArmed_ = false;

    const bool edgesGo = stormed || (edgesPs_ >= 40u && 4ull * edgesPs_ >= (uint64_t)edgesAtValid_);

    // E06 value: the measurement while VALID, else the higher self-consistent candidate (x 2 after a halving).
    e06v_ = 0.0f; fastArmed_ = false; fastMul_ = 1.0f; fastOnA_ = onA; fastPair_ = false;
    if (state_ == VALID) e06v_ = rpm_;
    else if (!stormed && cand > 0.0f) {
      e06v_ = mul * cand; fastMul_ = mul; fastOnA_ = candOnA; fastPair_ = candPair;
      if (ea.ok && ea.v > e06v_ && ea.v <= PLAUSIBLE_MAX_RPM) { e06v_ = ea.v; fastOnA_ = true; fastMul_ = 1.0f; fastPair_ = false; }
      if (eb.ok && eb.v > e06v_ && eb.v <= PLAUSIBLE_MAX_RPM) { e06v_ = eb.v; fastOnA_ = false; fastMul_ = 1.0f; fastPair_ = false; }
    }
    if (occV >= 0.85f * maxRpm_ && occV > e06v_) { e06v_ = occV; fastOnA_ = true; fastMul_ = 1.0f; fastPair_ = true; }
    // Step reference: every VALID; ambiguous values extend it while the train is continuous (a NO_SIGNAL evaluation
    // ends the chain, so a restart after a stop re-acquires within RELOCK_MS).
    if (state_ == VALID) { refV_ = rpm_; refMs_ = nowMs; refOn_ = true; chain_ = true; refValid_ = true; if (pairHyp_ == 2u) pairHyp_ = 0; }
    else if (ambig_ && !upStep && !keepRef && e06v_ > 0.0f && (chain_ || !refLive)) {
      const float k = refLive ? e06v_ / refV_ : 0.0f;              // still VALID-derived: a continuation of it
      refValid_ = refValid_ && k > 0.625f && k < 1.6f;
      refV_ = e06v_; refMs_ = nowMs; refOn_ = true; chain_ = true;
    }
    else if (state_ == NO_SIGNAL) chain_ = false;
    if (fuelOn && e06v_ > 0.0f) {
      if (e06v_ > maxRpm_) { if (osWin_ < 255u) osWin_++; if (osWin_ >= 2u) tripOverspeed(e06v_); }
      else osWin_ = 0;
      osWinMs_ = nowMs;
      fastArmed_ = e06v_ >= 0.85f * maxRpm_;
    } else if (!(fuelOn && edgesGo && osWin_ && (uint32_t)(nowMs - osWinMs_) <= HOLD_MS)) osWin_ = 0;

    // ppr 2: a pair value above the limit within LOSS_MS of an earlier one trips E06, also when the two are not
    // consecutive evaluations and the pair hypothesis expired in between.
    if (osPair_ && (uint32_t)(nowMs - osPairMs_) > LOSS_MS) osPair_ = false;
    if (fuelOn && pairV > maxRpm_) {
      if (osPair_) tripOverspeed(pairV);
      osPair_ = true; osPairMs_ = nowMs;
    }
    // E07 qualification and loss.
    if (fuelOn) {
      if (state_ == VALID && trusted_ && rpm_ >= (float)QUAL_RPM) {
        if (!qualRun_) { qualRun_ = true; qualSinceMs_ = nowMs; }
        qualLastMs_ = nowMs;
        if (!qualified_ && (uint32_t)(nowMs - qualSinceMs_) >= QUAL_MS) qualified_ = true;
      } else if (!(state_ != VALID && edgesGo && qualRun_ && (uint32_t)(nowMs - qualLastMs_) <= HOLD_MS)) qualRun_ = false;
      if (qualified_ && (state_ == LOST_NOISY || state_ == NO_SIGNAL)) {
        if (!lostRun_) { lostRun_ = true; lostSinceMs_ = nowMs; }
        else if ((uint32_t)(nowMs - lostSinceMs_) > LOSS_MS) lossTrip_ = true;
      } else lostRun_ = false;
      if (qualified_ && state_ != VALID && edgesGo && lastValid_ >= 0.85f * maxRpm_) {
        if (lostFast_ < 255u) lostFast_++;
        if (lostFast_ >= 2u) lossTrip_ = true;
      } else lostFast_ = 0;
    }
    // W07 (rate limited): fuel on > 3 s and no trusted VALID, engine not qualified.
    if (w07Block_ && (uint32_t)(nowMs - w07LastMs_) >= W07_GAP_MS) w07Block_ = false;
    w07Cond_ = fuelOn && fuel3s_ && !(state_ == VALID && trusted_) && !qualified_;
    if (w07Cond_ && !w07Block_) { w07Pending_ = true; w07Block_ = true; w07LastMs_ = nowMs; }
    // W08 (rate limited): VALID but untrusted.
    if (state_ == VALID && !trusted_ &&
        (!w08Have_ || (uint32_t)(nowMs - w08LastMs_) >= (fuelOn ? W08_GAP_FUEL_MS : W08_GAP_REST_MS))) {
      w08Pending_ = true; w08Have_ = true; w08LastMs_ = nowMs; w08Rpm_ = rpm_;
    }
  }
};

#endif  // RPMV2_H
