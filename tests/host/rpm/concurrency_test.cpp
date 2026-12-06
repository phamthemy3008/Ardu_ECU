// Concurrency check for RpmV2.h: an "ISR" thread calls onEdge() (wrapped in the same lock, as the firmware ISR wrapper
// does with portENTER_CRITICAL_ISR) while the main thread calls update() with RPMV2_ENTER/EXIT_CRITICAL() mapped to a
// mutex. Time is a shared simulated microsecond clock, so update() regularly sees pulses stamped after its nowUs.
// Built twice by run.sh: plain and with -fsanitize=thread (data-race detector).
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>

static std::mutex g_mtx;
#define RPMV2_ENTER_CRITICAL() g_mtx.lock()
#define RPMV2_EXIT_CRITICAL() g_mtx.unlock()
#include "../../../PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h"

static RpmV2 g_rpm;
static std::atomic<uint64_t> g_simUs{0};
static std::atomic<bool> g_done{false};

static void isrThread(double seconds, uint64_t bootUs) {
  std::mt19937 rng(3);
  std::uniform_int_distribution<int> jit(-3, 3), chatter(0, 99);
  uint64_t t = 0; bool lvl = false; long n = 0;
  const uint64_t end = (uint64_t)(seconds * 1e6);
  while (t < end) {
    t += 500 + jit(rng);                                    // 60,000 RPM, 50 % duty, +-3 us jitter
    lvl = !lvl;
    g_simUs.store(t, std::memory_order_release);
    { std::lock_guard<std::mutex> g(g_mtx); g_rpm.onEdge(lvl, (uint32_t)(bootUs + t)); }
    if (chatter(rng) == 0) {                                // occasional 2 us chatter pair at a crossing
      std::lock_guard<std::mutex> g(g_mtx);
      g_rpm.onEdge(!lvl, (uint32_t)(bootUs + t + 1)); g_rpm.onEdge(lvl, (uint32_t)(bootUs + t + 3));
    }
    if (++n % 16 == 0) std::this_thread::yield();
  }
  g_done.store(true);
}

int main(int argc, char** argv) {
  const bool probe = argc > 1 && strcmp(argv[1], "--probe") == 0;
  const double seconds = probe ? 0.5 : 30.0;
  const uint64_t bootUs = 0xFFFFFFFFull - 10000000ull;       // micros() wraps 10 s into the run
  g_rpm.configure(1, 40, 160000.0f, true);
  std::thread th(isrThread, seconds, bootUs);
  uint64_t last = ~0ull; long calls = 0, evals = 0, samplesAfter = 0, validAfter = 0, badValue = 0; bool acquired = false;
  uint32_t lastEvalMs = 0;
  while (!g_done.load()) {
    const uint64_t now = g_simUs.load(std::memory_order_acquire);
    if (now == last) { std::this_thread::yield(); continue; }
    last = now;
    const uint32_t nowMs = (uint32_t)(now / 1000), nowUs = (uint32_t)(bootUs + now);
    g_rpm.update(nowMs, nowUs, true);
    calls++;
    if ((uint32_t)(nowMs - lastEvalMs) >= 100) {             // count per 100 ms of simulated time
      lastEvalMs = nowMs; evals++;
      if (g_rpm.state() == RpmV2::VALID) acquired = true;
      if (acquired) {
        samplesAfter++;
        if (g_rpm.state() == RpmV2::VALID) validAfter++;
        if (g_rpm.state() == RpmV2::VALID && (g_rpm.rpm() < 59700 || g_rpm.rpm() > 60300)) badValue++;
      }
    }
  }
  th.join();
  if (probe) return 0;
  const bool ok = acquired && samplesAfter >= evals / 2 && validAfter >= (long)(0.99 * samplesAfter) && badValue == 0 &&
                  !g_rpm.overspeedTrip() && g_rpm.state() == RpmV2::VALID;
  printf("C01  %s concurrent onEdge()/update() for %.0f s simulated (micros wrap inside): %ld update() calls, VALID %ld/%ld samples after lock, "
         "bad values %ld, end %.0f RPM %s\n", ok ? "PASS" : "FAIL", seconds, calls, validAfter, samplesAfter, badValue, g_rpm.rpm(),
         g_rpm.sigName());
  return ok ? 0 : 1;
}
