// =============================== RPM measurement (RpmV2.h) and speed protection ===============================
// Included by harness.cpp after scenarios_egt.inc (uses the helpers of harness.cpp and scenarios_cmd.inc). The firmware's
// real CHANGE ISR (rpmIsr) is driven by the pin model of harness.cpp: shaft pulses (true RPM, ppr, duty, loss, shape)
// XOR asynchronous noise glitches; the ISR reads the level from GPIO_IN1_REG. Every scenario runs in its own process.

// ---- engine model: the true shaft RPM moves linearly toward a target at a rate (history kept for the checks) ----
struct EngSeg { double t0, v0, tgt, rate; };
static std::vector<EngSeg> engSegs = {{0, 0, 0, 1}};
static bool engGap = false;                                   // sensor unplugged / dropout: no pulses
static double engSegAt(const EngSeg& s, double t) {
  const double st = s.rate * std::max(0.0, t - s.t0), d = s.tgt - s.v0;
  return fabs(d) <= st ? s.tgt : s.v0 + (d > 0 ? st : -st);
}
static double engAt(double t) {
  for (size_t i = engSegs.size(); i-- > 0;) if (engSegs[i].t0 <= t) return engSegAt(engSegs[i], t);
  return engSegs[0].v0;
}
static double engNow() { return engAt(sim_us / 1e6); }
static void engTo(double tgt, double rate = 1e12) { const double t = sim_us / 1e6; engSegs.push_back({t, engAt(t), tgt, rate}); }
static void engUse() { rpmFn = [](double t) { return engGap ? 0.0 : engAt(t); }; }
static void runUntil(const std::function<bool()>& c, uint32_t maxMs) { for (uint32_t i = 0; i < maxMs && !c(); i += 1) runMs(1); }
static void engWait(uint32_t maxMs = 60000) { runUntil([] { return engNow() == engSegs.back().tgt; }, maxMs); }
// truth range over [t - lagS, t]
static void engRange(double t, double lagS, double& lo, double& hi) {
  lo = 1e300; hi = -1e300;
  for (int i = 0; i <= 50; i++) { const double v = engAt(t - lagS * i / 50.0); lo = std::min(lo, v); hi = std::max(hi, v); }
}
static long wl(const std::string& w, const char* k) { return atol(webField(w, k).c_str()); }
static bool within(double v, double truth, double tol) { return fabs(v - truth) <= tol * truth; }

// Normal start on the bench model: starter 1300 spins the shaft 0 -> 6000 RPM (acquired low = trusted), valve1 + pump +
// igniter (rotation proven by the starter), light-off: the shaft accelerates at `rate` to `to`, starter off above
// 20000 RPM, then 1 s steady.
static void engStart(double to, double rate = 20000, int pump = 1300) {
  engUse(); waitEgtOk();
  cmd("starter 1300"); engTo(std::min(6000.0, to), 6000); runMs(1500);
  cmd("valve1 on"); cmd("pump " + std::to_string(pump)); cmd("ign on");
  engTo(to, rate);
  runUntil([] { return engNow() >= 20000 || engNow() == engSegs.back().tgt; }, 30000);
  cmd("starter off");
  engWait(); runMs(1000);
}
// time (s) until VALID within tol of the truth, -1 if not within maxMs
static double timeToValid(double tol, uint32_t maxMs) {
  const uint64_t t0 = sim_us;
  for (uint32_t i = 0; i <= maxMs; i++) {
    if (rpmV2.state() == RpmV2::VALID && within(rpmV2.rpm(), engNow(), tol)) return (sim_us - t0) / 1e6;
    runMs(1);
  }
  return -1;
}
// WEB_DATA frames since m with SIG=OK: RPM within tol of the truth range over the last lagS (age of the value: 100 ms
// evaluation period + measurement window). Returns the number checked; bad / worst error reported.
struct TelCheck { int n = 0, bad = 0; double worst = 0; std::string first; };
static TelCheck telemetryVsTruth(size_t m, double tol, double lagS) {
  TelCheck c;
  for (size_t i = m; i < lines.size(); i++) {
    const std::string& w = lines[i].s;
    if (!starts(w, "WEB_DATA|") || webField(w, "SIG") != "OK") continue;
    double lo, hi; engRange(lines[i].t_us / 1e6, lagS, lo, hi);
    const double r = (double)wl(w, "RPM");
    const double err = r < lo ? (lo - r) / lo : (r > hi ? (r - hi) / hi : 0.0);
    c.n++; c.worst = std::max(c.worst, err);
    if (err > tol) { if (!c.bad) { char b[160]; snprintf(b, sizeof b, "t=%.3f RPM=%.0f truth %.0f..%.0f", lines[i].t_us / 1e6, r, lo, hi); c.first = b; } c.bad++; }
  }
  return c;
}
// white-box sampler: calls f every `everyMs` while running ms
static void sampleRun(uint32_t ms, uint32_t everyMs, const std::function<void()>& f) {
  for (uint32_t t = 0; t < ms; t += everyMs) { runMs(everyMs); f(); }
}

// ---- lock-at-0 regressions of the old pipeline: rpmreset / loadcfg / dropouts ----
static void sc_rpm_lock0() {
  for (double v : {60000.0, 120000.0}) {
    const std::string tag = std::to_string((int)v);
    subCase("rpmreset + loadcfg at " + tag + " (engine not live, shaft turning)", [v] {
      boot(); engStart(v);
      size_t m = lines.size(); cmd("rpmreset");
      CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|rpmreset"), "rpmreset refused while live");
      // white-box: what rpmreset / loadcfg do, called while running on fuel: VALID kept
      rpmResetStats(); rpmApplyConfig();
      int lost = 0; sampleRun(1000, 10, [&] { if (rpmV2.state() != RpmV2::VALID || !within(rpmV2.rpm(), v, 0.02)) lost++; });
      CHECK(lost == 0 && tripCode == 0, "statistics reset + config re-apply on a running engine: VALID throughout (%d bad samples)", lost);
      cmd("pump off"); cmd("ign off"); cmd("valve1 off");   // engine not live; the shaft keeps turning (flat coast model)
      runUntil([] { return !engineLive(); }, 5000); runMs(100);
      CHECK(!engineLive() && rpmV2.state() == RpmV2::VALID, "not live, shaft measured");
      m = lines.size(); cmd("rpmreset");
      double t1 = timeToValid(0.02, 500);
      CHECK(hasLine(m, "RPM stats reset.") && t1 >= 0 && t1 <= 0.5, "rpmreset: VALID within 0.5 s (%.3f s)", t1);
      lost = 0; sampleRun(1000, 10, [&] { if (rpmV2.state() != RpmV2::VALID) lost++; });
      CHECK(lost == 0, "rpmreset never drops the measurement (%d)", lost);
      sdFiles["/ECUCFG.TXT"] = "ppr=1\nrpmfilter=40\nrpmedge=rising\nmaxrpm=160000\n";
      m = lines.size(); cmd("loadcfg");
      double t2 = timeToValid(0.02, 500);
      CHECK(hasLine(m, "Config reloaded.") && t2 >= 0 && t2 <= 0.5, "loadcfg (same sensor setup): VALID within 0.5 s (%.3f s)", t2);
      sdFiles["/ECUCFG.TXT"] = "rpmedge=falling\n";      // structural change: measurement reset
      m = lines.size(); cmd("loadcfg");
      double t3 = timeToValid(0.02, 500);
      CHECK(hasLine(m, "Config reloaded.") && rpmEdgeMode == FALLING && t3 >= 0 && t3 <= 0.5, "loadcfg with a new edge (reset): re-acquired within 0.5 s (%.3f s)", t3);
      m = lines.size(); cmd("set rpmedge rising");
      double t4 = timeToValid(0.02, 500);
      CHECK(hasLine(m, "rpmEdge=RISING") && t4 >= 0 && t4 <= 0.5, "set rpmedge (reset): re-acquired within 0.5 s (%.3f s)", t4);
      m = lines.size(); cmd("set rpmfilter 60");
      double t5 = timeToValid(0.02, 500);
      CHECK(hasLine(m, "rpmFilterUs=60") && t5 == 0, "set rpmfilter keeps the measurement (%.3f s)", t5);
      runMs(600);
      CHECK(webField(lastWebData(), "SIG") == "OK" && within(wl(lastWebData(), "RPM"), v, 0.02), "telemetry SIG=OK RPM=%ld", wl(lastWebData(), "RPM"));
    });
    for (int gapMs : {300, 1000}) {
      subCase("dropout " + std::to_string(gapMs) + " ms at " + tag + " with fuel on", [v, gapMs] {
        boot(); engStart(v); runMs(1500);
        CHECK(rpmV2.engineQualified() && rpmV2.trusted(), "qualified (E07 armed) before the dropout");
        size_t m = lines.size();
        engGap = true; runMs(gapMs); engGap = false;
        double t = timeToValid(0.02, 500);
        CHECK(t >= 0 && t <= 0.5, "VALID again within 0.5 s of the return (%.3f s)", t);
        CHECK(rpmV2.trusted() && rpmV2.engineQualified(), "still trusted and qualified after the re-lock");
        runMs(3000);
        CHECK(tripCode == 0 && countSince(m, "ERR:") == 0 && countSince(m, "EV:W07") == 0, "no trip, no W07");
        TelCheck c = telemetryVsTruth(m, 0.02, 0.15);
        CHECK(c.bad == 0, "telemetry SIG=OK within 2 %% (%d frames, %s)", c.n, c.first.c_str());
      });
    }
  }
}

// ---- E06 reachable for the legal limits at ppr 1 and 2; no trip 3 % below ----
static void sc_rpm_e06_limits() {
  for (int lim : {60000, 152000, 160000, 250000}) for (int ppr : {1, 2}) {
    subCase("limit " + std::to_string(lim) + " ppr " + std::to_string(ppr), [lim, ppr] {
      boot();
      cmd("set maxrpm " + std::to_string(lim)); cmd("set ppr " + std::to_string(ppr)); simPpr = ppr;
      engStart(0.90 * lim);
      size_t m = lines.size();
      engTo(0.97 * lim, 10000); engWait(); runMs(5000);
      CHECK(tripCode == 0 && countSince(m, "ERR:E06") == 0 && rpmV2.state() == RpmV2::VALID && within(rpmV2.rpm(), 0.97 * lim, 0.01),
            "steady 97 %% of the limit: no trip (RPM %.0f)", rpmV2.rpm());
      engTo(1.2 * lim, 10000);
      runUntil([] { return tripCode != 0; }, 10000);
      auto e = since(m, "ERR:E06|");
      std::smatch sm; std::regex fmt("ERR:E06\\|RPM=([0-9]+)\\|LIMIT=" + std::to_string(lim));
      const bool f = e.size() == 1 && std::regex_match(e[0].s, sm, fmt);
      const double truth = e.empty() ? 0 : engAt(e[0].t_us / 1e6);
      CHECK(f && atol(sm[1].str().c_str()) >= lim && atol(sm[1].str().c_str()) <= 1.05 * lim, "one ERR:E06 line '%s'", e.empty() ? "" : e[0].s.c_str());
      CHECK(truth >= lim && truth <= 1.03 * lim, "tripped at a true %.0f (limit %d, 10k RPM/s)", truth, lim);
      CHECK(tripCode == 6 && fuelPadsOff(), "fuel cut, TRIP latched");
    });
  }
}

// ---- E06 only with fuel ----
static void sc_rpm_e06_fuel_only() {
  boot(); cmd("set maxrpm 20000"); engUse(); waitEgtOk();
  size_t m = lines.size();
  cmd("starter 1300"); engTo(30000, 10000); engWait(); runMs(3000);   // starter only, 1.5 x the limit
  CHECK(tripCode == 0 && countSince(m, "ERR:E06") == 0 && rpmV2.state() == RpmV2::VALID && within(rpmV2.rpm(), 30000, 0.02),
        "no fuel: no E06 at 1.5 x the limit (RPM %.0f)", rpmV2.rpm());
  m = lines.size(); uint64_t t0 = sim_us;
  cmd("valve1 on"); cmd("pump 1200");                                  // priming (igniter off): fuel on
  runUntil([] { return tripCode != 0; }, 1000);
  auto e = since(m, "ERR:E06|RPM=");
  CHECK(e.size() == 1 && e[0].s.find("|LIMIT=20000") != std::string::npos && (e[0].t_us - t0) <= 300000,
        "fuel on -> ERR:E06 within 300 ms (%s, %.0f ms)", e.empty() ? "" : e[0].s.c_str(), e.empty() ? -1.0 : (e[0].t_us - t0) / 1e3);
  CHECK(tripCode == 6 && fuelPadsOff(), "latched, fuel off");
}

// ---- sensor unplugged at 80k on a qualified engine: STALE, then NONE, E07 after 1.5 s ----
static void sc_rpm_unplugged() {
  boot(); engStart(80000); runMs(1500);
  CHECK(rpmV2.engineQualified() && rpmV2.trusted() && tripCode == 0, "qualified at 80k");
  size_t m = lines.size(); const uint64_t tU = sim_us;
  engGap = true;
  runMs(100); cmd("status");
  auto s1 = since(m, "EGT=");
  const long r1 = s1.empty() ? -1 : atol(webField("WEB_DATA|" + s1.back().s, "RPM").c_str());
  CHECK(!s1.empty() && webField("WEB_DATA|" + s1.back().s, "SIG") == "STALE" && r1 >= 0 && r1 <= 60e6 / 50e3,
        "+100 ms: SIG=STALE, RPM capped by the time since the last pulse (%s)", s1.empty() ? "" : s1.back().s.c_str());
  runMs(500); size_t m2 = lines.size(); cmd("status");
  auto s2 = since(m2, "EGT=");
  CHECK(!s2.empty() && webField("WEB_DATA|" + s2.back().s, "SIG") == "NONE" && webField("WEB_DATA|" + s2.back().s, "RPM") == "0",
        "+600 ms: SIG=NONE, RPM=0 (%s)", s2.empty() ? "" : s2.back().s.c_str());
  runUntil([] { return tripCode != 0; }, 3000);
  auto e = since(m, "ERR:E07|RPM_LOST|LAST=");
  const double dt = e.empty() ? -1 : (e[0].t_us - tU) / 1e6;
  CHECK(e.size() == 1 && within(atol(e[0].s.c_str() + strlen("ERR:E07|RPM_LOST|LAST=")), 80000, 0.02), "one ERR:E07|RPM_LOST|LAST=<80000> (%s)", e.empty() ? "" : e[0].s.c_str());
  CHECK(dt >= 1.5 && dt <= 2.1, "E07 %.3f s after the unplug (1.5 s rule after the 300 ms STALE hold)", dt);
  for (auto& l : since(m, "WEB_DATA|")) if (l.t_us > tU + 400000) CHECK(webField(l.s, "SIG") != "OK" && webField(l.s, "RPM") == "0", "no value after the hold: %s", webField(l.s, "SIG").c_str());
  runMs(600);
  CHECK(tripCode == 7 && fuelPadsOff() && webField(lastWebData(), "TRIP") == "E07", "fuel cut, TRIP=E07");
  CHECK(sdEventsContaining("ERR:E07|RPM_LOST") == 1, "trip logged to SD once");
}

// ---- never qualified: only EV:W07, no trip ----
static void sc_rpm_never_qualified() {
  boot(); startFuel(1300);                                             // no sensor signal at all
  size_t m = lines.size(); const uint64_t t0 = sim_us;
  runMs(20000);
  auto w = since(m, "EV:W07");
  bool gaps = true; for (size_t i = 1; i < w.size(); i++) if (w[i].t_us - w[i - 1].t_us < 4990000) gaps = false;
  CHECK(tripCode == 0 && countSince(m, "ERR:") == 0, "no trip without qualification");
  CHECK(w.size() >= 4 && w.size() <= 5 && gaps && hasLine(m, "EV:W07|RPM_UNVERIFIED"), "EV:W07|RPM_UNVERIFIED every >= 5 s (%zu in 20 s)", w.size());
  CHECK(sdEventsContaining("EV:W07|RPM_UNVERIFIED") >= 4, "W07 logged to SD");
  // a trusted VALID below 30k suppresses W07 but does not qualify; losing it -> W07 again, still no E07
  engUse(); engTo(20000, 20000); runMs(3000);
  m = lines.size(); runMs(6000);
  CHECK(countSince(m, "EV:W07") == 0 && rpmV2.trusted() && !rpmV2.engineQualified(), "trusted 20k: no W07, not qualified");
  m = lines.size(); engGap = true; runMs(8000);
  CHECK(tripCode == 0 && countSince(m, "ERR:") == 0 && countSince(m, "EV:W07") >= 1, "signal lost below qualification: W07, no E07");
  (void)t0;
}

// ---- random noise at rest (1k..4k edges/s): never OK, RPM 0, no E06 (also with fuel on) ----
static void sc_rpm_rest_noise() {
  for (double hz : {500.0, 1000.0, 1500.0, 2000.0}) {
    subCase("noise " + std::to_string((int)(2 * hz)) + " edges/s", [hz] {
      boot(); waitEgtOk();
      noiseHz = hz; noiseRandom = true; noiseWidthUs = 3; noiseWidthMaxUs = 150; simRng ^= (uint64_t)hz * 2654435761ULL;
      cmd("set maxrpm 60000");
      size_t m = lines.size(); int okS = 0, n = 0;
      sampleRun(10000, 10, [&] { n++; if (rpmV2.state() == RpmV2::VALID || rpmV2.state() == RpmV2::STALE || rpmV2.rpm() != 0) okS++; });
      cmd("valve1 on"); cmd("pump 1200");                              // fuel on (priming), E06 armed
      sampleRun(20000, 10, [&] { n++; if (rpmV2.state() == RpmV2::VALID || rpmV2.state() == RpmV2::STALE || rpmV2.rpm() != 0) okS++; });
      int okT = 0, frames = 0; long redge = 0;
      for (auto& l : since(m, "WEB_DATA|")) { frames++; if (webField(l.s, "SIG") == "OK" || webField(l.s, "SIG") == "STALE" || webField(l.s, "RPM") != "0") okT++; redge = std::max(redge, wl(l.s, "REDGE")); }
      CHECK(okS == 0 && okT == 0, "never VALID/STALE, RPM 0 (%d/%d samples, %d/%d frames)", okS, n, okT, frames);
      CHECK(countSince(m, "ERR:E06") == 0 && tripCode == 0, "no E06 with fuel on");
      CHECK(redge > hz && redge < 4 * hz, "REDGE shows the raw edge rate (%ld)", redge);
    });
  }
}

// ---- starter cranking 5k..18k measured within 2 % ----
static void sc_rpm_crank() {
  for (int ppr : {1, 2}) {
    subCase("ppr " + std::to_string(ppr), [ppr] {
      boot(); cmd("set ppr " + std::to_string(ppr)); simPpr = ppr; engUse(); waitEgtOk();
      cmd("starter 1300");
      for (double v : {5000.0, 8000.0, 12000.0, 15000.0, 18000.0}) {
        engTo(v, 5000); engWait(); runMs(500);
        size_t m = lines.size(); int bad = 0, n = 0;
        sampleRun(1500, 10, [&] { n++; if (rpmV2.state() != RpmV2::VALID || !within(rpmV2.rpm(), v, 0.02) || !rpmV2.trusted()) bad++; });
        TelCheck c = telemetryVsTruth(m, 0.02, 0.0);
        CHECK(bad == 0 && c.bad == 0 && c.n >= 2, "%.0f RPM: VALID, trusted, within 2 %% (%d/%d samples bad, %d frames, %s)", v, bad, n, c.n, c.first.c_str());
      }
      CHECK(rpmV2.rotationProven(), "rotation proven by the trusted measurement");
    });
  }
}

// ---- every telemetry frame with SIG=OK within 3 % of the truth over a whole run ----
static void sc_rpm_telemetry_truth() {
  boot(); size_t m = lines.size();
  engStart(100000); runMs(2000);
  engTo(50000, 15000); engWait(); runMs(1500);
  engTo(140000, 20000); engWait(); runMs(1500);
  engTo(40000, 20000); engWait(); runMs(1000);
  cmd("pump off"); cmd("ign off");
  engTo(0, 10000); runMs(6000);
  TelCheck c = telemetryVsTruth(m, 0.03, 0.15);
  CHECK(c.n >= 40 && c.bad == 0, "%d frames with SIG=OK, worst %.2f %% vs the truth of the last 150 ms (%s)", c.n, c.worst * 100, c.first.c_str());
  CHECK(tripCode == 0, "no trip in the run");
  // rpm/fRpm columns of the SD CSV empty unless VALID/STALE; sig + trip columns
  int dataRows = 0, emptyWhenNone = 0, badCols = 0;
  for (auto& l : sdQueueLines) {
    if (l.find(",DATA,") == std::string::npos) continue;
    dataRows++;
    std::vector<std::string> col; size_t p = 0;
    for (;;) { size_t q = l.find(',', p); if (q == std::string::npos) { col.push_back(l.substr(p)); break; } col.push_back(l.substr(p, q - p)); p = q + 1; }
    if (col.size() != 15) { badCols++; continue; }
    const std::string& sig = col[13];
    if (sig != "OK" && sig != "STALE" && sig != "LOST" && sig != "NONE") badCols++;
    if ((sig == "LOST" || sig == "NONE") && (!col[4].empty() || !col[5].empty())) badCols++;
    if ((sig == "OK" || sig == "STALE") && col[4].empty()) badCols++;
    if (sig == "NONE" && col[4].empty()) emptyWhenNone++;
    if (col[14] != "NONE") badCols++;
  }
  CHECK(dataRows > 50 && badCols == 0 && emptyWhenNone > 0, "SD DATA rows: 15 columns, rpm/fRpm empty unless OK/STALE, sig + trip (%d rows, %d bad)", dataRows, badCols);
  const std::string& f = sdFiles[sdLogPath];
  CHECK(starts(f, "ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event,sig,trip\r\n"), "CSV header with sig,trip is the first line of %s", sdLogPath);
}

// ---- micros() wrap during a steady run; no ghost RPM when it wraps at standstill ----
static void sc_rpm_micros_wrap() {
  sim_us = (1ULL << 32) - 20000000ULL;                                // 20 s before the 32-bit micros() wrap
  boot(); engStart(80000); runMs(1000);
  CHECK(sim_us < (1ULL << 32) && rpmV2.engineQualified(), "qualified before the wrap (t=%.1f s to go)", ((1ULL << 32) - sim_us) / 1e6);
  size_t m = lines.size(); int bad = 0, n = 0;
  sampleRun(15000, 5, [&] { n++; if (rpmV2.state() != RpmV2::VALID || !within(rpmV2.rpm(), 80000, 0.01) || !rpmV2.trusted()) bad++; });
  CHECK(sim_us > (1ULL << 32) + 5000000ULL, "wrapped");
  CHECK(bad == 0, "VALID, trusted, within 1 %% across the wrap (%d of %d samples bad)", bad, n);
  CHECK(tripCode == 0 && countSince(m, "ERR:") == 0 && countSince(m, "EV:W0") == 0, "no trip, no warning");
  TelCheck c = telemetryVsTruth(m, 0.01, 0.0);
  CHECK(c.bad == 0 && c.n >= 25, "telemetry within 1 %% (%d frames)", c.n);
}
static void sc_rpm_micros_wrap_still() {
  sim_us = (1ULL << 32) - 30000000ULL;
  boot(); engUse(); waitEgtOk();
  cmd("starter 1300"); engTo(8000, 6000); runMs(3000);
  cmd("starter off"); engTo(0, 8000); runMs(3000);
  cmd("valve1 on"); runMs(100);                                       // old rest guard off; irrelevant now
  float mx = 0; int notNone = 0;
  sampleRun(30000, 5, [&] { mx = std::max(mx, rpmV2.rpm()); if (rpmV2.state() != RpmV2::NO_SIGNAL) notNone++; });
  CHECK(sim_us > (1ULL << 32) + 2000000ULL && mx == 0 && notNone == 0, "standstill across the wrap: RPM 0, NO_SIGNAL (max %.0f, %d)", mx, notNone);
}

// ---- set rpmfilter range + the limit/ppr clamp ----
static void sc_rpm_rpmfilter_clamp() {
  boot(); runMs(100);
  auto cfgFilter = [] { size_t m = lines.size(); cmd("getcfg"); auto c = since(m, "CONFIG_DATA|"); return c.empty() ? std::string("?") : webField("WEB_DATA|" + c[0].s.substr(12), "RPM_FILTER"); };
  CHECK(rpmMinPulseUs == 40 && rpmV2.minPulseUs() == 40 && !rpmV2.minPulseClamped() && cfgFilter() == "40", "default 40 us, not clamped");
  size_t m = lines.size(); cmd("set rpmfilter 250");
  CHECK(hasLine(m, "RPM FILTER: requested 250 us clamped to 97 us (limit/ppr)") && hasLine(m, "rpmFilterUs=250") && cfgFilter() == "97",
        "250 at 160000/ppr 1 -> effective 97 with the notice, CONFIG_DATA RPM_FILTER=97");
  m = lines.size(); cmd("set rpmfilter 251");
  CHECK(hasLine(m, "ERR:REFUSED|RANGE|set rpmfilter") && rpmMinPulseUs == 250, "251 -> RANGE");
  m = lines.size(); cmd("set rpmfilter 19");
  CHECK(hasLine(m, "ERR:REFUSED|RANGE|set rpmfilter"), "19 -> RANGE");
  m = lines.size(); cmd("set maxrpm 250000");
  CHECK(hasLine(m, "RPM FILTER: requested 250 us clamped to 62 us (limit/ppr)") && cfgFilter() == "62", "maxrpm 250000 -> 62 us");
  m = lines.size(); cmd("set ppr 2");
  CHECK(hasLine(m, "RPM FILTER: requested 250 us clamped to 31 us (limit/ppr)") && cfgFilter() == "31", "ppr 2 -> 31 us");
  m = lines.size(); cmd("set rpmfilter 20");
  CHECK(countSince(m, "RPM FILTER:") == 0 && cfgFilter() == "20" && !rpmV2.minPulseClamped(), "20 us: not clamped, no notice");
  m = lines.size(); cmd("set pegtmax 700");
  CHECK(countSince(m, "RPM FILTER:") == 0, "other setters print no RPM notice");
  m = lines.size(); cmd("showcfg");
  CHECK(hasLine(m, "rpmfilter=20 us (effective 20 us)"), "showcfg shows requested + effective");
  runMs(1500);
  CHECK(nvsGet<uint32_t>("rpmfilter", 0) == 20 && nvsGet<uint8_t>("ppr", 0) == 2, "NVS keeps the requested value");
}

// ---- rpmdetail / rpmreset / rpmcal / rpmlearn ----
static void sc_rpm_rpmdetail() {
  boot(); engUse(); waitEgtOk();
  cmd("starter 1300"); engTo(12000, 6000); runMs(3000);
  size_t m = lines.size(); cmd("rpmdetail");
  auto d = since(m, "RPM_DETAIL=");
  const char* keys[] = {"state=VALID", "SIG=OK", "RNOISE=", "shape=SAME", "RPM=", "FRPM=", "RRPM=", "trainA=", "trainB=", "e06=", "fast=",
                        "trusted=1", "ambig=0", "rotation=1", "qualified=0", "lastValid=", "w07=0", "Q=", "edges/s=", "pulses/s=", "short/s=",
                        "per=", "relFloor=", "filter=40us (req 40us)", "ppr=1", "edge=RISING", "edges=", "pulses=", "short=", "storm=0", "irqMasked=0", "svcGapMax="};
  bool all = d.size() == 1; std::string miss;
  for (const char* k : keys) if (d.empty() || d[0].s.find(k) == std::string::npos) { all = false; miss += std::string(k) + " "; }
  CHECK(all, "one RPM_DETAIL line with every field (missing: %s) %s", miss.c_str(), d.empty() ? "" : d[0].s.c_str());
  CHECK(nonTelemetry(m).size() == 2, "echo + RPM_DETAIL only");
  m = lines.size(); cmd("rpmdetail on");
  CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|rpmdetail on") && !rpmDetailMode, "rpmdetail on refused while the starter runs");
  cmd("starter off"); engTo(0, 12000); runMs(2500);
  m = lines.size(); cmd("rpmdetail on"); runMs(1000);
  CHECK(hasLine(m, "RPM detail ON.") && countSince(m, "RPM_DETAIL=") >= 3 && countSince(m, "RPM_DETAIL=") <= 5, "rpmdetail on: a line every 250 ms (%d)", countSince(m, "RPM_DETAIL="));
  m = lines.size(); cmd("rpmdetail off"); runMs(1000);
  CHECK(hasLine(m, "RPM detail OFF.") && countSince(m, "RPM_DETAIL=") == 0, "rpmdetail off stops it");
  m = lines.size(); cmd("rpmreset");
  CHECK(hasLine(m, "RPM stats reset.") && rpmV2.edgeCount() == 0 && rpmV2.pulseCount() == 0, "rpmreset clears the counters");
  m = lines.size(); cmd("set rpmcal on"); cmd("set rpmcal off");
  CHECK(countSince(m, "RPM CAL: no-op (RPM v2)") == 2, "set rpmcal on|off -> no-op reply");
  m = lines.size(); cmd("rpmlearn"); cmd("rpmlearn reset");
  CHECK(countSince(m, "Unknown command. Type help") == 2, "rpmlearn / rpmlearn reset removed");
  CHECK(webField(lastWebData(), "ALEARN") == "0/0" && lastWebData().find("RPMCAL") == std::string::npos, "ALEARN=0/0, no RPMCAL key");
  m = lines.size(); cmd("help");
  CHECK(hasLine(m, "set rpmfilter <20..250>    -> RPM minimum pulse width (us), clamped by maxrpm/ppr") && !outHas("rpmcal on/off"), "help text");
}

// ---- steady 2.6 kHz tone at rest (ppr 1, limit 160000): untrusted, no rotation proof, W08 rate, no E07, W07 ----
static void sc_rpm_tone_rest() {
  boot(); waitEgtOk();
  rpmFn = [](double) { return 2600.0 * 60.0; };                       // comparator oscillation = square wave 2.6 kHz
  size_t m = lines.size(); int proven = 0, okTrusted = 0;
  sampleRun(60000, 10, [&] { if (rpmV2.rotationProven()) proven++; if (rpmV2.state() == RpmV2::VALID && rpmV2.trusted()) okTrusted++; });
  for (auto& l : since(m, "WEB_DATA|")) if (webField(l.s, "SIG") == "OK") CHECK(webField(l.s, "RNOISE") == "UNTRUSTED", "SIG=OK only as UNTRUSTED (%s)", webField(l.s, "RNOISE").c_str());
  auto w8 = since(m, "EV:W08|RPM_UNTRUSTED|RPM=");
  bool gap30 = true; for (size_t i = 1; i < w8.size(); i++) if (w8[i].t_us - w8[i - 1].t_us < 29990000) gap30 = false;
  CHECK(proven == 0 && okTrusted == 0, "never a trusted VALID / rotation proof (%d, %d)", proven, okTrusted);
  CHECK(w8.size() >= 2 && w8.size() <= 3 && gap30, "EV:W08 at rest at most once per 30 s (%zu in 60 s)", w8.size());
  // fuel (priming is allowed) then ign on -> NO_ROTATION while the starter is off
  m = lines.size(); cmd("valve1 on"); cmd("pump 1300"); runMs(50);
  CHECK(valve1Cmd && pumpTargetUs == 1300, "priming accepted (igniter off)");
  cmd("ign on");
  CHECK(hasLine(m, "ERR:REFUSED|NO_ROTATION|ign on") && !ignCmd && pinState[PIN_IGN] == 0, "ign on refused: NO_ROTATION");
  size_t mf = lines.size(); bool qual = false;
  sampleRun(20000, 10, [&] { if (rpmV2.engineQualified()) qual = true; });
  auto w8f = since(mf, "EV:W08|"); bool gap5 = true; for (size_t i = 1; i < w8f.size(); i++) if (w8f[i].t_us - w8f[i - 1].t_us < 4990000) gap5 = false;
  CHECK(w8f.size() >= 3 && w8f.size() <= 5 && gap5, "EV:W08 with fuel at most once per 5 s (%zu in 20 s)", w8f.size());
  CHECK(countSince(mf, "EV:W07|RPM_UNVERIFIED") >= 3, "EV:W07 still appears with fuel on (%d)", countSince(mf, "EV:W07|"));
  CHECK(!qual && tripCode == 0, "never qualified, no trip (156k < 160k)");
  mf = lines.size(); rpmFn = nullptr; runMs(5000);                    // tone gone with fuel on: never qualified -> no E07
  CHECK(tripCode == 0 && countSince(mf, "ERR:E07") == 0, "tone stops: no E07");
  CHECK(sdEventsContaining("EV:W08|RPM_UNTRUSTED") >= 5 && sdEventsContaining("REFUSED NO_ROTATION ign on") == 1, "W08 + refusal logged to SD");
  // the starter running proves rotation
  m = lines.size(); cmd("starter 1200"); runMs(20); cmd("ign on");
  CHECK(hasLine(m, "IGN ON") && ignCmd, "ign on accepted with the starter running");
}

// ---- 2.8 kHz tone (168k > 160k) with fuel on -> E06 (fail-safe) ----
static void sc_rpm_tone_e06() {
  boot(); waitEgtOk();
  rpmFn = [](double) { return 2800.0 * 60.0; };
  runMs(3000);
  CHECK(tripCode == 0, "no trip at rest");
  size_t m = lines.size(); cmd("valve1 on"); cmd("pump 1200");
  runUntil([] { return tripCode != 0; }, 1000);
  auto e = since(m, "ERR:E06|RPM=");
  CHECK(e.size() == 1 && e[0].s.find("|LIMIT=160000") != std::string::npos && tripCode == 6 && fuelPadsOff(), "ERR:E06 (%s)", e.empty() ? "" : e[0].s.c_str());
}

// ---- interference recorded on the bench: the raw edge-rate column of two SD logs (shaft RPM, raw RPM-equivalent) replayed
//      as a tone that owns the RPM input while it is above 3 x the shaft speed and above 100k. Pins the behaviour: never a
//      trusted VALID value from the tone at rest, EV:W08 at rest, E06 with fuel once the tone is above the limit ----
struct RecRow { double ms, shaft, raw; };
static const RecRow REC_REST[] = {     // engine at rest, outputs off
  {9199, 0, 115800}, {9698, 0, 161985}, {10198, 0, 159595}, {10698, 0, 161402}, {11198, 0, 159603}, {11698, 0, 162006}, {12198, 0, 159614},
  {12698, 0, 160819}, {13198, 0, 160184}, {13698, 0, 161389}, {14198, 0, 159598}, {14698, 0, 161419}, {15198, 0, 160222}, {15698, 0, 162008}};
static const RecRow REC_FUEL[] = {     // starter 1220, pump 1045..1050, ign + valves on, the shaft running down
  {60230, 3595, 4201}, {60730, 3446, 15602}, {61230, 3228, 2400}, {61730, 2743, 58209}, {62230, 2867, 118796}, {62606, 2037, 152403},
  {62730, 1709, 190777}, {63230, 1702, 9601}, {63730, 1612, 169202}, {64230, 624, 187806}, {64730, 212, 183606}, {65230, 70, 188406},
  {65730, 0, 187804}, {66230, 0, 188391}, {66730, 0, 186574}};
static double recRate(const RecRow* r, size_t n, double ms) {       // step function of the logged rows
  size_t i = 0; while (i + 1 < n && r[i + 1].ms <= ms) i++;
  return (r[i].raw > 100000.0 && r[i].raw > 3.0 * r[i].shaft) ? r[i].raw : r[i].shaft;
}
static double recT0 = 0;
static void sc_rpm_tone_recorded() {
  subCase("at rest: never trusted, no rotation proof, W08, no trip", [] {
    boot(); waitEgtOk();
    recT0 = sim_us / 1e3;
    rpmFn = [](double t) { const double span = 15698 - 9199 + 500; double ms = fmod(t * 1e3 - recT0, span) + 9199; return recRate(REC_REST, 14, ms) ; };
    size_t m = lines.size(); int proven = 0, okTrusted = 0;
    sampleRun(40000, 10, [&] { if (rpmV2.rotationProven()) proven++; if (rpmV2.trusted()) okTrusted++; });
    CHECK(proven == 0 && okTrusted == 0, "never a trusted value / rotation proof (%d, %d)", proven, okTrusted);
    CHECK(countSince(m, "EV:W08|RPM_UNTRUSTED|RPM=") >= 1 && tripCode == 0 && countSince(m, "ERR:") == 0, "EV:W08 at rest, no trip (%d W08)",
          countSince(m, "EV:W08|"));
    m = lines.size(); cmd("valve1 on"); cmd("pump 1300"); cmd("ign on");
    CHECK(hasLine(m, "ERR:REFUSED|NO_ROTATION|ign on") && !ignCmd && tripCode == 0, "priming: the tone is no rotation proof for the igniter");
  });
  subCase("with fuel: E06 once the tone is above the limit", [] {
    boot(); waitEgtOk();
    rpmFn = [](double) { return 3600.0; };
    cmd("starter 1220"); runMs(500); cmd("valve1 on"); cmd("valve2 on"); cmd("pump 1045"); cmd("ign on"); runMs(1500);
    CHECK(fuelOn() && ignCmd && tripCode == 0, "running on fuel (starter, ign, valves)");
    recT0 = sim_us / 1e3 - 60230;
    rpmFn = [](double t) { return recRate(REC_FUEL, 15, t * 1e3 - recT0); };
    size_t m = lines.size();
    runUntil([] { return tripCode != 0; }, 7000);
    const double tripMs = sim_us / 1e3 - recT0;
    auto e = since(m, "ERR:E06|RPM=");
    long r = e.empty() ? 0 : atol(e[0].s.c_str() + 12);
    printf("      recorded tone with fuel: E06 at log time %.0f ms (tone 190777 from 62730 ms): %s\n", tripMs, e.empty() ? "-" : e[0].s.c_str());
    CHECK(tripCode == 6 && e.size() == 1 && tripMs >= 62730 && tripMs <= 62830 && fuelPadsOff(), "E06 within 100 ms of the tone crossing the limit");
    CHECK(r >= 180000 && r <= 200000 && e[0].s.find("|LIMIT=160000") == e[0].s.size() - 13, "ERR:E06 line carries the RPM value (%ld), format unchanged", r);
    int rows = 0; std::string row;
    for (auto& l : sdQueueLines) if (l.find(",\"ERR:E06|RPM=" + std::to_string(r) + "|LIMIT=160000|RNOISE=") != std::string::npos) { rows++; row = l; }
    CHECK(rows == 1 && row.find("|RNOISE=CLEAN\"") == std::string::npos, "SD row: RPM value and the trust state (%s)", row.c_str());
  });
}

// ---- asymmetric ppr-2 train (narrow second pulse mid-period): AMBIG, LOST, RPM 0; E06 at the true limit ----
static void sc_rpm_asym_ppr2() {
  boot(); cmd("set ppr 2"); cmd("set maxrpm 152000"); waitEgtOk();
  simPpr = 1;   // the shape below gives the two pulses of one revolution
  simPulseShape = [](double t0, double P, long, std::vector<std::pair<double, double>>& act) {
    act.push_back({t0, t0 + 0.25 * P}); act.push_back({t0 + 0.5 * P, t0 + 0.595 * P});   // A 25 %, B 9.5 % of a turn
  };
  engUse(); engTo(60000);
  cmd("starter 1300"); runMs(20); cmd("valve1 on"); cmd("pump 1300"); cmd("ign on");   // starter = rotation (A5)
  runMs(1000);
  size_t m = lines.size(); int bad = 0, n = 0;
  sampleRun(3000, 10, [&] { n++; if (!rpmV2.ambiguous() || rpmV2.state() == RpmV2::VALID || rpmV2.rpm() != 0) bad++; });
  int badT = 0; for (auto& l : since(m, "WEB_DATA|")) if (webField(l.s, "RNOISE") != "AMBIG" || webField(l.s, "SIG") != "LOST" || webField(l.s, "RPM") != "0") badT++;
  CHECK(bad == 0 && badT == 0, "steady 60k: AMBIG, SIG=LOST, RPM=0 (%d/%d samples, %d frames bad)", bad, n, badT);
  CHECK(tripCode == 0, "no trip below the limit");
  m = lines.size(); engTo(200000, 30000);
  runUntil([] { return tripCode != 0; }, 6000);
  auto e = since(m, "ERR:E06|");
  const double truth = e.empty() ? 0 : engAt(e[0].t_us / 1e6);
  CHECK(e.size() == 1 && e[0].s.find("|LIMIT=152000") != std::string::npos && truth >= 152000 && truth <= 152000 * 1.03,
        "E06 when the TRUE speed crosses the limit (true %.0f, %s)", truth, e.empty() ? "" : e[0].s.c_str());
}

// ---- comparator chatter on a ppr-1 train: CHATTER, VALID, correct, WARN ----
static void sc_rpm_chatter() {
  boot(); waitEgtOk();
  // 2 bounce pairs of 45 us right after the rising edge (inside 10 % of the period at 30k: T = 2000 us)
  simPulseShape = [](double t0, double P, long, std::vector<std::pair<double, double>>& act) {
    act.push_back({t0, t0 + 45}); act.push_back({t0 + 90, t0 + 135}); act.push_back({t0 + 180, t0 + 0.5 * P});
  };
  engUse(); cmd("starter 1300"); engTo(30000, 6000); engWait(); runMs(1500);
  size_t m = lines.size(); int bad = 0, n = 0, chat = 0;
  sampleRun(3000, 10, [&] { n++; if (rpmV2.state() != RpmV2::VALID || !within(rpmV2.rpm(), 30000, 0.01)) bad++; if (rpmV2.shape() == RpmV2::SH_CHATTER) chat++; });
  int warn = 0, frames = 0; for (auto& l : since(m, "WEB_DATA|")) { frames++; if (webField(l.s, "SIG") == "OK" && webField(l.s, "RNOISE") == "WARN" && within(wl(l.s, "RPM"), 30000, 0.01)) warn++; }
  CHECK(bad == 0, "VALID within 1 %% throughout (%d/%d bad)", bad, n);
  CHECK(chat >= n * 9 / 10, "classified CHATTER (%d/%d)", chat, n);
  CHECK(warn == frames && frames >= 5, "telemetry SIG=OK RNOISE=WARN, value correct (%d/%d)", warn, frames);
  CHECK(rpmV2.trusted() && rpmV2.rotationProven(), "chatter does not cost trust (acquired while cranking)");
}

// ---- duty 10 % ramp into over-speed on a qualified engine: E06 or fast E07, never unprotected ----
static void sc_rpm_duty10() {
  boot();
  engStart(100000); runMs(1500);
  CHECK(rpmV2.engineQualified() && rpmV2.trusted(), "qualified at 100k (duty 50 %%)");
  simDuty = 0.10;                                                      // narrow pulses: 10 % of the period
  runMs(1000);
  CHECK(rpmV2.state() == RpmV2::VALID && within(rpmV2.rpm(), 100000, 0.01) && tripCode == 0, "10 %% duty at 100k still VALID (10 %% = 60 us > 40 us)");
  size_t m = lines.size(); engTo(200000, 25000);
  runUntil([] { return tripCode != 0; }, 6000);
  auto e = since(m, "ERR:E0");
  const double truth = e.empty() ? 0 : engAt(e[0].t_us / 1e6);
  CHECK(e.size() == 1 && (starts(e[0].s, "ERR:E06|") || starts(e[0].s, "ERR:E07|")) && truth > 0 && truth <= 160000 * 1.05,
        "fuel cut by %s at a true %.0f (limit 160000)", e.empty() ? "nothing" : e[0].s.c_str(), truth);
  CHECK(fuelPadsOff(), "fuel off");
}

// ---- 30 % random pulse loss at 100k on a qualified engine: no false E07 ----
static void sc_rpm_pulse_loss() {
  boot(); engStart(100000); runMs(1500);
  CHECK(rpmV2.engineQualified(), "qualified");
  size_t m = lines.size(); simPulseLoss = 0.30;
  int valid = 0, wrong = 0, n = 0;
  sampleRun(10000, 10, [&] { n++; if (rpmV2.state() == RpmV2::VALID) { valid++; if (!within(rpmV2.rpm(), 100000, 0.03)) wrong++; } });
  CHECK(tripCode == 0 && countSince(m, "ERR:") == 0, "no E07 (no trip at all)");
  CHECK(wrong == 0 && valid >= n * 85 / 100, "VALID %d/%d samples, %d wrong", valid, n, wrong);
}

// ---- 80 kHz noise bursts at rest: storm guard, loop period bounded, never OK ----
static void sc_rpm_storm() {
  subCase("continuous 80 kHz glitches for 5 s at rest", [] {
    boot(); waitEgtOk(); noiseWidthUs = 3; noiseHz = 80000; rpmResetStats(); simLoopStretchMaxUs = 0;
    size_t m = lines.size(); int ok = 0;
    sampleRun(5000, 5, [&] { if (rpmV2.state() == RpmV2::VALID || rpmV2.state() == RpmV2::STALE) ok++; });
    long loopMax = 0; for (auto& l : since(m, "WEB_DATA|")) { loopMax = std::max(loopMax, wl(l.s, "LOOP")); if (webField(l.s, "SIG") == "OK") ok++; }
    printf("      [rpm_storm] continuous: LOOP max %ld ms, RPM service gap max %lu us, ISR stretch max %llu us, storm windows %lu\n",
           loopMax, (unsigned long)rpmSvcGapMaxUs, (unsigned long long)simLoopStretchMaxUs, (unsigned long)rpmV2.stormCount());
    CHECK(ok == 0 && rpmV2.stormCount() >= 45 && loopMax <= 2 && rpmSvcGapMaxUs <= 2000, "never OK, masked every window, loop bounded");
  });
  boot(); waitEgtOk();
  noiseWidthUs = 3;
  noiseHzFn = [](double t) { return fmod(t, 0.5) < 0.05 ? 80000.0 : 0.0; };   // 50 ms burst every 500 ms
  size_t m = lines.size(); int ok = 0, n = 0;
  rpmResetStats(); simLoopStretchMaxUs = 0;
  sampleRun(10000, 5, [&] { n++; if (rpmV2.state() == RpmV2::VALID || rpmV2.state() == RpmV2::STALE) ok++; });
  long loopMax = 0; for (auto& l : since(m, "WEB_DATA|")) { loopMax = std::max(loopMax, wl(l.s, "LOOP")); if (webField(l.s, "SIG") == "OK") ok++; }
  CHECK(ok == 0, "never VALID/STALE, SIG never OK (%d)", ok);
  CHECK(rpmV2.stormCount() >= 15, "storm guard masked the interrupt (%lu windows)", (unsigned long)rpmV2.stormCount());
  CHECK(simIrqEnableCalls >= simIrqDisableCalls && simIrqDisableCalls >= 15 && irqOn, "every mask undone (%d disable / %d enable), enabled now", simIrqDisableCalls, simIrqEnableCalls);
  CHECK(loopMax <= 2 && rpmSvcGapMaxUs <= 2000, "loop period bounded: LOOP max %ld ms, RPM service gap max %lu us, ISR stretch max %llu us",
        loopMax, (unsigned long)rpmSvcGapMaxUs, (unsigned long long)simLoopStretchMaxUs);
  printf("      [rpm_storm] worst loop period %ld ms (LOOP=), worst RPM service gap %lu us, worst ISR stretch of one pass %llu us\n",
         loopMax, (unsigned long)rpmSvcGapMaxUs, (unsigned long long)simLoopStretchMaxUs);
  // same bursts with fuel on: no E06, no E07 (never qualified)
  m = lines.size(); cmd("valve1 on"); cmd("pump 1200"); runMs(10000);
  CHECK(tripCode == 0 && countSince(m, "ERR:") == 0, "fuel on: no trip");
}

// ---- reboot at speed (100k, no low-speed phase): UNTRUSTED handling, E06 still at the limit ----
static void sc_rpm_reboot_at_speed() {
  engUse(); engTo(100000);                                             // shaft already at 100k when the ECU starts
  boot(); waitEgtOk(); runMs(3000);
  std::string w = lastWebData();
  CHECK(webField(w, "SIG") == "OK" && webField(w, "RNOISE") == "UNTRUSTED" && within(wl(w, "RPM"), 100000, 0.01) && !rpmV2.rotationProven(),
        "VALID but UNTRUSTED: %s %s %s", webField(w, "SIG").c_str(), webField(w, "RNOISE").c_str(), webField(w, "RPM").c_str());
  CHECK(countSince(0, "EV:W08|RPM_UNTRUSTED|RPM=") >= 1, "EV:W08");
  size_t m = lines.size(); cmd("valve1 on"); cmd("pump 1300"); cmd("ign on");
  CHECK(hasLine(m, "ERR:REFUSED|NO_ROTATION|ign on"), "ign on refused (no rotation proof)");
  runMs(8000);
  CHECK(countSince(m, "EV:W07|") >= 1 && countSince(m, "EV:W08|") >= 1 && !rpmV2.engineQualified(), "W07 + W08 with fuel, never qualified (E07 unarmed)");
  m = lines.size(); engTo(200000, 20000);
  runUntil([] { return tripCode != 0; }, 8000);
  auto e = since(m, "ERR:E06|");
  const double truth = e.empty() ? 0 : engAt(e[0].t_us / 1e6);
  CHECK(e.size() == 1 && truth >= 160000 && truth <= 160000 * 1.03, "E06 at the limit (true %.0f)", truth);
}

// ---- esccal: no E06 / E07 / W07 / W08 (A12), control case with fuel ----
static void sc_rpm_esccal() {
  boot(); cmd("set maxrpm 5000"); engUse(); waitEgtOk(); runMs(1500);
  size_t m = lines.size(); cmd("esccal start");
  CHECK(escCalActive, "esccal running");
  engTo(18000, 15000);                                                 // starter ESC at 2000 us spins the shaft
  runMs(4900);
  CHECK(rpmV2.state() == RpmV2::VALID && rpmV2.rpm() > 15000 && fuelOn() && !tripFuelOn(), "shaft at %.0f (> 3 x limit), pump ESC driven, trip fuel off", rpmV2.rpm());
  runMs(1000);
  CHECK(!escCalActive && countSince(m, "ERR:") == 0 && countSince(m, "EV:W07") == 0 && countSince(m, "EV:W08") == 0 && tripCode == 0, "no E06/E07/W07/W08 during esccal");
  // control: the same over-speed with real fuel trips
  engTo(18000); runMs(1600);
  m = lines.size(); cmd("starter 1300"); runMs(20); cmd("valve1 on"); cmd("pump 1200");
  runUntil([] { return tripCode != 0; }, 1000);
  CHECK(countSince(m, "ERR:E06|") == 1 && tripCode == 6, "control: fuel on -> E06");
}

// ---- EV:TRIP2 once per code and latch episode, no side effects, TRIP= unchanged ----
static void sc_rpm_trip2() {
  boot(); engUse(); cmd("set maxrpm 60000");
  engStart(55000);
  sendRaw("hb"); runMs(100);
  CHECK(linkArmed, "link armed");
  size_t m = lines.size(); engTo(80000, 20000);
  for (int i = 0; i < 40 && tripCode == 0; i++) { sendRaw("hb"); runMs(100); }
  CHECK(tripCode == 6 && countSince(m, "ERR:E06|") == 1, "E06 latched first");
  cmd("starter 1300"); runMs(200);                                     // cooling air: starter running, link still armed
  sendRaw("hb"); runMs(100);
  size_t m2 = lines.size(); const size_t sd0 = sdQueueLines.size();
  runMs(3500);                                                         // heartbeat lost with the starter on -> E04 condition
  CHECK(countSince(m2, "EV:TRIP2|E04") == 1 && hasLine(m2, "EV:TRIP2|E04"), "one EV:TRIP2|E04");
  CHECK(countSince(m2, "ERR:") == 0 && countSince(m2, "EV:A03") == 0 && countSince(m2, "EV:A04") == 0, "no ERR line, no estop side effects");
  CHECK(startTargetUs == 1300 && tripCode == 6 && webField(lastWebData(), "TRIP") == "E06", "starter kept, TRIP=E06 unchanged");
  int rows = 0;
  for (size_t i = sd0; i < sdQueueLines.size(); i++)
    if (sdQueueLines[i].find(",EVENT,") != std::string::npos && sdQueueLines[i].find(",\"EV:TRIP2|E04|LINK_LOST|MS=") != std::string::npos &&
        sdQueueLines[i].find("\",OK,E06") != std::string::npos) rows++;
  CHECK(rows == 1, "one SD EVENT row with the detail (%d)", rows);
  sendRaw("hb"); runMs(100); size_t m3 = lines.size(); runMs(3500);   // second loss in the same episode
  CHECK(countSince(m3, "EV:LINK|DISARMED") == 1 && countSince(m3, "EV:TRIP2") == 0, "same code again: not logged again");
  cmd("starter off"); runMs(1500);
  m = lines.size(); cmd("ack");
  CHECK(hasLine(m, "EV:ACK|E06") && tripCode == 0 && !rpmV2.overspeedTrip(), "ack clears the latch and the module latch");
  // new episode: E04 first, then a link loss again does not TRIP2 (same code)
  cmd("starter 1300"); runMs(200); sendRaw("hb"); runMs(100);
  m = lines.size(); runMs(3500);
  CHECK(tripCode == 4 && countSince(m, "ERR:E04|") == 1 && countSince(m, "EV:TRIP2") == 0, "new episode: E04 latched normally");
}

// ---- A5 start interlock (rotation = starter output > 1000 or a trusted VALID > 1000) ----
static void sc_rpm_a5() {
  boot(); waitEgtOk();
  size_t m = lines.size();
  cmd("valve1 on"); cmd("pump 1300"); cmd("ign on");
  CHECK(hasLine(m, "ERR:REFUSED|NO_ROTATION|ign on") && !ignCmd && pumpTargetUs == 1300, "priming accepted, ign on refused");
  cmd("pump 1400"); CHECK(pumpTargetUs == 1400, "running pump may be changed");
  cmd("pump off"); runMs(1600);
  m = lines.size(); cmd("ign on");
  CHECK(hasLine(m, "IGN ON") && ignCmd, "igniter alone (no fuel flowing) accepted");
  cmd("valve1 on"); m = lines.size(); cmd("pump 1300");
  CHECK(hasLine(m, "ERR:REFUSED|NO_ROTATION|pump") && pumpTargetUs == 1000 && countSince(m, "PUMP=") == 0, "starting the pump with the igniter on refused");
  CHECK(sdEventsContaining("REFUSED NO_ROTATION pump") == 1, "refusal logged to SD");
  // the other order (pump before any valve) cannot arise: the pump needs an open valve (E01), closing the last valve
  // stops it (EV:A02)
  cmd("valve1 off"); cmd("ign off"); runMs(1600);
  m = lines.size(); cmd("pump 1300");
  CHECK(hasLine(m, "ERR:E01") && pumpTargetUs == 1000, "pump with every valve closed: E01");
  // trusted rotation after the starter is off (coast): accepted
  engUse(); cmd("starter 1300"); engTo(15000, 10000); engWait(); runMs(500);
  cmd("starter off"); runMs(1200);
  CHECK(startUs == 1000 && rpmV2.rotationProven(), "starter off, trusted VALID %.0f", rpmV2.rpm());
  m = lines.size(); cmd("valve1 on"); cmd("pump 1300"); cmd("ign on");
  CHECK(hasLine(m, "IGN ON") && ignCmd && countSince(m, "NO_ROTATION") == 0, "trusted rotation: ign on accepted");
}

// ---- RPM service cadence with the UART timing model (115200 baud, TX ring 4096): fast path latency ----
static void sc_rpm_cadence() {
  simTxUsPerByte = 1e6 / 11520.0;                                      // 115200 baud 8N1
  // 6 'help' pasted at once while crossing the limit: help is printed only while it fits the free TX ring, the rest are
  // refused BUSY (or get one short busy line), so the loop never waits for the UART
  subCase("paste of 6 x help at the crossing", [] {
    boot(); engStart(140000); rpmResetStats();
    engTo(200000, 25000);
    const double tCross = engSegs.back().t0 + 0.8;
    runUntil([&] { return sim_us / 1e6 >= tCross - 0.010; }, 2000);
    size_t m = lines.size(); simTxMaxBlockUs = 0;
    for (int i = 0; i < 6; i++) sendRaw("help");
    runUntil([] { return tripCode != 0; }, 4000);
    auto e = since(m, "ERR:E06|");
    const double lat = e.empty() ? -1 : e[0].t_us / 1e6 - tCross;
    printf("      [rpm_cadence] paste 6 x help: RPM service gap max %lu us, TX block max %.0f us, E06 %.1f ms after the crossing (true %.0f)\n",
           (unsigned long)rpmSvcGapMaxUs, simTxMaxBlockUs, lat * 1e3, e.empty() ? 0 : engAt(e[0].t_us / 1e6));
    CHECK(e.size() == 1 && lat >= 0 && lat <= 0.06 && tripCode == 6, "E06 %.1f ms after the crossing", lat * 1e3);
    CHECK(simTxMaxBlockUs == 0 && countSince(m, "help: serial output busy - send help again.") + countSince(m, "ERR:REFUSED|BUSY|help") >= 1,
          "no TX wait (%.0f us), busy line / BUSY refusal instead", simTxMaxBlockUs);
  });
  boot();
  CHECK(Serial.txBufSize == 4096 && Serial.txSizeSetBeforeBegin, "Serial.setTxBufferSize(4096) before begin");
  cmd("rpmdetail on");                                                 // extra 250 ms diagnostic line while running
  engStart(140000);
  rpmResetStats(); simTxMaxBlockUs = 0; simLoopStretchMaxUs = 0;
  size_t m = lines.size();
  cmd("help"); cmd("status"); cmd("showcfg"); cmd("getcfg"); cmd("rpmdetail"); cmd("sdstatus");
  runMs(3000);
  const uint32_t gapRun = rpmSvcGapMaxUs;
  long loopMax = 0; for (auto& l : since(m, "WEB_DATA|")) loopMax = std::max(loopMax, wl(l.s, "LOOP"));
  printf("      [rpm_cadence] 140k + rpmdetail on + help/status/showcfg/getcfg/rpmdetail/sdstatus: RPM service gap max %lu us, LOOP max %ld ms, TX block max %.0f us\n",
         (unsigned long)gapRun, loopMax, simTxMaxBlockUs);
  CHECK(gapRun <= 10000 && simTxMaxBlockUs == 0, "RPM service at least every 10 ms (max gap %lu us), no TX wait", (unsigned long)gapRun);
  m = lines.size(); engTo(200000, 25000);
  const double tCross = engSegs.back().t0 + (160000.0 - 140000.0) / 25000.0;
  runUntil([] { return tripCode != 0; }, 4000);
  auto e = since(m, "ERR:E06|");
  const double lat = e.empty() ? -1 : e[0].t_us / 1e6 - tCross;
  printf("      [rpm_cadence] E06 %.1f ms after the true limit crossing at 25k RPM/s (true %.0f)\n", lat * 1e3, e.empty() ? 0 : engAt(e[0].t_us / 1e6));
  CHECK(e.size() == 1 && lat >= 0 && lat <= 0.06, "fast path E06 %.1f ms after the crossing", lat * 1e3);
}
