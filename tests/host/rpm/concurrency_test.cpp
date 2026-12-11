// Concurrency check for RpmV2.h: an "ISR" thread calls onEdge() (wrapped in the same lock, as the firmware ISR wrapper
// does with portENTER_CRITICAL_ISR) while the main thread calls update() with RPMV2_ENTER/EXIT_CRITICAL() mapped to a
// mutex. Time is a shared simulated microsecond clock, so update() regularly sees pulses stamped after its nowUs.
// Default (value checks): the ISR thread runs at most LEAD_US of simulated time ahead of the last time update() has
// processed (on the target update() runs every loop pass), so the result does not depend on host thread scheduling.
// --free: no lead bound (race check only, used under ThreadSanitizer; the VALID ratio is printed, not asserted).
// Built twice by run.sh: plain (lock-step value checks) and with -fsanitize=thread (free run, data-race detector).
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>

static std::mutex g_mtx;
#define RPMV2_ENTER_CRITICAL() g_mtx.lock()
#define RPMV2_EXIT_CRITICAL() g_mtx.unlock()
#include "../../../PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h"

static constexpr uint64_t LEAD_US = 5000;                    // max simulated time the ISR thread runs ahead
static RpmV2 g_rpm;
static std::atomic<uint64_t> g_simUs{0}, g_seenUs{0};
static std::atomic<bool> g_done{false}, g_stop{false}, g_isrWaiting{false};
static bool g_lockStep = true;
static std::mutex g_wm;                                       // hand-over between the two threads (not the RpmV2 lock)
static std::condition_variable g_cv;

static void waitForConsumer(uint64_t t) {                     // ends when update() has caught up, or on stop
  if (!g_lockStep || t <= g_seenUs.load() + LEAD_US) return;
  std::unique_lock<std::mutex> lk(g_wm);
  g_isrWaiting.store(true);
  g_cv.notify_all();
  g_cv.wait(lk, [t] { return g_stop.load() || t <= g_seenUs.load() + LEAD_US; });
  g_isrWaiting.store(false);
}

static void isrThread(double seconds, uint64_t bootUs) {
  std::mt19937 rng(3);
  std::uniform_int_distribution<int> jit(-3, 3), chatter(0, 99);
  uint64_t t = 0; bool lvl = false; long n = 0;
  const uint64_t end = (uint64_t)(seconds * 1e6);
  while (t < end && !g_stop.load()) {
    t += 500 + jit(rng);                                    // 60,000 RPM, 50 % duty, +-3 us jitter
    lvl = !lvl;
    waitForConsumer(t);
    g_simUs.store(t, std::memory_order_release);
    { std::lock_guard<std::mutex> g(g_mtx); g_rpm.onEdge(lvl, (uint32_t)(bootUs + t)); }
    if (chatter(rng) == 0) {                                // occasional 2 us chatter pair at a crossing
      std::lock_guard<std::mutex> g(g_mtx);
      g_rpm.onEdge(!lvl, (uint32_t)(bootUs + t + 1)); g_rpm.onEdge(lvl, (uint32_t)(bootUs + t + 3));
    }
    if (!g_lockStep && ++n % 16 == 0) std::this_thread::yield();
  }
  { std::lock_guard<std::mutex> lk(g_wm); g_done.store(true); }
  g_cv.notify_all();
}

int main(int argc, char** argv) {
  const bool probe = argc > 1 && strcmp(argv[1], "--probe") == 0;
  const bool freeRun = argc > 1 && strcmp(argv[1], "--free") == 0;
  g_lockStep = !freeRun;
  const double seconds = probe ? 0.5 : 30.0;
  const uint64_t bootUs = 0xFFFFFFFFull - 10000000ull;       // micros() wraps 10 s into the run
  g_rpm.configure(1, 40, 160000.0f, true);
  std::thread th(isrThread, seconds, bootUs);
  uint64_t last = ~0ull; long calls = 0, evals = 0, samplesAfter = 0, validAfter = 0, badValue = 0; bool acquired = false;
  uint32_t lastEvalMs = 0;
  while (!g_done.load()) {
    const uint64_t now = g_simUs.load(std::memory_order_acquire);
    if (now == last) {
      if (g_lockStep) {
        std::unique_lock<std::mutex> lk(g_wm);
        g_cv.wait_for(lk, std::chrono::milliseconds(1), [&] { return g_done.load() || g_simUs.load() != last; });
      } else {
        std::this_thread::yield();
      }
      continue;
    }
    last = now;
    const uint32_t nowMs = (uint32_t)(now / 1000), nowUs = (uint32_t)(bootUs + now);
    g_rpm.update(nowMs, nowUs, true);
    calls++;
    g_seenUs.store(now);
    if (g_isrWaiting.load()) { { std::lock_guard<std::mutex> lk(g_wm); } g_cv.notify_all(); }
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
  { std::lock_guard<std::mutex> lk(g_wm); g_stop.store(true); }
  g_cv.notify_all();
  th.join();
  if (probe) return 0;
  if (freeRun) {
    printf("C01b INFO free-running onEdge()/update() for %.0f s simulated (race check): %ld update() calls, VALID %ld/%ld samples "
           "after lock, bad values %ld, end %.0f RPM %s\n", seconds, calls, validAfter, samplesAfter, badValue, g_rpm.rpm(),
           g_rpm.sigName());
    return 0;
  }
  // update() sees every 100 ms window (each evaluation at most LEAD_US + one edge late)
  const long expectEvals = (long)(seconds * 1e6 / (100000.0 + (double)LEAD_US + 1000.0)) - 2;
  const bool ok = acquired && evals >= expectEvals && samplesAfter >= evals / 2 && validAfter >= (long)(0.99 * samplesAfter) &&
                  badValue == 0 && !g_rpm.overspeedTrip() && g_rpm.state() == RpmV2::VALID;
  printf("C01  %s concurrent onEdge()/update() for %.0f s simulated (micros wrap inside, ISR lead <= %llu us): %ld update() calls, "
         "%ld evaluations, VALID %ld/%ld samples after lock, bad values %ld, end %.0f RPM %s\n", ok ? "PASS" : "FAIL", seconds,
         (unsigned long long)LEAD_US, calls, evals, validAfter, samplesAfter, badValue, g_rpm.rpm(), g_rpm.sigName());
  return ok ? 0 : 1;
}
