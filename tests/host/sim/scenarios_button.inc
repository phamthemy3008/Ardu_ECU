// E-stop button: the supervisor tick (every 50 ms) cuts fuel/igniter on two consecutive LOW samples whatever loop() does;
// a sample is LOW only when all of its reads (0 / 60 / 99 / 177 us after the tick) are LOW. loop() reports one E-STOP per
// physical press (a release seen by loop() or by a HIGH supervisor sample ends a press); the 3 s hold of a press that the
// supervisor reported is timed from its cut.
// The button input is a level function of time behind digitalRead() (simPinReadHook): contact toggle instants (input
// HIGH before the first one) and an optional periodic LOW spike train, so every read sees the exact level.
static const uint64_t kBtnSampleUs = 177;   // last read of a supervisor sample, us after the tick
static std::vector<uint64_t> btnTog;        // contact toggle instants (sorted): closed, open, closed, ...
static double btnSpP = 0, btnSpW = 0, btnSpT0 = 0, btnSpEnd = 0;   // spike train: LOW for btnSpW us every btnSpP us
static int btnLevelAt(uint64_t t) {
  if ((std::upper_bound(btnTog.begin(), btnTog.end(), t) - btnTog.begin()) & 1) return LOW;
  if (btnSpP > 0 && (double)t >= btnSpT0 && (double)t < btnSpEnd && fmod((double)t - btnSpT0, btnSpP) < btnSpW) return LOW;
  return HIGH;
}
static int btnReadHook(uint8_t pin) { return pin == PIN_BUTTON ? btnLevelAt(sim_us) : -1; }
static uint64_t btnRnd(uint64_t& s) { s = s * 6364136223846793005ULL + 1442695040888963407ULL; return s >> 33; }
static double btnRndU(uint64_t& s) { return (double)btnRnd(s) / 2147483648.0; }
// contact closed during [t0, t1); bounceUs > 0: it also opens and closes 1..6 times at random instants in the first
// bounceUs (closed at the end of the bounce)
static void btnContact(uint64_t t0, uint64_t t1, uint64_t bounceUs = 0, uint64_t* seed = nullptr) {
  simPinReadHook = btnReadHook;
  btnTog.push_back(t0); btnTog.push_back(t1);
  if (bounceUs > 2 && seed) {
    const int k = 1 + (int)(btnRnd(*seed) % 6);
    for (int i = 0; i < 2 * k; i++) btnTog.push_back(t0 + 1 + btnRnd(*seed) % (bounceUs - 1));
  }
  std::sort(btnTog.begin(), btnTog.end());
}
static void btnSpikes(double periodUs, double lowUs, double t0, double endUs) {
  simPinReadHook = btnReadHook; btnSpP = periodUs; btnSpW = lowUs; btnSpT0 = t0; btnSpEnd = endUs;
}
// What the supervisor alone does (two consecutive samples entirely in LOW time, 4-read sample): the instant of its
// output write (tick + last read) for the first such tick from `tick` on, 0 = none before `until`.
static uint64_t btnRefCutUs(uint64_t tick, uint64_t until) {
  bool prev = false;
  for (; tick < until; tick += SUP_PERIOD_US) {
    bool low = true;
    for (uint64_t u = tick; u <= tick + kBtnSampleUs && low; u++) low = btnLevelAt(u) == LOW;
    if (low && prev) return tick + kBtnSampleUs;
    prev = low;
  }
  return 0;
}
static uint64_t btnFirstValveLowUs(uint64_t t) { for (auto& e : pinLog) if (e.t_us >= t && e.pin == PIN_VALVE_1 && e.value == 0) return e.t_us; return 0; }

// One press on a running engine: contact closed at p0 = (a supervisor tick >= 150 ms ahead) + phaseUs for lenMs (contact
// bounce for bounceMs); loop() runs normally until p0 + gapStartMs, then gaps (loop stalled g ms, then one pass), then a
// stall of stallMs (0: none), then runs normally until 300 ms after the release.
struct BtnCase { double phaseUs, lenMs, bounceMs, gapStartMs; std::vector<double> gapsMs; double stallMs; };
struct BtnRes { uint64_t p0, ref, cut; int button, rows, ev, e05, a05; bool stableHigh; };
static BtnRes btnRunCase(const BtnCase& c, uint64_t seed) {
  BtnRes r = {};
  const size_t m = lines.size(); const int r0 = sdEventsContaining("CAUSE=BUTTON");
  uint64_t tick = btnSupNextTickUs(); while (tick < sim_us + 150000) tick += SUP_PERIOD_US;
  r.p0 = tick + (uint64_t)c.phaseUs;
  const uint64_t p1 = r.p0 + (uint64_t)(c.lenMs * 1000.0);
  btnContact(r.p0, p1, (uint64_t)(c.bounceMs * 1000.0), &seed);
  runUntilUs((uint64_t)((double)r.p0 + c.gapStartMs * 1000.0));
  for (double g : c.gapsMs) { sim_advance_us((uint64_t)(g * 1000.0)); flushOut(); loopOnce(); }
  if (c.stallMs > 0) { sim_advance_us((uint64_t)(c.stallMs * 1000.0)); flushOut(); }
  runUntilUs(std::max(p1, sim_us) + 300000);
  r.ref = btnRefCutUs(tick, p1 + SUP_PERIOD_US);
  r.cut = btnFirstValveLowUs(r.p0);
  r.button = countSince(m, "-> [BUTTON]"); r.rows = sdEventsContaining("CAUSE=BUTTON") - r0;
  r.ev = countSince(m, "EV:A0"); r.e05 = countSince(m, "ERR:E05"); r.a05 = countSince(m, "EV:A05");
  r.stableHigh = btnStable == HIGH;
  return r;
}
// the press rules; returns "" when kept, else what was broken (kind: 1 lost, 2 later than the supervisor alone, 3 reports,
// 4 ALL-OFF / debounced state)
static std::string btnCaseVerdict(const BtnRes& r, int* kind = nullptr) {
  char b[160] = ""; int k = 0;
  if (r.ref && (!r.cut || r.cut > r.ref))
    k = r.cut ? 2 : 1, snprintf(b, sizeof(b), "%s: fuel cut %s%.3f ms after the press, the supervisor alone cuts at %.3f ms", r.cut ? "LATE" : "LOST",
                                r.cut ? "" : "NEVER ", r.cut ? (r.cut - r.p0) / 1e3 : 0.0, (r.ref - r.p0) / 1e3);
  else if (r.button > 1 || r.rows != r.button) snprintf(b, sizeof(b), "%d [BUTTON] lines, %d BUTTON rows", r.button, r.rows);
  else if (!r.e05 && r.cut && (r.button != 1 || r.ev != 1)) snprintf(b, sizeof(b), "cut, %d [BUTTON] / %d EV:A0 lines", r.button, r.ev);
  else if (!r.e05 && !r.cut && (r.button || r.ev)) snprintf(b, sizeof(b), "no cut, %d [BUTTON] / %d EV:A0 lines", r.button, r.ev);
  else if (r.e05 && r.ev > 1 + r.button) snprintf(b, sizeof(b), "E05 and %d EV:A0 lines", r.ev);
  else if (r.a05 || !r.stableHigh) snprintf(b, sizeof(b), "ALL-OFF %d, debounced state %s after the release", r.a05, r.stableHigh ? "HIGH" : "LOW");
  if (b[0] && !k) k = r.a05 || !r.stableHigh ? 4 : 3;
  if (kind) *kind = k;
  return b;
}
static void btnEngineRunning() { boot(); settleEgt(300); startFuel(1300); runMs(300); }

// ---- presses with loop gaps and stalls: cut at the supervisor's second LOW sample, one report ----
static void sc_button_press_gaps() {
  struct F { const char* tag; BtnCase c; };
  const F fixed[] = {
    {"100 ms press 0.5 ms before a tick, loop gaps 23 / 29 ms, then a 700 ms stall", {49500, 100, 0, -1, {23, 29}, 700}},
    {"139 ms press 40 ms before a tick, loop gaps 81 / 15 ms, then a 700 ms stall", {10000, 139, 0, -1, {81, 15}, 700}},
    {"100 ms press 0.5 ms before a tick, loop gaps 45 / 16 / 40 ms, then the loop runs", {49500, 100, 0, 0, {45, 16, 40}, 0}},
    {"100 ms press 20 ms before a 700 ms stall", {30000, 100, 0, 20, {}, 700}},
  };
  for (const F& f : fixed) {
    subCase(f.tag, [f] {
      btnEngineRunning();
      const BtnRes r = btnRunCase(f.c, 1);
      printf("      fuel cut %.2f ms after the press (supervisor alone: %.2f ms); [BUTTON] %d, EV:A0 %d\n", r.cut ? (r.cut - r.p0) / 1e3 : -1.0,
             (r.ref - r.p0) / 1e3, r.button, r.ev);
      CHECK(r.ref && r.cut && r.cut <= r.ref, "fuel cut at the supervisor's second LOW sample");
      CHECK(r.button == 1 && r.rows == 1 && r.ev == 1 && r.a05 == 0, "one E-STOP report, no ALL-OFF");
    });
  }
}

// ---- property sweep: random presses, tick phases, contact bounce, loop gaps and stalls ----
static void sc_button_press_sweep() {
  btnEngineRunning();
  const int N = 3000;
  uint64_t seed = 20261212;
  int bad = 0, withRef = 0, byE05 = 0, noCut = 0, kinds[5] = {0}, late1ms = 0; double worstCut = 0, worstAfterRef = -1e9;
  for (int i = 0; i < N; i++) {
    BtnCase c;
    c.phaseUs = btnRndU(seed) * 50000.0;
    c.lenMs = 60 + 340 * btnRndU(seed);
    c.bounceMs = (i & 1) ? 10 * btnRndU(seed) : 0;
    c.gapStartMs = -120 + (120 + c.lenMs) * btnRndU(seed);
    const int ng = 1 + (int)(btnRnd(seed) % 4);
    for (int k = 0; k < ng; k++) c.gapsMs.push_back(120 * btnRndU(seed));
    c.stallMs = btnRndU(seed) < 0.5 ? 1500 * btnRndU(seed) : 0;
    const uint64_t caseSeed = btnRnd(seed);
    int fd[2]; if (pipe(fd) != 0) { CHECK(false, "pipe"); return; }
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
      close(fd[0]);
      const BtnRes r = btnRunCase(c, caseSeed);
      if (write(fd[1], &r, sizeof(r)) != (ssize_t)sizeof(r)) _exit(3);
      _exit(0);
    }
    close(fd[1]);
    BtnRes r = {}; const bool got = read(fd[0], &r, sizeof(r)) == (ssize_t)sizeof(r); close(fd[0]);
    int st = 0; waitpid(pid, &st, 0);
    int kind = 0;
    const std::string v = got ? btnCaseVerdict(r, &kind) : std::string("case crashed");
    kinds[kind]++;
    if (r.ref) withRef++;
    if (r.e05) byE05++;
    if (!r.cut) noCut++;
    if (r.ref && r.cut > r.ref + 1000) late1ms++;
    if (r.cut && !r.e05 && (double)(r.cut - r.p0) > worstCut) worstCut = (double)(r.cut - r.p0);
    if (r.ref && r.cut && (double)r.cut - (double)r.ref > worstAfterRef) worstAfterRef = (double)r.cut - (double)r.ref;
    if (!v.empty() && ++bad <= 10) {
      printf("      case %d: press %.1f ms at tick phase %.2f ms, bounce %.1f ms, gaps from %+.1f ms:", i, c.lenMs, c.phaseUs / 1e3, c.bounceMs, c.gapStartMs);
      for (double g : c.gapsMs) printf(" %.1f", g);
      printf(", stall %.0f ms -> %s\n", c.stallMs, v.c_str());
    }
  }
  printf("      %d cases: %d broke a rule (lost %d, later than the supervisor alone %d (> 1 ms: %d), reports %d, ALL-OFF / state %d);\n"
         "      %d held two complete samples, %d stopped by E05 first, %d not cut (short presses with loop gaps);\n"
         "      worst button cut %.1f ms after the press start; cut vs the supervisor alone: at worst %+.3f ms\n",
         N, bad, kinds[1], kinds[2], late1ms, kinds[3], kinds[4], withRef, byE05, noCut, worstCut / 1e3, worstAfterRef / 1e3);
  CHECK(bad == 0, "every press kept the rules (%d of %d broke one)", bad, N);
}

// ---- 3 s hold and new presses after a supervisor report ----
static void sc_button_hold() {
  for (int restall : {0, 400, 1200}) {
    subCase("3.2 s hold starting in a 700 ms stall, loop stalled again " + std::to_string(restall) +
            " ms after the report: one ALL-OFF 3 s after the cut", [restall] {
      btnEngineRunning();
      const size_t m = lines.size(); const uint64_t s0 = sim_us;
      btnContact(s0 + 100000, s0 + 3300000);
      stallMs(700);
      const uint64_t cut = btnFirstValveLowUs(s0);
      loopOnce();                                           // E-STOP report; the debounce has not accepted the press yet
      const int rep = countSince(m, "-> [BUTTON]");
      if (restall) stallMs(restall);
      runUntilUs(s0 + 3600000);
      const double a05 = serFirstLineUs(cut, "EV:A05");
      printf("      cut %.1f ms after the press, ALL-OFF %.1f ms after the cut; [BUTTON] %d, EV:A03 %d, EV:A05 %d\n", (cut - s0 - 100000) / 1e3,
             a05 / 1e3, countSince(m, "-> [BUTTON]"), countSince(m, "EV:A03"), countSince(m, "EV:A05"));
      CHECK(cut && rep == 1 && countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A03") == 1 && countSince(m, "EV:A05") == 1,
            "one E-STOP report, then one ALL-OFF");
      CHECK(a05 >= 2950000 && a05 <= 3050000, "ALL-OFF 3 s (+- one tick) after the supervisor's cut (%.1f ms)", a05 / 1e3);
    });
  }
  // second press after a release: a new E-STOP report, its hold timed from its own acceptance
  struct R { const char* tag; int kind; };
  for (R rc : {R{"released at the stall end (seen by the loop), pressed again 0.4 s after the report", 0},
               R{"released inside the stall (seen only by supervisor samples), pressed again inside the stall", 1},
               R{"held until 15 ms after the stall, pressed again 100 ms after the release", 2},
               R{"accepted, released for 35 ms between two supervisor samples (seen only by the loop), pressed again", 3}}) {
    subCase(std::string("press cut in a 700 ms stall, ") + rc.tag + " and held: second report, ALL-OFF 3 s after the second press", [rc] {
      btnEngineRunning();
      const size_t m = lines.size(); const uint64_t s0 = sim_us;
      uint64_t p2 = 0;
      if (rc.kind == 0) { btnContact(s0 + 100000, s0 + 200000); p2 = s0 + 1100000; }
      if (rc.kind == 1) { btnContact(s0 + 100000, s0 + 250000); p2 = s0 + 400000; }
      if (rc.kind == 2) { btnContact(s0 + 100000, s0 + 715000); p2 = s0 + 815000; }
      if (rc.kind == 3) {
        uint64_t tk = btnSupNextTickUs(); while (tk < s0 + 900000) tk += SUP_PERIOD_US;
        btnContact(s0 + 100000, tk + 5000); p2 = tk + 40000;   // the samples at tk and tk + 50 ms read LOW
      }
      btnContact(p2, p2 + 3500000);
      stallMs(700);
      // the loop accepts the second press 30 ms after it first reads it (at the stall end when it began inside the stall)
      const uint64_t acc = std::max(p2, s0 + 700000);
      runUntilUs(p2 + 2990000);
      const int a05early = countSince(m, "EV:A05");
      runUntilUs(acc + 3200000);
      const double a05 = serFirstLineUs(p2, "EV:A05");
      printf("      [BUTTON] %d, EV:A03/A04 %d, EV:A05 %d (%.1f ms after the second press)\n", countSince(m, "-> [BUTTON]"),
             countSince(m, "EV:A03") + countSince(m, "EV:A04"), countSince(m, "EV:A05"), a05 / 1e3);
      CHECK(countSince(m, "-> [BUTTON]") == 2 && countSince(m, "EV:A03") + countSince(m, "EV:A04") == 2, "two presses, two E-STOP reports");
      CHECK(a05early == 0 && countSince(m, "EV:A05") == 1 && a05 >= 3000000 && a05 <= (double)(acc - p2) + 3100000,
            "one ALL-OFF, 3 s after the second press was accepted");
    });
  }
  subCase("accepted press released during a 3 s loop stall: no ALL-OFF when the loop resumes", [] {
    btnEngineRunning();
    const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
    btnContact(p, p + 700000);
    runUntilUs(p + 650000);
    stallMs(3000); runMs(500);
    CHECK(countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A05") == 0 && btnStable == HIGH, "one E-STOP, no ALL-OFF (%d EV:A05)",
          countSince(m, "EV:A05"));
  });
}

// ---- the two cores: the supervisor's cut and the loop's handling in every order ----
static bool btnHookArmed = false;
static void btnRaceHook(uint8_t pin, uint8_t v) {   // runs one loop pass inside the supervisor's cut: flag raised, outputs being written
  if (btnHookArmed && pin == PIN_VALVE_1 && v == LOW && simTimerNow && simTimerNow->name == "ecu_sup") { btnHookArmed = false; loopOnce(); }
}
static bool btnMidArmed = false;
static uint64_t btnMidUntilUs = 0;   // 0: the next supervisor tick
static int btnMidPassHook(uint8_t pin) {   // armed: the next supervisor tick runs inside the loop pass that reads the button
  if (pin != PIN_BUTTON) return -1;
  if (btnMidArmed && !simTimerNow) { btnMidArmed = false; sim_advance_us((btnMidUntilUs ? btnMidUntilUs : btnSupNextTickUs() + 300) - sim_us); }
  return btnLevelAt(sim_us);
}
static bool btnApplyArmed = false;
static void btnApplyHook(uint8_t pin, uint8_t) {   // armed: the next supervisor tick runs inside applyOutputs(), after its look
  if (btnApplyArmed && pin == PIN_IGN && !simTimerNow && valve1Cmd) {   // at the cut flags and before its valve writes
    btnApplyArmed = false; sim_advance_us(btnSupNextTickUs() + 300 - sim_us);
  }
}
static int btnPwmArmed = 0;
static void btnPwmHook(uint8_t pin, bool written) {
  if (pin != PIN_ESC_PUMP) return;
  // 1: the next supervisor tick runs inside applyOutputs(), before its pump ESC write lands
  if (btnPwmArmed == 1 && !written && !simTimerNow) { btnPwmArmed = 0; sim_advance_us(btnSupNextTickUs() + 300 - sim_us); }
  // 2: one loop pass runs right after the supervisor's pump ESC write
  if (btnPwmArmed == 2 && written && simTimerNow && simTimerNow->name == "ecu_sup") { btnPwmArmed = 0; loopOnce(); }
}
static bool btnSerArmed = false;
static void btnSerHook() {   // armed: the next supervisor tick runs inside processSerialRx(), before the pass reads its command
  if (btnSerArmed && !simTimerNow) { btnSerArmed = false; sim_advance_us(btnSupNextTickUs() + 300 - sim_us); }
}
// time an output was on (GPIO HIGH, LEDC pulse above the safe value) between t and now, us (output log)
static uint64_t btnOutOnUs(int pin, uint64_t t) {
  uint64_t high = 0, since = t; bool on = false;
  for (auto& e : pinLog) {
    if (e.pin != pin) continue;
    if (e.t_us > t && on) high += e.t_us - since;
    on = strcmp(e.kind, "pwm_us") == 0 ? e.value > ESC_SAFE_US : e.value != 0; since = e.t_us > t ? e.t_us : t;
  }
  return on ? high + (sim_us - since) : high;
}
// time valve 1 was on between t and now, us (GPIO log)
static uint64_t btnValveHighUs(uint64_t t) {
  uint64_t high = 0, since = t; bool on = false;
  for (auto& e : pinLog) {
    if (e.pin != PIN_VALVE_1) continue;
    if (e.t_us > t && on) high += e.t_us - since;
    on = e.value != 0; since = e.t_us > t ? e.t_us : t;
  }
  return on ? high + (sim_us - since) : high;
}
static void sc_button_race() {
  // a: the supervisor has raised its cut flag and is writing its outputs; a loop pass in between reports the cut and its
  //    debounce accepts the press
  // b: the supervisor's cut is complete; the next loop pass reports it and the debounce accepts in the same pass
  for (int order : {0, 1}) {
    subCase(order ? "cut flag raised first, the next pass reports it and accepts the press: one report, hold from the cut"
                  : "loop pass reports the cut and accepts the press while the supervisor is writing its outputs: one report", [order] {
      btnEngineRunning();
      const size_t m = lines.size();
      uint64_t t2 = btnSupNextTickUs(); while (t2 < sim_us + 200000) t2 += SUP_PERIOD_US;   // second LOW sample
      btnContact(t2 - 51000, t2 + 3400000);
      runUntilUs(t2 - 52000);
      sim_advance_us(t2 - 35000 - sim_us); flushOut(); loopOnce();    // the loop's first LOW read, 35 ms before t2
      simPinWriteHook = btnRaceHook; btnHookArmed = order == 0;
      sim_advance_us(t2 + 1000 - sim_us); flushOut();
      const bool hookRan = order == 0 && !btnHookArmed;
      runUntilUs(t2 + 3200000);
      const double a05 = serFirstLineUs(t2, "EV:A05");
      printf("      hook ran %d; [BUTTON] %d, EV:A03 %d, EV:A05 %d (%.1f ms after the cut)\n", (int)hookRan, countSince(m, "-> [BUTTON]"),
             countSince(m, "EV:A03"), countSince(m, "EV:A05"), a05 / 1e3);
      CHECK((order == 1 || hookRan) && countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A03") == 1, "one E-STOP report");
      CHECK(countSince(m, "EV:A05") == 1 && a05 >= 2950000 && a05 <= 3100000, "one ALL-OFF, 3 s after the press was cut");
    });
  }
  // c: the loop reports the pending cut inside the supervisor's next tick, which finds fuel still on and cuts again
  subCase("loop reports the first cut while the supervisor is cutting again in its next tick: one report, hold from a cut", [] {
    btnEngineRunning();
    const size_t m = lines.size(); const uint64_t s0 = sim_us;
    uint64_t t1 = btnSupNextTickUs(); while (t1 < s0 + 100000) t1 += SUP_PERIOD_US;
    btnContact(t1 - 10000, t1 + 3400000);
    stallMs((uint32_t)((t1 + 90000 - sim_us) / 1000));               // LOW samples at t1 and t1 + 50 ms: cut, flag pending
    simPinWriteHook = btnRaceHook; btnHookArmed = true;
    sim_advance_us(t1 + 120000 - sim_us); flushOut();                 // the tick at t1 + 100 ms runs the loop pass inside
    const bool hookRan = !btnHookArmed;
    runUntilUs(t1 + 3300000);
    const double a05 = serFirstLineUs(t1, "EV:A05");
    printf("      hook ran %d; [BUTTON] %d, EV:A03 %d, EV:A05 %d (%.1f ms after the first LOW sample)\n", (int)hookRan,
           countSince(m, "-> [BUTTON]"), countSince(m, "EV:A03"), countSince(m, "EV:A05"), a05 / 1e3);
    CHECK(hookRan && countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A03") == 1 && !fuelOn() && !ignCmd, "one E-STOP report, outputs off");
    CHECK(countSince(m, "EV:A05") == 1 && a05 >= 3000000 && a05 <= 3150000, "one ALL-OFF, 3 s (+- one tick) after the cut");
  });
  // d: the supervisor's fuel check ran before the loop switched the commands off for the cut it was reporting, its flag is
  //    raised right after (no hook point between the two: the flag is set here as that tick sets it)
  subCase("cut flag raised again right after the loop reported the cut and switched the commands off: one report, hold from a cut", [] {
    btnEngineRunning();
    const size_t m = lines.size(); const uint64_t s0 = sim_us;
    uint64_t t1 = btnSupNextTickUs(); while (t1 < s0 + 100000) t1 += SUP_PERIOD_US;
    btnContact(t1 - 10000, t1 + 3400000);
    stallMs((uint32_t)((t1 + 90000 - sim_us) / 1000));               // LOW samples at t1 and t1 + 50 ms: cut, flag pending
    loopOnce();                                                      // the loop reports the cut; the debounce has its first LOW read
    const bool reported = countSince(m, "-> [BUTTON]") == 1 && !supBtnCut && !fuelOn() && !ignCmd;
    supBtnCutMs = millis(); supBtnHigh = false; supBtnCut = true;    // the next tick's flag, its fuel check done before that pass
    runUntilUs(t1 + 3300000);
    const double a05 = serFirstLineUs(t1, "EV:A05");
    printf("      reported by the first pass %d; [BUTTON] %d, EV:A03 %d, EV:A05 %d (%.1f ms after the first LOW sample)\n", (int)reported,
           countSince(m, "-> [BUTTON]"), countSince(m, "EV:A03"), countSince(m, "EV:A05"), a05 / 1e3);
    CHECK(reported && countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A03") == 1 && !supBtnCut && !fuelOn() && !ignCmd, "one E-STOP report, outputs off");
    CHECK(countSince(m, "EV:A05") == 1 && a05 >= 3000000 && a05 <= 3150000, "one ALL-OFF, 3 s (+- one tick) after the cut");
  });
  // the button still held after the 1.5 s E-STOP hold and fuel or the igniter commanded again: the supervisor cuts and
  // it is reported
  for (int what : {0, 1}) for (int sup : {0, 1}) {
    subCase(std::string("button held (reported by the ") + (sup ? "supervisor" : "debounce") + "), " + (what ? "igniter" : "valve1") +
            " commanded on again after the E-STOP hold: cut again and reported", [what, sup] {
      btnEngineRunning();
      const int pin = what ? PIN_IGN : PIN_VALVE_1;
      const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
      btnContact(p, p + 4000000);
      if (sup) stallMs(400);                                       // reported at the stall end, E-STOP hold from there
      runUntilUs(p + (sup ? 400000 : 0) + 1700000);
      const int rep1 = countSince(m, "-> [BUTTON]");
      cmd(what ? "ign on" : "valve1 on");
      const uint64_t on = sim_us; const bool wasOn = pinState[pin] == 1;
      runMs(300);
      const double cut = serFirstPinUs(on, pin, [](long v) { return v == 0; });
      printf("      output on after the command %d; reports before %d, after %d; output LOW %.1f ms after the command; output now %d\n", (int)wasOn, rep1,
             countSince(m, "-> [BUTTON]"), cut / 1e3, pinState[pin]);
      CHECK(wasOn && rep1 == 1 && countSince(m, "-> [BUTTON]") == 2 && !fuelOn() && !ignCmd && pinState[pin] == 0 && cut >= 0 && cut <= 110000,
            "cut within two supervisor ticks and reported, stays off");
    });
  }
  // the same with the supervisor tick inside a loop pass: after the pass has handled the cut flag, before it updates the
  // outputs (the pass switches the commands off itself; the cut is still reported)
  for (int sup : {0, 1}) {
    subCase(std::string("button held (reported by the ") + (sup ? "supervisor" : "debounce") +
            "), valve1 on again, the supervisor tick falls inside a loop pass: cut and reported", [sup] {
      btnEngineRunning();
      const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
      btnContact(p, p + 4000000);
      if (sup) stallMs(400);
      runUntilUs(p + (sup ? 400000 : 0) + 1700000);
      runUntilUs(btnSupNextTickUs() + 1000);                       // just after a tick: the command is in before the next one
      const int rep1 = countSince(m, "-> [BUTTON]");
      cmd("valve1 on");
      const uint64_t on = sim_us; const bool wasOn = pinState[PIN_VALVE_1] == 1;
      const uint64_t tick = btnSupNextTickUs();
      runUntilUs(tick - loopStepUs);
      const uint64_t before = sim_us;
      simPinReadHook = btnMidPassHook; btnMidArmed = true;
      loopOnce();                                                  // the tick runs inside this pass, at updateButton()'s read
      const bool inPass = !btnMidArmed && before < tick && sim_us - before < 1000;
      simPinReadHook = btnReadHook;
      const int repPass = countSince(m, "-> [BUTTON]");
      runMs(300);
      const uint64_t cut = btnFirstValveLowUs(on);
      printf("      valve1 was on %d, tick inside the pass %d; reports before %d, after that pass %d, after 300 ms %d; valve1 LOW %.1f ms after the command\n",
             (int)wasOn, (int)inPass, rep1, repPass, countSince(m, "-> [BUTTON]"), cut ? (cut - on) / 1e3 : -1.0);
      CHECK(wasOn && inPass && rep1 == 1 && cut && cut - on <= 60000 && !fuelOn() && pinState[PIN_VALVE_1] == 0, "fuel cut at the next supervisor tick, fuel stays off");
      CHECK(countSince(m, "-> [BUTTON]") == 2 && countSince(m, "EV:A0") == 2 && !supBtnForced, "the cut is reported (%d [BUTTON] lines)", countSince(m, "-> [BUTTON]"));
    });
  }
  // the same with the supervisor tick at the serial read of a pass that handles a command writing the outputs (the
  // pending cut switches the commands off there; the debounce does not report in that pass)
  for (int sup : {0, 1}) {
    subCase(std::string("button held (reported by the ") + (sup ? "supervisor" : "debounce") +
            "), valve1 on again, the supervisor tick falls inside a loop pass before it handles 'starter 1250': cut and reported", [sup] {
      btnEngineRunning();
      const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
      btnContact(p, p + 4000000);
      if (sup) stallMs(400);
      runUntilUs(p + (sup ? 400000 : 0) + 1700000);
      runUntilUs(btnSupNextTickUs() + 1000);
      const int rep1 = countSince(m, "-> [BUTTON]");
      cmd("valve1 on");
      const uint64_t on = sim_us; const bool wasOn = pinState[PIN_VALVE_1] == 1;
      const uint64_t tick = btnSupNextTickUs();
      runUntilUs(tick - loopStepUs);
      sendRaw("starter 1250");
      simSerAvailHook = btnSerHook; btnSerArmed = true;
      loopOnce();                                                  // the tick at the pass's first Serial.available(), then the command
      const bool inPass = !btnSerArmed && sim_us > tick && sim_us - tick < 1000; btnSerArmed = false;
      simSerAvailHook = nullptr;
      const bool handled = countSince(m, "STARTER=1250") == 1; const int repPass = countSince(m, "-> [BUTTON]");
      runMs(300);
      const uint64_t cut = btnFirstValveLowUs(on);
      printf("      valve1 was on %d, tick inside the pass %d, command handled %d; reports before %d, after that pass %d, after 300 ms %d; valve1 LOW %.1f ms after the command\n",
             (int)wasOn, (int)inPass, (int)handled, rep1, repPass, countSince(m, "-> [BUTTON]"), cut ? (cut - on) / 1e3 : -1.0);
      CHECK(wasOn && inPass && handled && rep1 == 1 && repPass == 1 && cut && cut - on <= 60000 && !fuelOn() && pinState[PIN_VALVE_1] == 0,
            "fuel cut at the next supervisor tick, fuel stays off");
      CHECK(countSince(m, "-> [BUTTON]") == 2 && countSince(m, "EV:A0") == 2 && !supBtnForced, "the cut is reported (%d [BUTTON] lines)", countSince(m, "-> [BUTTON]"));
    });
  }
  subCase("button held since a supervisor report, after its ALL-OFF: esccal start is cancelled by the next supervisor tick (inside a loop pass) and reported", [] {
    btnEngineRunning();
    const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
    btnContact(p, p + 9000000);
    stallMs(400);
    runUntilUs(p + 400000 + 3000000 + 1700000);                    // E-STOP report, ALL-OFF 3 s after the cut, its hold over
    runUntilUs(btnSupNextTickUs() + 1000);
    const int rep1 = countSince(m, "-> [BUTTON]"), a05 = countSince(m, "EV:A05");
    cmd("esccal start");
    const bool cal = escCalActive && dutyToUs(ledcDuty[PIN_ESC_PUMP]) == 2000 && dutyToUs(ledcDuty[PIN_ESC_START]) == 2000;
    const uint64_t tick = btnSupNextTickUs();
    runUntilUs(tick - loopStepUs);
    const uint64_t before = sim_us;
    simPinReadHook = btnMidPassHook; btnMidArmed = true;
    loopOnce();
    const bool inPass = !btnMidArmed && before < tick && sim_us - before < 1000;
    simPinReadHook = btnReadHook;
    loopOnce();                                                    // the next pass reports the cut (before any further tick)
    const int repNext = countSince(m, "-> [BUTTON]"); const bool calNext = escCalActive;
    runMs(200);
    printf("      calibration started %d, tick inside the pass %d; reports before %d, one pass later %d (calibration active %d), after 200 ms %d; pump %ld us, starter %ld us\n",
           (int)cal, (int)inPass, rep1, repNext, (int)calNext, countSince(m, "-> [BUTTON]"), dutyToUs(ledcDuty[PIN_ESC_PUMP]), dutyToUs(ledcDuty[PIN_ESC_START]));
    CHECK(rep1 == 1 && a05 == 1 && cal && inPass, "one E-STOP report and one ALL-OFF before; calibration started with the button still held");
    CHECK(repNext == 2 && !calNext, "calibration cancelled and reported by the pass after the tick");
    CHECK(!escCalActive && dutyToUs(ledcDuty[PIN_ESC_PUMP]) == ESC_SAFE_US && dutyToUs(ledcDuty[PIN_ESC_START]) <= PURGE_STARTER_US && purgeActive &&
          countSince(m, "-> [BUTTON]") == 2 && !supBtnForced, "one report: pump ESC at the safe value, starter back under the cooling purge");
  });
  // the same with the supervisor tick between two loop passes (cut flag pending, no switch-off by applyOutputs() yet)
  subCase("button held since a supervisor report, after its ALL-OFF: esccal start is cancelled by the next supervisor tick (between two loop passes) and reported", [] {
    btnEngineRunning();
    const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
    btnContact(p, p + 9000000);
    stallMs(400);
    runUntilUs(p + 400000 + 3000000 + 1700000);                    // E-STOP report, ALL-OFF 3 s after the cut, its hold over
    runUntilUs(btnSupNextTickUs() + 1000);
    const int rep1 = countSince(m, "-> [BUTTON]"), a05 = countSince(m, "EV:A05");
    cmd("esccal start");
    const bool cal = escCalActive && dutyToUs(ledcDuty[PIN_ESC_PUMP]) == 2000 && dutyToUs(ledcDuty[PIN_ESC_START]) == 2000;
    const uint64_t tick = btnSupNextTickUs();
    runUntilUs(tick - 100); sim_advance_us(500); flushOut();      // the tick runs between two passes
    const bool between = supBtnCut && !supBtnForced && escCalActive && btnSupNextTickUs() > tick;
    loopOnce();                                                    // the next pass reports the cut
    const int repNext = countSince(m, "-> [BUTTON]"); const bool calNext = escCalActive;
    const long pumpNext = dutyToUs(ledcDuty[PIN_ESC_PUMP]), startNext = dutyToUs(ledcDuty[PIN_ESC_START]);
    runMs(200);
    printf("      calibration started %d, tick between two passes %d; reports before %d, one pass later %d (calibration active %d, pump %ld us, starter %ld us), after 200 ms %d\n",
           (int)cal, (int)between, rep1, repNext, (int)calNext, pumpNext, startNext, countSince(m, "-> [BUTTON]"));
    CHECK(rep1 == 1 && a05 == 1 && cal && between, "one E-STOP report and one ALL-OFF before; calibration started with the button still held, cut flag pending");
    CHECK(repNext == 2 && !calNext && pumpNext == ESC_SAFE_US && startNext == ESC_SAFE_US,
          "calibration cancelled and reported by the pass after the tick, pump and starter ESC at the safe value");
    CHECK(!escCalActive && dutyToUs(ledcDuty[PIN_ESC_PUMP]) == ESC_SAFE_US && countSince(m, "-> [BUTTON]") == 2 && !supBtnForced, "one report for that cut");
  });
  // the supervisor cuts inside the pass in which the debounce accepts the press (which reports it); the next pass comes late
  for (int late : {300, 1000}) {
    subCase("supervisor cut inside the pass in which the debounce accepts the press, next pass " + std::to_string(late) + " ms later: one report", [late] {
      btnEngineRunning();
      uint64_t t0 = btnSupNextTickUs(); while (t0 < sim_us + 150000) t0 += SUP_PERIOD_US;
      const uint64_t p = t0 - 20000;                               // LOW samples at t0 and t0 + 50 ms
      btnContact(p, p + 3500000);
      runUntilUs(p - 1000);
      sim_advance_us(t0 + 19500 - sim_us); flushOut();
      const size_t m = lines.size();
      loopOnce();                                                  // the loop's first LOW read, 30.5 ms before the second sample
      while (sim_us + 1000 < t0 + 46500) { sim_advance_us(1000); loopOnce(); }
      sim_advance_us(t0 + 50000 - 120 - sim_us);
      const bool fuelWas = fuelOn();
      simPinReadHook = btnMidPassHook; btnMidArmed = true;
      loopOnce();                                                  // the tick cuts at updateButton()'s read; the debounce accepts and reports
      const bool inPass = !btnMidArmed; btnMidArmed = false;
      simPinReadHook = btnReadHook;
      const int repPass = countSince(m, "-> [BUTTON]"); const bool pending = supBtnCut;
      stallMs((uint32_t)late);
      runMs(300);
      printf("      fuel on before %d, tick inside the pass %d, cut flag pending after it %d; reports after that pass %d, after the late pass %d, EV:A0 %d\n",
             (int)fuelWas, (int)inPass, (int)pending, repPass, countSince(m, "-> [BUTTON]"), countSince(m, "EV:A0"));
      CHECK(fuelWas && inPass && pending && repPass == 1, "cut by the supervisor and reported by the debounce in one pass, cut flag pending");
      CHECK(countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A0") == 1 && !fuelOn() && !supBtnCut, "one E-STOP report for the press (%d)", countSince(m, "-> [BUTTON]"));
    });
  }
  // the supervisor's second LOW sample falls inside the pass in which the debounce accepts the press, before that pass
  // handles a command that writes the outputs (the pending cut switches the commands off there); the debounce reports
  struct BtnCmd { const char* cmd; const char* reply; };
  const BtnCmd btnCmds[] = {{"starter 1250", "STARTER=1250"}, {"pump 1350", "PUMP=1350"}, {"valve2 on", "VALVE2 ON"}, {"ign off", "IGN OFF"},
                            {"valve1 off", "EV:A02"}, {"starter off", "STARTER OFF"}, {"pump 1300", "PUMP=1300"}};
  for (const BtnCmd& bc : btnCmds) {
    subCase(std::string("supervisor cut inside the pass in which the debounce accepts the press, before that pass handles '") + bc.cmd +
            "': one report, ALL-OFF 3 s after the cut", [bc] {
      btnEngineRunning();
      uint64_t t1 = btnSupNextTickUs(); while (t1 < sim_us + 150000) t1 += SUP_PERIOD_US;
      const uint64_t t2 = t1 + SUP_PERIOD_US;                      // LOW samples at t1 and t2 (the cut)
      btnContact(t1 - 5000, t1 + 3495000);
      runUntilUs(t1 - 6000);
      sim_advance_us(t2 - 30500 - sim_us); flushOut();             // loop blocked over the first LOW sample
      auto estopRows = [] { return sdEventsContaining("CAUSE=BUTTON") - sdEventsContaining("ALL_OFF|CAUSE=BUTTON"); };   // SD rows of E-STOP events
      const size_t m = lines.size(); const int r0 = estopRows();
      loopOnce();                                                  // the loop's first LOW read, 30.5 ms before t2
      sim_advance_us(t2 - 120 - sim_us); flushOut();
      const bool fuelWas = fuelOn() && ignCmd;
      sendRaw(bc.cmd);
      simSerAvailHook = btnSerHook; btnSerArmed = true;
      loopOnce();                                                  // tick at the pass's first Serial.available(), then the command, then the debounce accepts
      const bool inPass = !btnSerArmed && sim_us > t2 && sim_us - t2 < 1000; btnSerArmed = false;
      simSerAvailHook = nullptr;
      const int repPass = countSince(m, "-> [BUTTON]"); const bool pending = supBtnCut, handled = countSince(m, bc.reply) == 1;
      runUntilUs(t2 + 3300000);
      const double a05 = serFirstLineUs(t2, "EV:A05");
      const int rep = countSince(m, "-> [BUTTON]"), ev = countSince(m, "EV:A03") + countSince(m, "EV:A04"), a02 = countSince(m, "EV:A02");
      const int rows = estopRows() - r0;
      printf("      fuel on before %d, tick inside the pass %d, command handled %d, cut flag pending after it %d; reports after that pass %d, in all %d; EV:A03/A04 %d, EV:A02 %d, BUTTON rows %d; EV:A05 %d (%.1f ms after the cut)\n",
             (int)fuelWas, (int)inPass, (int)handled, (int)pending, repPass, rep, ev, a02, rows, countSince(m, "EV:A05"), a05 / 1e3);
      CHECK(fuelWas && inPass && handled && pending && repPass == 1, "cut by the supervisor before the command, press accepted and reported by the debounce in that pass, cut flag pending");
      CHECK(rep == 1 && ev == 1 && rows == 1 && a02 == (strcmp(bc.cmd, "valve1 off") == 0 ? 1 : 0) && !fuelOn() && !ignCmd && !supBtnCut && !supBtnForced,
            "one E-STOP report for the press (%d [BUTTON] lines, %d EV:A03/A04)", rep, ev);
      CHECK(countSince(m, "EV:A05") == 1 && a05 >= 2950000 && a05 <= 3100000, "one ALL-OFF, 3 s after the cut (%.1f ms)", a05 / 1e3);
    });
  }
  // the two cores write the outputs in every order: the supervisor tick falls inside applyOutputs() (after its look at
  // the cut flags, before its valve writes), or a whole loop pass runs while the supervisor is writing its outputs. The
  // outputs end off: the button is released and the loop stalled right after, so nothing else would switch them off.
  for (int where : {0, 1}) for (int sup : {0, 1}) {
    subCase(std::string("button held (reported by the ") + (sup ? "supervisor" : "debounce") + "), valve1 on again, " +
            (where ? "a loop pass runs while the supervisor writes its outputs" : "the supervisor tick falls inside applyOutputs()") +
            ", button released, loop stalled 700 ms: valve 1 stays off", [where, sup] {
      btnEngineRunning();
      const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
      btnContact(p, p + 9000000);
      if (sup) stallMs(400);
      runUntilUs(p + (sup ? 400000 : 0) + 1700000);
      runUntilUs(btnSupNextTickUs() + 1000);
      const int rep1 = countSince(m, "-> [BUTTON]");
      cmd("valve1 on");
      const uint64_t on = sim_us; const bool wasOn = pinState[PIN_VALVE_1] == 1;
      const uint64_t tick = btnSupNextTickUs();
      btnTog.back() = tick + 5000;                                 // released 5 ms after that tick
      runUntilUs(tick - loopStepUs);
      const uint64_t before = sim_us;
      if (where) { simPinWriteHook = btnRaceHook; btnHookArmed = true; sim_advance_us(tick + 300 - sim_us); flushOut(); }
      else { simPinWriteHook = btnApplyHook; btnApplyArmed = true; loopOnce(); }
      const bool hookRan = !btnHookArmed && !btnApplyArmed && before < tick && sim_us - before < 1000; btnHookArmed = btnApplyArmed = false;
      simPinWriteHook = nullptr;
      const uint64_t cut = btnFirstValveLowUs(on);
      const int vTick = pinState[PIN_VALVE_1]; const bool pending = supBtnCut;
      stallMs(700);
      const int vStall = pinState[PIN_VALVE_1]; const uint64_t highUs = cut ? btnValveHighUs(cut) : 0;
      runMs(300);
      printf("      valve1 was on %d, hook ran %d, cut flag pending %d; valve1 after the tick %d, after the stall %d, on for %.1f ms after the cut; reports before %d, after %d\n",
             (int)wasOn, (int)hookRan, (int)pending, vTick, vStall, highUs / 1e3, rep1, countSince(m, "-> [BUTTON]"));
      CHECK(wasOn && hookRan && rep1 == 1 && cut && cut - on <= 60000, "cut by the supervisor tick with the loop writing the outputs at the same time");
      CHECK(vTick == 0 && vStall == 0 && highUs == 0, "valve 1 off after that tick and through the stall (on for %.1f ms)", highUs / 1e3);
      CHECK(countSince(m, "-> [BUTTON]") == 2 && countSince(m, "ERR:E05") == 0 && !fuelOn() && pinState[PIN_VALVE_1] == 0 && !supBtnCut && !supBtnForced,
            "the cut is reported once (%d [BUTTON] lines)", countSince(m, "-> [BUTTON]"));
    });
  }
  subCase("pump ramping, press cut by the supervisor inside applyOutputs() before its pump ESC write lands, button released, loop stalled 700 ms: pump ESC stays at the safe value", [] {
    btnEngineRunning();
    cmd("valve2 on"); cmd("pump 1500"); runMs(500);                // 1.5 s ramp, a third done
    const size_t m = lines.size();
    uint64_t t2 = btnSupNextTickUs(); while (t2 < sim_us + 200000) t2 += SUP_PERIOD_US;
    btnContact(t2 - 51000, t2 + 5000);                             // LOW samples at t2 - 50 ms and t2, released 5 ms later
    runUntilUs(t2 - 52000);
    const long pumpWas = dutyToUs(ledcDuty[PIN_ESC_PUMP]);
    const bool allOn = pinState[PIN_VALVE_1] == 1 && pinState[PIN_VALVE_2] == 1 && pinState[PIN_IGN] == 1;
    sim_advance_us(t2 - 4000 - sim_us); flushOut();                // loop blocked 48 ms: the ramp moves on, the next pass writes the pump ESC
    simPwmWriteHook = btnPwmHook; btnPwmArmed = 1;
    loopOnce();                                                    // the tick at t2 runs inside applyOutputs(), then the pump write lands
    const bool hookRan = !btnPwmArmed && sim_us > t2 && sim_us - t2 < 1000; btnPwmArmed = 0;
    simPwmWriteHook = nullptr;
    auto outs = [] { return std::to_string(pinState[PIN_VALVE_1]) + std::to_string(pinState[PIN_VALVE_2]) + std::to_string(pinState[PIN_IGN]); };
    const long pumpTick = dutyToUs(ledcDuty[PIN_ESC_PUMP]); const std::string oTick = outs(); const bool pending = supBtnCut;
    stallMs(700);
    const long pumpStall = dutyToUs(ledcDuty[PIN_ESC_PUMP]); const std::string oStall = outs();
    runMs(300);
    printf("      outputs on before %d, pump %ld us before, hook ran %d, cut flag pending %d; after the tick: pump %ld us, valve1/valve2/igniter %s; after the stall: pump %ld us, %s; reports %d\n",
           (int)allOn, pumpWas, (int)hookRan, (int)pending, pumpTick, oTick.c_str(), pumpStall, oStall.c_str(), countSince(m, "-> [BUTTON]"));
    CHECK(allOn && pumpWas > 1300 && pumpWas < 1500 && hookRan && pending, "valves and igniter on, pump mid-ramp, cut by the supervisor tick inside applyOutputs(), cut flag pending");
    CHECK(pumpTick == ESC_SAFE_US && oTick == "000" && pumpStall == ESC_SAFE_US && oStall == "000", "pump ESC safe, valves and igniter off after that pass and through the stall");
    CHECK(countSince(m, "-> [BUTTON]") == 1 && countSince(m, "ERR:E05") == 0 && !fuelOn() && !supBtnCut, "one E-STOP report once the loop runs again");
  });
  subCase("button held, pump on again, a loop pass with a new pump command runs right after the supervisor's pump ESC write, button released, loop stalled 700 ms: pump ESC stays at the safe value", [] {
    btnEngineRunning();
    cmd("set pumpramp off");                                       // a pump command acts at once
    const size_t m = lines.size(); const uint64_t p = sim_us + 10000;
    btnContact(p, p + 9000000);
    runUntilUs(p + 1700000);
    runUntilUs(btnSupNextTickUs() + 1000);
    const int rep1 = countSince(m, "-> [BUTTON]");
    cmd("valve1 on"); cmd("pump 1200");
    const long pumpWas = dutyToUs(ledcDuty[PIN_ESC_PUMP]);
    const uint64_t tick = btnSupNextTickUs();
    btnTog.back() = tick + 5000;                                   // released 5 ms after that tick
    runUntilUs(tick - loopStepUs);
    sendRaw("pump 1400");                                          // read by the next loop pass: the one inside the tick
    const size_t m2 = lines.size();
    simPwmWriteHook = btnPwmHook; btnPwmArmed = 2;
    sim_advance_us(tick + 300 - sim_us); flushOut();
    const bool hookRan = !btnPwmArmed; btnPwmArmed = 0;
    simPwmWriteHook = nullptr;
    const long pumpTick = dutyToUs(ledcDuty[PIN_ESC_PUMP]);
    stallMs(700);
    const long pumpStall = dutyToUs(ledcDuty[PIN_ESC_PUMP]);
    runMs(300);
    printf("      pump %ld us before, hook ran %d; pump after the tick %ld us, after the stall %ld us; reports before %d, after %d; pump command read inside the tick: %s\n",
           pumpWas, (int)hookRan, pumpTick, pumpStall, rep1, countSince(m, "-> [BUTTON]"), countSince(m2, "PUMP=1400") ? "accepted" : "refused");
    CHECK(rep1 == 1 && pumpWas == 1200 && hookRan, "pump on again with the button held, loop pass inside the supervisor's cut");
    CHECK(pumpTick == ESC_SAFE_US && pumpStall == ESC_SAFE_US, "pump ESC at the safe value after that tick and through the stall (%ld / %ld us)", pumpTick, pumpStall);
    CHECK(countSince(m, "-> [BUTTON]") == 2 && countSince(m, "ERR:E05") == 0 && !fuelOn() && !supBtnCut, "the cut is reported once (%d [BUTTON] lines)", countSince(m, "-> [BUTTON]"));
  });
  subCase("loop pass blocked 0.85 s, the supervisor's stall cut falls inside its applyOutputs(): valve 1 stays off, E05", [] {
    btnEngineRunning();
    const size_t m = lines.size();
    runUntilUs(btnSupNextTickUs() + 1000);
    const bool wasOn = pinState[PIN_VALVE_1] == 1 && fuelOn();
    const uint64_t t0 = sim_us; uint64_t tick = btnSupNextTickUs(); while (tick < t0 + (uint64_t)(SUP_STALL_MS + 2) * 1000) tick += SUP_PERIOD_US;
    simPinReadHook = btnMidPassHook; btnMidUntilUs = tick - 500; btnMidArmed = true;   // blocked at updateButton()'s read until 0.5 ms before that tick
    simPinWriteHook = btnApplyHook; btnApplyArmed = true;
    loopOnce();
    const uint64_t passUs = sim_us - t0;
    const bool inPass = !btnMidArmed && !btnApplyArmed && sim_us > tick && sim_us - tick < 1000; btnMidArmed = btnApplyArmed = false; btnMidUntilUs = 0;
    simPinReadHook = nullptr; simPinWriteHook = nullptr;
    const uint64_t cut = btnFirstValveLowUs(t0);
    const int vPass = pinState[PIN_VALVE_1]; const bool trip = supTrip;
    stallMs(40);                                                   // less than one supervisor period: no further tick
    const int vStall = pinState[PIN_VALVE_1]; const uint64_t highUs = cut ? btnValveHighUs(cut) : 0;
    runMs(300);
    printf("      valve1 was on %d, pass blocked %.1f ms with the stall cut inside applyOutputs() %d, trip flag %d; valve1 after the pass %d, 40 ms later %d, on for %.1f ms after the cut; E05 %d\n",
           (int)wasOn, passUs / 1e3, (int)inPass, (int)trip, vPass, vStall, highUs / 1e3, countSince(m, "ERR:E05"));
    CHECK(wasOn && inPass && trip && cut, "stall cut by the supervisor tick inside applyOutputs(), trip flag pending");
    CHECK(vPass == 0 && vStall == 0 && highUs == 0, "valve 1 off after that pass (on for %.1f ms)", highUs / 1e3);
    CHECK(countSince(m, "ERR:E05") == 1 && !fuelOn() && pinState[PIN_VALVE_1] == 0, "E05 once the loop runs again");
  });
  // stall cut (button not pressed) with a whole loop pass inside the supervisor's cut: the trip flag is raised before the
  // supervisor's output writes, so that pass completes the stop; nothing switches the outputs on during the next stall
  subCase("loop stalled 820 ms with fuel on, a loop pass runs while the supervisor writes its stall cut, loop stalled 700 ms: valves, igniter and pump ESC stay off, one E05", [] {
    btnEngineRunning();
    const size_t m = lines.size();
    uint64_t tick = btnSupNextTickUs(); while (tick < sim_us + 900000) tick += SUP_PERIOD_US;
    sim_advance_us(tick - 820000 - sim_us); runMs(1);              // the last loop beat about 819 ms before that tick
    sim_advance_us(tick - 100 - sim_us); flushOut();
    const bool wasOn = fuelOn() && ignCmd && pinState[PIN_VALVE_1] == 1 && pinState[PIN_IGN] == 1 && btnStable == HIGH && !supTrip;
    simPinWriteHook = btnRaceHook; btnHookArmed = true;
    sim_advance_us(400); flushOut();                               // the stall tick runs one loop pass at its valve 1 write
    const bool hookRan = !btnHookArmed; btnHookArmed = false;
    simPinWriteHook = nullptr;
    const uint64_t w = sim_us;
    stallMs(700);
    const uint64_t v1 = btnOutOnUs(PIN_VALVE_1, w), v2 = btnOutOnUs(PIN_VALVE_2, w), ig = btnOutOnUs(PIN_IGN, w), pu = btnOutOnUs(PIN_ESC_PUMP, w);
    const long pumpUsNow = dutyToUs(ledcDuty[PIN_ESC_PUMP]);
    runMs(300);
    printf("      fuel and igniter on before %d, hook ran %d; on during the following 700 ms stall: valve1 %.1f ms, valve2 %.1f ms, igniter %.1f ms, pump ESC %.1f ms (now %ld us); E05 %d, [BUTTON] %d\n",
           (int)wasOn, (int)hookRan, v1 / 1e3, v2 / 1e3, ig / 1e3, pu / 1e3, pumpUsNow, countSince(m, "ERR:E05"), countSince(m, "-> [BUTTON]"));
    CHECK(wasOn && hookRan, "stall cut by the supervisor tick with a loop pass inside it");
    CHECK(v1 == 0 && v2 == 0 && ig == 0 && pu == 0 && pumpUsNow == ESC_SAFE_US, "valve 1, valve 2, igniter off and pump ESC at the safe value through the stall");
    CHECK(countSince(m, "ERR:E05") == 1 && countSince(m, "-> [BUTTON]") == 0 && !fuelOn() && !ignCmd && !supTrip, "one E05");
  });
}

// ---- interference on the button input ----
// loop stalled for 700 ms of every 2 s (the running part keeps the EGT confirmed)
static void btnStalledRun(uint32_t totalMs) { for (uint32_t t = 0; t < totalMs; t += 2000) { stallMs(700); runMs(1300); } }
static void sc_button_interference() {
  struct P { double period, low; };
  for (P p : {P{500.01, 50}, P{9990.0, 200}, P{10010.0, 100}}) {
    char tag[96]; snprintf(tag, sizeof(tag), "loop stalled 700 ms of every 2 s, 20 s of LOW pulses %.2f / %.0f us: no cut", p.period, p.low);
    subCase(tag, [p] {
      btnEngineRunning();
      const size_t m = lines.size();
      btnSpikes(p.period, p.low, (double)sim_us + 1000, (double)sim_us + 1000 + 20e6);
      btnStalledRun(20000);
      CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && countSince(m, "EV:A0") == 0 && countSince(m, "-> [BUTTON]") == 0 && countSince(m, "ERR:E05") == 0,
            "fuel stays on, no E-STOP (%d EV:A0)", countSince(m, "EV:A0"));
    });
  }
  // Spike trains (motor PWM range, LOW duty 10 %) at 20 start phases, 200 supervisor ticks each: no sample may read LOW.
  // LOW samples counted through the supervisor's own counter, 1 ms after every tick. (With evenly spaced reads,
  // 0 / 60 / 120 / 180 us, the 30 us train puts a spike on all four reads: LOW samples.)
  subCase("spike trains 20.8 .. 1000 us, LOW 10 %, 20 phases x 200 ticks each: no LOW sample", [] {
    boot(); runMs(200);
    static int lowSamples = 0, probes = 0; static SimTimer* pt = nullptr;
    esp_timer_create_args_t a = {}; a.name = "btn_probe";
    a.callback = [](void*) { probes++; if (supBtnLow > 0) lowSamples++; };
    esp_timer_create(&a, &pt); esp_timer_start_periodic(pt, SUP_PERIOD_US); pt->next_us = btnSupNextTickUs() + 1000;
    int total = 0;
    for (double per : {20.8, 25.0, 30.0, 31.25, 33.33, 41.67, 50.0, 62.5, 83.33, 100.0, 125.0, 1000.0}) {
      const int before = lowSamples;
      for (int j = 0; j < 20; j++) {
        const double t0 = (double)btnSupNextTickUs() + j * per / 20.0;
        btnSpikes(per, per * 0.1, t0, t0 + 10.05e6);
        for (int k = 0; k < 3; k++) { stallMs(3350); runMs(1); }   // 201 ticks; the loop pass feeds the task WDT
      }
      if (lowSamples > before) printf("      period %.2f us: %d LOW samples\n", per, lowSamples - before);
      total += lowSamples - before;
    }
    btnSpP = 0;
    printf("      %d probes, %d LOW samples\n", probes, total);
    CHECK(probes >= 12 * 20 * 200 && total == 0, "no supervisor sample reads LOW (%d)", total);
  });
}
// Accepted residual: interference that holds the line LOW over two consecutive samples (here 500 us LOW every 9970 us,
// in step with the 50 ms tick) is a press for the supervisor and may stop the engine. Pinned: one report per cut, no
// ALL-OFF, the purge it armed keeps running, nothing energised.
static void sc_button_residual() {
  for (int stalled : {0, 1}) {
    subCase(std::string("residual: 20 s of 9970 / 500 us LOW pulses, loop ") + (stalled ? "stalled 700 ms of every 2 s" : "running"), [stalled] {
      btnEngineRunning();
      const size_t m = lines.size();
      btnSpikes(9970.0, 500, (double)sim_us + 1000, (double)sim_us + 1000 + 20e6);
      if (stalled) btnStalledRun(20000); else runMs(20000);
      const uint64_t cut = btnFirstValveLowUs(sim_us - 20000000);
      printf("      %s; [BUTTON] %d, EV:A03 %d, EV:A05 %d, purge %d, starter %d\n", cut ? "stopped" : "not stopped", countSince(m, "-> [BUTTON]"),
             countSince(m, "EV:A03"), countSince(m, "EV:A05"), (int)purgeActive, startTargetUs);
      if (cut) CHECK(countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A03") == 1 && countSince(m, "EV:A05") == 0 && purgeActive &&
                     startTargetUs == PURGE_STARTER_US && !fuelOn() && !ignCmd && fuelPadsOff(), "one E-STOP with purge, no ALL-OFF, nothing energised");
      else CHECK(fuelOn() && countSince(m, "EV:A0") == 0, "not stopped: fuel on, no report");
    });
  }
}
