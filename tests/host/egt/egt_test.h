// Shared helpers for the EgtGuard host tests (tiny check framework + MAX31855 frame builders).
#ifndef EGT_TEST_H
#define EGT_TEST_H

#include "../../../PROJECT_CURRENT/Firmware/ECU_ManualV1/EgtGuard.h"

#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <string>
#include <vector>

// ---- check framework: one named test = one row of the PASS/FAIL table ----
struct TestCtx {
  std::string name;
  int checks = 0, fails = 0;
  std::vector<std::string> notes;  // metrics printed under the table
};
TestCtx& cur();
void beginTest(const char* name);
void note(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
bool checkImpl(bool ok, const char* expr, const char* file, int line, const std::string& msg);
std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));

#define CHECK(c) checkImpl((c), #c, __FILE__, __LINE__, std::string())
#define CHECKM(c, ...) checkImpl((c), #c, __FILE__, __LINE__, fmt(__VA_ARGS__))
#define CHECK_NEAR(a, b, tol) \
  checkImpl(fabs((double)(a) - (double)(b)) <= (tol), #a " ~= " #b, __FILE__, __LINE__, fmt("%g vs %g (tol %g)", (double)(a), (double)(b), (double)(tol)))

// ---- MAX31855 frame builders ----
// Exact fields: tc14 = D31..D18, cj12 = D15..D4, faultBits = D2..D0, D16 set when faultBits != 0.
static inline uint32_t mkFields(uint32_t tc14, uint32_t cj12, uint32_t faultBits) {
  return ((tc14 & 0x3FFFu) << 18) | ((cj12 & 0xFFFu) << 4) | (faultBits ? (1u << 16) : 0u) | (faultBits & 7u);
}
// From temperatures (rounded to the chip LSB: 0.25 C TC, 0.0625 C CJ).
static inline uint32_t mkFrame(double tcC, double cjC = 25.0, uint32_t faultBits = 0) {
  int32_t t = (int32_t)lround(tcC * 4.0), j = (int32_t)lround(cjC * 16.0);
  return mkFields((uint32_t)t, (uint32_t)j, faultBits);
}
static inline uint32_t mkFault(uint32_t bits, double cjC = 25.0) { return mkFrame(0.0, cjC, bits); }
static inline double quant(double c) { return lround(c * 4.0) / 4.0; }

// Deterministic RNG (tests must be reproducible).
struct Lcg {
  uint64_t s;
  explicit Lcg(uint64_t seed) : s(seed) {}
  uint32_t next() { s = s * 6364136223846793005ULL + 1442695040888963407ULL; return (uint32_t)(s >> 33); }
  double uni() { return (next() + 0.5) / 2147483648.0; }  // (0,1)
  double gauss() {
    double u1 = uni(), u2 = uni();
    return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
  }
};

// Reference implementation of the OLD firmware derivative (FW updateEgt before the fix): 2-point difference between
// the last two valid 120 ms reads, projection = tc + 3*grad (no clamp: pump on).
struct OldDerivative {
  bool have = false; double prev = 0; uint32_t prevMs = 0;
  double grad = 0, proj = NAN;
  void feed(double tc, uint32_t ms) {
    if (have) {
      double dt = (uint32_t)(ms - prevMs) / 1000.0;
      if (dt > 0.05) { grad = (tc - prev) / dt; proj = tc + 3.0 * grad; }
    } else { grad = 0; proj = NAN; }
    have = true; prev = tc; prevMs = ms;
  }
};

// Test entry points (one file each).
void testDecode();
void testReadRaw();
void testFilter();
void testTrips();
void testReplay(const std::string& repoRoot);

#endif
