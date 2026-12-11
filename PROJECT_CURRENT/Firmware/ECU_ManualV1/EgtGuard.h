// EgtGuard.h - MAX31855 EGT guard: frame check, glitch gate, gradient, E02/E03. Pure C++, header-only, host-testable.
// Times = caller's millis(), wrap-safe. Call from loop() only (nothing here is ISR code). No heap, no Arduino types.
//   uint32_t egtReadRaw(setClk, setCs, readDo, delayUs)  one bit-banged 32-bit frame; delayUs may be NULL (see timing)
//   EgtFrame egtDecodeFrame(raw)   pure: cls GOOD/FAULT/INVALID, faultBits (OPEN 1|SHORT_GND 2|SHORT_VCC 4),
//                                  reason (INVALID), tcC (14-bit x 0.25 C), cjC (12-bit x 0.0625 C)
//   EgtGuard g;                    power-up state == g.reset(): ok() false until 2 good frames agree within 100 C
//   uint8_t g.update(raw, nowMs, fuelOn, egtMaxC, pegtMaxC)  feed EVERY frame (period 120 ms, >= 100 ms). Returns bits:
//        EgtGuard::EV_SAMPLE  a new filtered sample was accepted (c/gradient/projection updated)
//        EgtGuard::EV_E02     over-temperature trip at this sample (see E02 below). Level, repeats while true.
//   bool  g.ok(nowMs)          the newest accepted frame is younger than 600 ms (else EGT invalid)
//   float g.c()                filtered EGT in C; NAN when none. Use only if ok().
//   bool  g.gradientKnown()    a gradient exists: >= 3 confirmed samples within 1 s spanning >= 100 ms
//   float g.gradientCps()      least-squares slope of the last <= 5 confirmed samples within 1 s; NAN when unknown
//   float g.projected3s()      c + 3 * gradient, or c when the gradient is unknown; NAN when no valid sample
//   const char* g.faultText()  why EGT is invalid: "OPEN"/"SHORT_GND"/"SHORT_VCC" (space-joined) or "SPI/WIRING"
//   bool  g.e03(nowMs, fuelOn) call EVERY loop(): E03 condition (see below); stays true until fuelOn is false
//   const char* g.e03Text()    FAULT= text for the E03 report: "UNCONFIRMED" when the no-confirmed-sample rule tripped,
//                              else faultText()
//   uint32_t g.goodFrames() / faultFrames() / invalidFrames()   frame counters since reset()
//   const EgtFrame& g.lastFrame()   last decoded frame (diagnostics: raw, tcC, cjC)
// Glitch gate: median of the last 3 good frames removes one wrong frame with one sample of lag and passes any monotonic
// ramp. After > 600 ms without a good frame it restarts: 2 good frames within 100 C give a provisional sample (the newer
// frame: shown, ok, votes for E02 but cannot complete a trip, kept out of the gradient); the 3rd frame confirms.
// Displayed value age: newest contributing frame < 600 ms; good frames are <= 600 ms apart, so the oldest frame in the
// median is < 1800 ms old (360 ms with every read good).
// Frame check: a frame whose cold junction moves more than min(4, 0.5 + 0.25*|ref|) C from the median of the last 3
// (ref) is rejected as bit-shifted; with |ref| < 3 C a shift barely moves the CJ, so there a TC step > 100 C against the
// last passed frame is rejected too (also after a gap). 3 consecutive rejected frames that agree re-baseline.
// E02: fuelOn, the current sample is over and at least 2 of the last 3 samples were over ("over" = c > egtMaxC or
// (c > 100 and projected3s > pegtMaxC)); every 2nd sample reading low cannot hide a hot engine. Votes count with fuel off.
// E03: fuelOn and (!ok() for >= 1000 ms, or more than half (>= 13) of the last 24 reads (2.9 s) since fuel came on
// were FAULT/INVALID frames, or no CONFIRMED sample for >= 1800 ms since fuel came on: restart samples that never get
// confirmed cannot complete E02). Exact alternation (12 of 24) does not trip: E02 still works on the good half.
// Limits: pass validated values; a non-finite limit falls back to 800 C / 740 C. Frames read faster than 100 ms
// abort the MAX31855 conversion (CS low stops it): keep the 120 ms period.
#ifndef EGT_GUARD_H
#define EGT_GUARD_H

#include <stdint.h>
#include <stddef.h>
#include <math.h>

static inline bool egtFinite(float x) { return x > -3.0e38f && x < 3.0e38f; }  // false for NaN and +-inf

// ---------------- frame decoder (MAX31855 32-bit word) ----------------
// D31..D18 TC 14-bit signed x0.25 C | D17 reserved 0 | D16 fault | D15..D4 CJ 12-bit signed x0.0625 C | D3 reserved 0
// | D2 SCV | D1 SCG | D0 OC
struct EgtFrame {
  enum Class : uint8_t { GOOD = 0, FAULT = 1, INVALID = 2 };
  enum Reason : uint8_t { R_NONE = 0, R_ALL_ZERO, R_ALL_ONES, R_RESERVED, R_FLAG_MISMATCH, R_CJ_RANGE, R_TC_RANGE,
                          R_CJ_JUMP, R_TC_STEP };
  enum FaultBit : uint8_t { OPEN = 1, SHORT_GND = 2, SHORT_VCC = 4 };
  uint32_t raw = 0;
  uint8_t cls = INVALID, faultBits = 0, reason = R_ALL_ZERO;
  float tcC = 0.0f, cjC = 0.0f;
};

static inline EgtFrame egtDecodeFrame(uint32_t v) {
  EgtFrame f;
  f.raw = v;
  int32_t t = (int32_t)((v >> 18) & 0x3FFFu); if (t & 0x2000) t -= 0x4000;  // sign-extend 14 bit
  int32_t j = (int32_t)((v >> 4) & 0xFFFu);   if (j & 0x800) j -= 0x1000;   // sign-extend 12 bit
  f.tcC = (float)t * 0.25f;
  f.cjC = (float)j * 0.0625f;
  f.faultBits = (uint8_t)(v & 7u);
  f.cls = EgtFrame::INVALID;
  if (v == 0x00000000u) { f.reason = EgtFrame::R_ALL_ZERO; return f; }      // DO stuck low / chip unpowered
  if (v == 0xFFFFFFFFu) { f.reason = EgtFrame::R_ALL_ONES; return f; }      // DO open (pull-up)
  if (v & 0x00020008u)  { f.reason = EgtFrame::R_RESERVED; return f; }      // D17 / D3 must read 0
  if ((((v >> 16) & 1u) != 0) != (f.faultBits != 0)) { f.reason = EgtFrame::R_FLAG_MISMATCH; return f; }
  if (f.faultBits) { f.cls = EgtFrame::FAULT; f.reason = EgtFrame::R_NONE; return f; }  // TC field meaningless
  if (f.cjC < -40.0f || f.cjC > 125.0f)  { f.reason = EgtFrame::R_CJ_RANGE; return f; }
  if (f.tcC < -50.0f || f.tcC > 1350.0f) { f.reason = EgtFrame::R_TC_RANGE; return f; }  // 2047.75 = over-range code
  f.cls = EgtFrame::GOOD; f.reason = EgtFrame::R_NONE;
  return f;
}

// ---------------- bit-banged read (SPI mode 0, MSB first, read only) ----------------
// MAX31855 timing (datasheet): SCK <= 5 MHz, SCK high and low >= 100 ns, CS low to first SCK rise >= 100 ns,
// D31 valid <= 100 ns after CS falls, next bit valid <= 40 ns after each SCK fall (sampled here while SCK is high).
// CS low aborts the running conversion; CS high starts a new one (70 ms typ, 100 ms max) -> read period >= 100 ms.
// delayUs(1) per half clock gives ~70 us per frame. Pin writes must be atomic (digitalWrite = W1TS/W1TC is fine,
// never a read-modify-write of GPIO_OUT). DO needs a pull-up (an open line then reads 0xFFFFFFFF = INVALID).
typedef void (*EgtPinWriteFn)(bool high);
typedef bool (*EgtPinReadFn)(void);
typedef void (*EgtDelayUsFn)(uint32_t us);

static inline uint32_t egtReadRaw(EgtPinWriteFn setClk, EgtPinWriteFn setCs, EgtPinReadFn readDo,
                                  EgtDelayUsFn delayUs) {
  if (!setClk || !setCs || !readDo) return 0;  // 0 decodes as INVALID
  uint32_t v = 0;
  setClk(false);
  setCs(false);
  if (delayUs) delayUs(1);
  for (uint8_t i = 0; i < 32; i++) {
    setClk(true);
    if (delayUs) delayUs(1);
    v = (v << 1) | (readDo() ? 1u : 0u);
    setClk(false);
    if (delayUs) delayUs(1);
  }
  setCs(true);
  return v;
}

// ---------------- E02 evaluator: call once per accepted sample ----------------
struct EgtOverTemp {
  uint8_t votes = 0;  // "over" flags of the last 3 samples, bit 0 = newest (counted with fuel off too)
  void reset() { votes = 0; }
  // confirmed = false for the provisional first sample after a restart: it votes but cannot complete a trip.
  bool onSample(float c, float projected3s, bool fuelOn, float egtMaxC, float pegtMaxC, bool confirmed) {
    if (!egtFinite(egtMaxC)) egtMaxC = 800.0f;
    if (!egtFinite(pegtMaxC)) pegtMaxC = 740.0f;
    bool over = !egtFinite(c) || c > egtMaxC || (c > 100.0f && !(projected3s <= pegtMaxC));  // NaN projection: over
    votes = (uint8_t)(((votes << 1) | (over ? 1u : 0u)) & 7u);
    uint8_t n = (uint8_t)((votes & 1u) + ((votes >> 1) & 1u) + ((votes >> 2) & 1u));
    return fuelOn && confirmed && over && n >= 2;
  }
};

// ---------------- E03 timer: call every loop ----------------
struct EgtInvalidTimer {
  bool active = false, fired = false, unconfirmed = false;  // unconfirmed: only the no-confirmed-sample rule tripped
  uint32_t sinceMs = 0;
  void reset() { active = false; fired = false; unconfirmed = false; sinceMs = 0; }
  // badReads = FAULT/INVALID reads among the last 24 since fuel came on; noConfirmed = no confirmed sample for 1800 ms
  bool poll(uint32_t nowMs, bool fuelOn, bool egtOk, uint8_t badReads, bool noConfirmed = false) {
    if (!fuelOn) { reset(); return false; }
    if (egtOk) active = false;
    else if (!active) { active = true; sinceMs = nowMs; }
    if (!fired) {                                                    // latched while fuel on
      fired = (active && (uint32_t)(nowMs - sinceMs) >= 1000u) || badReads >= 13;
      if (!fired && noConfirmed) fired = unconfirmed = true;
    }
    return fired;
  }
};

// ---------------- acquisition guard ----------------
class EgtGuard {
 public:
  enum : uint8_t { EV_SAMPLE = 1, EV_E02 = 2 };
  static const uint32_t STALE_MS = 600;      // ok window and restart gap
  static const uint32_t GRAD_WIN_MS = 1000;  // gradient window
  static const uint32_t NO_CONF_MS = 1800;   // E03: fuel on without a confirmed sample
  static const uint32_t READ_WIN_MASK = 0xFFFFFFu;  // E03 read window: last 24 reads

  void reset() { *this = EgtGuard(); }

  uint8_t update(uint32_t raw, uint32_t nowMs, bool fuelOn, float egtMaxC, float pegtMaxC) {
    expire(nowMs);
    EgtFrame f = egtDecodeFrame(raw);
    if (f.cls == EgtFrame::GOOD) frameCheck(f);
    last_ = f;
    readBits_ = ((readBits_ << 1) | (f.cls != EgtFrame::GOOD ? 1u : 0u)) & READ_WIN_MASK;
    if (f.cls != EgtFrame::GOOD) {
      if (f.cls == EgtFrame::FAULT) { faultN_++; badText_ = f.faultBits; } else { invalidN_++; badText_ = 0; }
      return 0;
    }
    goodN_++;
    bool gap = !haveGood_ || gapSeen_ || (uint32_t)(nowMs - lastGoodMs_) > STALE_MS;
    haveGood_ = true; gapSeen_ = false; lastGoodMs_ = nowMs;
    if (gap) { primed_ = false; nWin_ = 0; }
    float out;
    bool confirmed;
    if (!primed_) {
      if (nWin_ == 1 && fabsf(f.tcC - win_[0]) <= 100.0f) {
        win_[1] = f.tcC; nWin_ = 2; primed_ = true; out = f.tcC; confirmed = false;  // provisional: newer frame
      } else {
        win_[0] = f.tcC; nWin_ = 1;  // wait for a second, agreeing frame
        return 0;
      }
    } else {
      if (nWin_ >= 3) { win_[0] = win_[1]; win_[1] = win_[2]; nWin_ = 2; }
      win_[nWin_++] = f.tcC;
      out = med3(win_[0], win_[1], win_[2]);
      confirmed = true;
    }
    if (confirmed) { pushHist(out, nowMs); gradOk_ = lsqSlope(nowMs, grad_); noConfFromMs_ = nowMs; }
    else gradOk_ = false;
    c_ = out; proj_ = gradOk_ ? out + 3.0f * grad_ : out;
    sampleMs_ = nowMs; hasSample_ = true;
    bool e02 = ot_.onSample(c_, proj_, fuelOn, egtMaxC, pegtMaxC, confirmed);
    return (uint8_t)(EV_SAMPLE | (e02 ? EV_E02 : 0));
  }

  bool ok(uint32_t nowMs) const { return hasSample_ && (uint32_t)(nowMs - sampleMs_) < STALE_MS; }
  float c() const { return hasSample_ ? c_ : NAN; }
  bool gradientKnown() const { return hasSample_ && gradOk_; }
  float gradientCps() const { return gradientKnown() ? grad_ : NAN; }
  float projected3s() const { return hasSample_ ? proj_ : NAN; }
  bool e03(uint32_t nowMs, bool fuelOn) {
    expire(nowMs);
    if (!fuelOn) readBits_ = 0;  // only reads made while fuel is on count
    if (!fuelOn || !fuelWas_) noConfFromMs_ = nowMs;  // = later of fuel-on and the newest confirmed sample
    fuelWas_ = fuelOn;
    uint8_t bad = 0;
    for (uint32_t b = readBits_; b; b &= b - 1u) bad++;
    return it_.poll(nowMs, fuelOn, ok(nowMs), bad, fuelOn && (uint32_t)(nowMs - noConfFromMs_) >= NO_CONF_MS);
  }
  const char* e03Text() const { return it_.unconfirmed ? "UNCONFIRMED" : faultText(); }
  const char* faultText() const {
    static const char* const k[8] = {"SPI/WIRING", "OPEN", "SHORT_GND", "OPEN SHORT_GND", "SHORT_VCC",
                                     "OPEN SHORT_VCC", "SHORT_GND SHORT_VCC", "OPEN SHORT_GND SHORT_VCC"};
    return k[badText_ & 7u];
  }
  uint32_t goodFrames() const { return goodN_; }
  uint32_t faultFrames() const { return faultN_; }
  uint32_t invalidFrames() const { return invalidN_; }
  const EgtFrame& lastFrame() const { return last_; }

 private:
  static float med3(float a, float b, float c) {
    float lo = a < b ? a : b, hi = a < b ? b : a;
    return c < lo ? lo : (c > hi ? hi : c);
  }
  // Ages out the filtered value and old gradient samples, remembers a gap (all robust against a timer wrap because
  // update() runs every 120 ms and e03() every loop).
  void expire(uint32_t nowMs) {
    if (hasSample_ && (uint32_t)(nowMs - sampleMs_) >= STALE_MS) { hasSample_ = false; gradOk_ = false; }
    if (haveGood_ && (uint32_t)(nowMs - lastGoodMs_) > STALE_MS) gapSeen_ = true;
    while (nHist_ > 0 && (uint32_t)(nowMs - histT_[0]) > GRAD_WIN_MS) {
      for (uint8_t i = 1; i < nHist_; i++) { histC_[i - 1] = histC_[i]; histT_[i - 1] = histT_[i]; }
      nHist_--;
    }
  }
  // Bit-shift check: a shifted/corrupted frame scales the CJ field too. Reference = median CJ of the last 3 passed
  // frames; 3 consecutive rejected frames that agree with each other become the new reference.
  void frameCheck(EgtFrame& f) {
    if (nCj_ >= 3) {
      float ref = med3(cj_[0], cj_[1], cj_[2]);
      float tol = 0.5f + 0.25f * fabsf(ref);
      if (tol > 4.0f) tol = 4.0f;
      bool cjBad = fabsf(f.cjC - ref) > tol;
      bool tcBad = fabsf(ref) < 3.0f && haveGood_ && fabsf(f.tcC - lastTc_) > 100.0f;  // also right after a gap
      if (cjBad || tcBad) {
        if (candN_ > 0 && fabsf(f.cjC - candCj_) <= tol && fabsf(f.tcC - candTc_) <= 100.0f) candN_++;
        else candN_ = 1;
        candCj_ = f.cjC; candTc_ = f.tcC;
        if (candN_ < 3) { f.cls = EgtFrame::INVALID; f.reason = cjBad ? EgtFrame::R_CJ_JUMP : EgtFrame::R_TC_STEP; return; }
        cj_[0] = cj_[1] = cj_[2] = f.cjC; candN_ = 0; lastTc_ = f.tcC;  // re-baseline
        return;
      }
    }
    candN_ = 0; lastTc_ = f.tcC;
    cj_[0] = cj_[1]; cj_[1] = cj_[2]; cj_[2] = f.cjC;
    if (nCj_ < 3) nCj_++;
  }
  void pushHist(float c, uint32_t t) {
    if (nHist_ >= 5) {
      for (uint8_t i = 0; i < 4; i++) { histC_[i] = histC_[i + 1]; histT_[i] = histT_[i + 1]; }
      nHist_ = 4;
    }
    histC_[nHist_] = c; histT_[nHist_] = t; nHist_++;
  }
  // Least-squares slope (C/s) over the samples within GRAD_WIN_MS of now; false (unknown) for < 3 samples or a span
  // < 100 ms.
  bool lsqSlope(uint32_t nowMs, float& slope) const {
    float x[5], y[5]; uint8_t n = 0;
    for (uint8_t i = 0; i < nHist_; i++) {
      uint32_t age = (uint32_t)(nowMs - histT_[i]);
      if (age <= GRAD_WIN_MS) { x[n] = -(float)age * 0.001f; y[n] = histC_[i]; n++; }
    }
    if (n < 3 || -x[0] < 0.1f) return false;
    float mx = 0, my = 0;
    for (uint8_t i = 0; i < n; i++) { mx += x[i]; my += y[i]; }
    mx /= n; my /= n;
    float sxx = 0, sxy = 0;
    for (uint8_t i = 0; i < n; i++) { sxx += (x[i] - mx) * (x[i] - mx); sxy += (x[i] - mx) * (y[i] - my); }
    if (!(sxx > 1e-6f)) return false;
    slope = sxy / sxx;
    return true;
  }

  EgtFrame last_;
  EgtOverTemp ot_;
  EgtInvalidTimer it_;
  float win_[3] = {0, 0, 0};
  float cj_[3] = {0, 0, 0};
  float histC_[5] = {0, 0, 0, 0, 0};
  uint32_t histT_[5] = {0, 0, 0, 0, 0};
  float c_ = 0.0f, grad_ = 0.0f, proj_ = 0.0f, candCj_ = 0.0f, candTc_ = 0.0f, lastTc_ = 0.0f;
  uint32_t sampleMs_ = 0, lastGoodMs_ = 0, readBits_ = 0, noConfFromMs_ = 0;
  uint32_t goodN_ = 0, faultN_ = 0, invalidN_ = 0;
  uint8_t nWin_ = 0, nCj_ = 0, candN_ = 0, nHist_ = 0, badText_ = 0;
  bool primed_ = false, haveGood_ = false, gapSeen_ = false, hasSample_ = false, gradOk_ = false, fuelWas_ = false;
};

#endif  // EGT_GUARD_H
