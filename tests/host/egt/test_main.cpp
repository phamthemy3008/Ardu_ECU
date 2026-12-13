// EgtGuard host tests - entry point and PASS/FAIL table.
// Usage: egt_tests <repo root>   (the repo root is needed for the log replay)
#include "egt_test.h"

#include <stdarg.h>
#include <time.h>

static std::vector<TestCtx> g_tests;

TestCtx& cur() { return g_tests.back(); }

void beginTest(const char* name) {
  g_tests.emplace_back();
  g_tests.back().name = name;
}

std::string fmt(const char* f, ...) {
  char buf[512];
  va_list ap; va_start(ap, f); vsnprintf(buf, sizeof buf, f, ap); va_end(ap);
  return std::string(buf);
}

void note(const char* f, ...) {
  char buf[512];
  va_list ap; va_start(ap, f); vsnprintf(buf, sizeof buf, f, ap); va_end(ap);
  cur().notes.push_back(buf);
}

bool checkImpl(bool ok, const char* expr, const char* file, int line, const std::string& msg) {
  TestCtx& t = cur();
  t.checks++;
  if (!ok) {
    t.fails++;
    if (t.fails <= 12) printf("  FAIL [%s] %s:%d: %s %s\n", t.name.c_str(), file, line, expr, msg.c_str());
  }
  return ok;
}

// The guard must be constant-initialisable (no static constructor with side effects on the target).
static constexpr EgtFrame kFrameInit{};
static_assert(kFrameInit.cls == EgtFrame::INVALID, "EgtFrame default");
static constexpr EgtGuard kGuardInit{};  // compiles only if the default state is a constant expression
static_assert(sizeof(kGuardInit) < 256, "EgtGuard stays small");

int main(int argc, char** argv) {
  std::string root = argc > 1 ? argv[1] : "../../..";
  clock_t t0 = clock();
  testDecode();
  testReadRaw();
  testFilter();
  testTrips();
  testReplay(root);
  double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;

  int failed = 0;
  printf("\n%-58s %7s %6s  %s\n", "TEST", "CHECKS", "FAILS", "RESULT");
  printf("%s\n", std::string(82, '-').c_str());
  for (const TestCtx& t : g_tests) {
    bool ok = t.fails == 0 && t.checks > 0;
    if (!ok) failed++;
    printf("%-58s %7d %6d  %s\n", t.name.c_str(), t.checks, t.fails, ok ? "PASS" : "FAIL");
  }
  printf("%s\n", std::string(82, '-').c_str());
  printf("%d tests, %d failed, %.1f s\n\n", (int)g_tests.size(), failed, secs);
  printf("Metrics:\n");
  for (const TestCtx& t : g_tests)
    for (const std::string& n : t.notes) printf("  [%s] %s\n", t.name.c_str(), n.c_str());
  return failed ? 1 : 0;
}
