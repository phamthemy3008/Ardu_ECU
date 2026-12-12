// EGT acquisition (bit-banged MAX31855, pin-level model in max31855_model.inc) and the thermal
// trips E02 / E03. Included by harness.cpp after scenarios_ota.inc (same helpers).

// run 1 ms steps until egt.ok == want (at most maxMs); returns the time it took in ms (maxMs + 1 when never)
static uint32_t egtWaitValid(bool want, uint32_t maxMs) {
  for (uint32_t i = 0; i <= maxMs; i++) { if (egt.ok == want) return i; runMs(1); }
  return maxMs + 1;
}
static double egtNum(const std::string& s, const char* key) {   // number after key ("|EGT=") in a report line
  size_t p = s.find(key);
  return p == std::string::npos ? NAN : atof(s.c_str() + p + strlen(key));
}
// last SD telemetry row: ms,DATA,egtC,dEgtCps,...
static std::vector<std::string> lastSdDataRow() {
  for (size_t i = sdQueueLines.size(); i-- > 0;) {
    const std::string& l = sdQueueLines[i];
    if (l.find(",DATA,") == std::string::npos) continue;
    std::vector<std::string> f; size_t a = 0;
    for (;;) { size_t b = l.find(',', a); f.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; }
    return f;
  }
  return {};
}
static uint32_t egtLcg = 12345;
static double egtUni() { egtLcg = egtLcg * 1664525u + 1013904223u; return (egtLcg >> 8) / 16777216.0; }   // [0, 1)

// ---- boot: pins set up before the first frame, first valid EGT <= 0.5 s after setup() starts ----
static void sc_egt_boot() {
  subCase("cold engine", [] {
    std::vector<uint64_t> convUs; std::vector<bool> okAt; bool pinsReady = true;
    simEgtHook = [&] {
      convUs.push_back(sim_us); okAt.push_back(egtGuard.ok(millis()));
      pinsReady = pinsReady && egtchip::modeCs == OUTPUT && egtchip::modeClk == OUTPUT && egtchip::modeDo == INPUT_PULLUP;
    };
    uint64_t t0 = sim_us; size_t m = lines.size();
    boot();
    simEgtHook = nullptr;
    size_t k = 0; while (k < okAt.size() && !okAt[k]) k++;
    CHECK(pinsReady && !convUs.empty(), "CS/SCK outputs and DO pull-up configured before the first frame");
    CHECK(convUs.size() >= 2 && convUs[0] - t0 >= 100000, "first frame %.1f ms after setup() started (CS driven high >= 100 ms before)",
          convUs.empty() ? -1.0 : (convUs[0] - t0) / 1e3);
    uint64_t minGap = ~0ULL; for (size_t i = 1; i < convUs.size(); i++) minGap = std::min(minGap, convUs[i] - convUs[i - 1]);
    CHECK(minGap >= 100000, "frames >= 100 ms apart during setup() (min %.1f ms, %zu frames)", minGap / 1e3, convUs.size());
    // valid from the update after frame k-1 (seen at frame k)
    CHECK(k >= 1 && k < convUs.size() && convUs[k - 1] - t0 <= 500000, "first valid EGT %.1f ms after setup() started (<= 500)",
          (k >= 1 && k < convUs.size()) ? (convUs[k - 1] - t0) / 1e3 : -1.0);
    CHECK(hasLine(m, "Boot EGT=25.0C | dEGT=0.0") && egt.ok, "boot line shows the valid EGT");
    runMs(600);
    CHECK(webField(lastWebData(), "EGT") == "25.0C" && webField(lastWebData(), "PEGT") == "25.0", "WEB_DATA EGT=25.0C PEGT=25.0");
  });
  subCase("DO line open (pull-up, all ones) at boot", [] {
    simEgtFixedWord = 0xFFFFFFFF;
    size_t m = lines.size(); boot(); runMs(600);
    CHECK(hasLine(m, "Boot EGT=ERR(SPI/WIRING) | dEGT=0.0") && !egt.ok, "boot line EGT=ERR(SPI/WIRING)");
    std::string w = lastWebData();
    CHECK(webField(w, "EGT") == "ERR(SPI/WIRING)" && webField(w, "PEGT") == "-" && webField(w, "dEGT") == "0.0", "WEB_DATA: %s",
          w.substr(0, 60).c_str());
    m = lines.size(); cmd("valve1 on");
    CHECK(hasLine(m, "ERR:REFUSED|EGT_INVALID|valve1 on") && !valve1Cmd, "valve1 refused");
  });
}

// ---- exact frames -> telemetry text; EGT invalid shows ERR(<fault>), never a number ----
static void sc_egt_frames() {
  boot(); waitEgtOk(); runMs(600);
  struct { uint32_t w; const char* egt; } bad[] = {
    {egtWord(0, 25, MAX31855_FAULT_OPEN), "ERR(OPEN)"},
    {egtWord(0, 25, MAX31855_FAULT_SHORT_GND), "ERR(SHORT_GND)"},
    {egtWord(0, 25, MAX31855_FAULT_SHORT_VCC), "ERR(SHORT_VCC)"},
    {egtWord(0, 25, MAX31855_FAULT_OPEN | MAX31855_FAULT_SHORT_VCC), "ERR(OPEN SHORT_VCC)"},
    {egtWord(0, 25, 7), "ERR(OPEN SHORT_GND SHORT_VCC)"},
    {0x00000000u, "ERR(SPI/WIRING)"},                                  // DO stuck low / chip unpowered
    {0xFFFFFFFFu, "ERR(SPI/WIRING)"},                                  // DO open (pull-up)
    {egtWord(450, 25) | (1u << 17), "ERR(SPI/WIRING)"},                // reserved D17 set
    {egtWord(450, 25) | (1u << 3), "ERR(SPI/WIRING)"},                 // reserved D3 set
    {egtWord(450, 25) | (1u << 16), "ERR(SPI/WIRING)"},                // fault flag without a fault bit
    {egtWord(450, 25) | MAX31855_FAULT_OPEN, "ERR(SPI/WIRING)"},       // fault bit without the fault flag
    {(0x1FFFu << 18) | ((uint32_t)(25 * 16) << 4), "ERR(SPI/WIRING)"}, // 2047.75 C over-range code
    {egtWord(450, 127), "ERR(SPI/WIRING)"},                            // cold junction out of range
    {egtWord(-50.25, 25), "ERR(SPI/WIRING)"},                          // thermocouple below -50 C
  };
  for (auto& b : bad) {
    simEgtFixedWord = b.w;
    uint32_t t = egtWaitValid(false, 1000);
    CHECK(t >= 480 && t <= 721, "0x%08X: EGT invalid %u ms after the change (ok holds <= 600 ms after the last good frame)", b.w, t);
    runMs(600);
    std::string w = lastWebData(); auto sd = lastSdDataRow();
    CHECK(webField(w, "EGT") == b.egt && webField(w, "dEGT") == "0.0" && webField(w, "PEGT") == "-",
          "0x%08X -> EGT=%s dEGT=%s PEGT=%s (want %s)", b.w, webField(w, "EGT").c_str(), webField(w, "dEGT").c_str(), webField(w, "PEGT").c_str(), b.egt);
    CHECK(sd.size() > 3 && sd[2].empty() && sd[3].empty(), "0x%08X: SD row egtC/dEgtCps empty", b.w);
    size_t m = lines.size(); cmd("status");
    bool st = false; for (auto& l : since(m)) if (starts(l.s, std::string("EGT=") + b.egt + " | dEGT=0.0 | RPM=")) st = true;
    CHECK(st, "0x%08X: status line EGT=%s", b.w, b.egt);
    simEgtFixedWord = -1;
    t = egtWaitValid(true, 1000);
    CHECK(t <= 241, "valid again %u ms after good frames return (2 agreeing frames)", t);
  }
  struct { double tc; const char* egt; } good[] = {{123.5, "123.5C"}, {-12.5, "-12.5C"}, {-49.75, "-49.8C"}, {1349.5, "1349.5C"}, {25.0, "25.0C"}};
  for (auto& g : good) {
    simEgtFixedWord = egtWord(g.tc, 25);
    runMs(1500);
    std::string w = lastWebData();
    CHECK(egt.ok && webField(w, "EGT") == g.egt && webField(w, "PEGT") == std::string(g.egt).substr(0, strlen(g.egt) - 1),
          "good frame %.2f C -> EGT=%s PEGT=%s", g.tc, webField(w, "EGT").c_str(), webField(w, "PEGT").c_str());
  }
}

// ---- E02: rising EGT, fuel on: trip time, report, latch ----
static void egtRampWords(double fromC, double rateCps, double toC) {
  uint64_t t0 = sim_us;
  simEgtHook = [t0, fromC, rateCps, toC] { simEgtC = std::min(toC, fromC + rateCps * (double)(sim_us - t0) / 1e6); };
}
static void sc_egt_e02_ramp() {
  for (double rate : {25.0, 100.0}) {
    char nm[80]; snprintf(nm, sizeof(nm), "absolute limit 800 C (pegtmax 1200), %.0f C/s", rate);
    subCase(nm, [rate] {
      boot(); waitEgtOk(); cmd("set pegtmax 1200");
      settleEgt(700); startFuel(1300);
      size_t m = lines.size(); uint64_t tCross = sim_us + (uint64_t)(100.0 / rate * 1e6);   // 700 -> 800 C
      egtRampWords(700, rate, 1300);
      for (int i = 0; i < 10000 && tripCode == 0; i++) runMs(1);
      auto e2 = since(m, "ERR:E02|PEGT=");
      CHECK(e2.size() == 1, "one ERR:E02 line (%zu)", e2.size());
      if (e2.empty()) return;
      double d = ((double)e2[0].t_us - (double)tCross) / 1e3, c = egtNum(e2[0].s, "|EGT=");
      CHECK(d > 0 && d <= 360.5, "E02 %.1f ms after the true EGT crossed 800 C (<= 3 read periods): %s", d, e2[0].s.c_str());
      CHECK(c > 800.0 && c <= 800.0 + rate * 0.36, "the report shows the sample over the limit (EGT=%.1f)", c);
      std::string egtTxt = e2[0].s.substr(e2[0].s.find("|EGT=") + 5);
      CHECK(tripCode == 2 && fuelPadsOff() && pumpUs == 1000 && hasLine(m, "EV:A03|EGT=" + egtTxt), "latched, fuel cut, purge line EV:A03|EGT=%s", egtTxt.c_str());
      simEgtHook = nullptr; simEgtC = 300; runMs(3000);
      size_t m2 = lines.size(); cmd("valve1 on");
      CHECK(countSince(m, "ERR:E02") == 1 && hasLine(m2, "ERR:REFUSED|TRIP_LATCHED|valve1 on"), "reported once, latched until ack");
    });
  }
  for (double rate : {25.0, 1000.0}) {
    char nm[80]; snprintf(nm, sizeof(nm), "projection (pegtmax 740), %.0f C/s from 300 C", rate);
    subCase(nm, [rate] {
      boot(); waitEgtOk();
      settleEgt(300); startFuel(1300);
      size_t m = lines.size(); uint64_t t740 = sim_us + (uint64_t)(440.0 / rate * 1e6);
      egtRampWords(300, rate, 1300);
      for (int i = 0; i < 30000 && tripCode == 0; i++) runMs(1);
      auto e2 = since(m, "ERR:E02|PEGT=");
      CHECK(e2.size() == 1, "one ERR:E02 line (%zu)", e2.size());
      if (e2.empty()) return;
      double p = egtNum(e2[0].s, "PEGT="), c = egtNum(e2[0].s, "|EGT=");
      CHECK(p > 740.0 && c < 740.0 && e2[0].t_us < t740, "trip on the projection before the true EGT reaches 740 C: %s (%.0f ms early)",
            e2[0].s.c_str(), ((double)t740 - (double)e2[0].t_us) / 1e3);
      CHECK(tripCode == 2 && fuelPadsOff(), "latched, fuel cut");
    });
  }
}

// ---- E02: every 2nd frame reads 250 C low (marginal DO line) - the hot half still trips ----
static void sc_egt_e02_alternating() {
  boot(); waitEgtOk(); cmd("set pegtmax 1200");
  settleEgt(600); startFuel(1300);
  size_t m = lines.size(); uint64_t t0 = sim_us, tCross = t0 + 2000000;   // 600 -> 800 at 100 C/s
  int n = 0;
  simEgtHook = [&n, t0] { double tr = std::min(1300.0, 600.0 + 100.0 * (double)(sim_us - t0) / 1e6); simEgtC = (n++ % 2) ? tr - 250.0 : tr; };
  for (int i = 0; i < 10000 && tripCode == 0; i++) runMs(1);
  auto e2 = since(m, "ERR:E02|PEGT=");
  CHECK(e2.size() == 1, "one ERR:E02 line (%zu)", e2.size());
  if (e2.empty()) return;
  double d = ((double)e2[0].t_us - (double)tCross) / 1e3;
  CHECK(d > 0 && d <= 720.5, "E02 %.1f ms after the true EGT crossed 800 C (<= 6 read periods): %s", d, e2[0].s.c_str());
  CHECK(egtNum(e2[0].s, "|EGT=") > 800.0 && countSince(m, "ERR:E03") == 0, "report shows the hot sample, no E03 (all frames good)");
}

// ---- glitches next to faults (fuel on): no trip, the shown EGT keeps the true value ----
static void sc_egt_glitch() {
  subCase("450 C: plausible / bit-shifted / over-range glitches beside FAULT frames", [] {
    boot(); waitEgtOk(); settleEgt(450); startFuel(1300);
    const uint32_t G = egtWord(450, 25), F = egtWord(0, 25, MAX31855_FAULT_OPEN), F2 = egtWord(0, 25, MAX31855_FAULT_SHORT_GND);
    struct { const char* what; std::vector<uint32_t> w; double maxDev; } seq[] = {
      {"single +400 C frame after a fault", {G, F, egtWord(850, 25), G, G}, 0.5},
      {"single +400 C frame between two faults", {G, F, egtWord(850, 25), F2, G, G}, 0.5},
      {"two different wrong frames (+400 / -300) beside faults", {G, F, egtWord(850, 25), egtWord(150, 25), F, G, G}, 0.5},
      {"bit-shifted words (missed edge, extra edge) beside a fault", {G, F, G << 1, G >> 1, F, G, G}, 0.5},
      {"2047.75 C over-range word beside a fault", {G, F, (0x1FFFu << 18) | (400u << 4), F, G, G}, 0.5},
      {"fault burst (> 600 ms gap), first frame after it +99 C", {G, F, F, F, F, F, F, egtWord(549, 25), G, G, G}, 0.5},
    };
    for (auto& s : seq) {
      size_t m = lines.size();
      for (uint32_t w : s.w) simEgtWords.push_back(w);
      double dev = 0; bool everInvalid = false;
      for (int i = 0; i < 2500; i++) { runMs(1); if (egt.ok) dev = std::max(dev, fabs(egt.c - 450.0)); else everInvalid = true; }
      CHECK(countSince(m, "ERR:E0") == 0 && tripCode == 0, "%s: no trip", s.what);
      CHECK(dev <= s.maxDev, "%s: shown EGT within %.1f C of 450 (max dev %.2f, invalid for a while: %d)", s.what, s.maxDev, dev, (int)everInvalid);
    }
    CHECK(fuelOn() && valve1Cmd, "fuel still on");
  });
  subCase("650 C (near PEGT 740): first frames after a fault burst +69 / +99 C", [] {
    boot(); waitEgtOk(); settleEgt(650); startFuel(1300);
    const uint32_t G = egtWord(650, 25), F = egtWord(0, 25, MAX31855_FAULT_OPEN);
    for (double g : {69.0, 99.0}) {
      size_t m = lines.size();
      for (uint32_t w : {G, F, F, F, F, F, F, G, egtWord(650 + g, 25), G, G, G}) simEgtWords.push_back(w);
      double maxC = 0; int provisional = 0; float lastC = 650;
      for (int i = 0; i < 3000; i++) { runMs(1); if (egt.ok) { if (egt.c != lastC && egt.c > 700) provisional++; lastC = egt.c; maxC = std::max(maxC, (double)egt.c); } }
      CHECK(countSince(m, "ERR:E0") == 0 && tripCode == 0, "+%.0f C as the 2nd frame after the burst: no trip (max shown %.1f C)", g, maxC);
      CHECK(provisional <= 1, "+%.0f C: shown for at most one (provisional) sample (%d)", g, provisional);
    }
  });
}

// ---- E03: EGT invalid with fuel on; latch; no trip with fuel off or during ESC calibration; flapping sensor ----
static void sc_egt_e03() {
  struct { const char* what; int64_t word; const char* reply; } inv[] = {
    {"OPEN fault frames", (int64_t)egtWord(0, 25, MAX31855_FAULT_OPEN), "ERR:E03|EGT_INVALID|FAULT=OPEN"},
    {"all-zero words (DO stuck low)", 0, "ERR:E03|EGT_INVALID|FAULT=SPI/WIRING"},
  };
  for (auto& v : inv) {
    subCase(std::string("fuel on, ") + v.what, [&v] {
      boot(); waitEgtOk(); startFuel(1300);
      size_t m = lines.size();
      simEgtFixedWord = v.word;
      uint32_t tInv = egtWaitValid(false, 1000);
      uint64_t tInvUs = sim_us;
      for (int i = 0; i < 3000 && tripCode == 0; i++) runMs(1);
      auto e3 = since(m, "ERR:E03|");
      CHECK(e3.size() == 1 && e3[0].s == v.reply, "'%s' (%s)", v.reply, e3.empty() ? "-" : e3[0].s.c_str());
      if (e3.empty()) return;
      double d = ((double)e3[0].t_us - (double)tInvUs) / 1e3;
      CHECK(tInv <= 721 && d <= 1000.5, "EGT invalid %u ms after the change, E03 %.1f ms after that (<= 1000)", tInv, d);
      CHECK(tripCode == 3 && fuelPadsOff() && hasLine(m, "EV:A03|EGT=ERR") && sdEventsContaining(v.reply) == 1,
            "latched, fuel cut, fail-closed purge, logged to SD");
      runMs(3000);
      simEgtFixedWord = -1; runMs(1000);
      size_t m2 = lines.size(); cmd("valve1 on"); cmd("pump 1300");
      CHECK(countSince(m, "ERR:E03") == 1 && hasLine(m2, "ERR:REFUSED|TRIP_LATCHED|valve1 on") && hasLine(m2, "ERR:REFUSED|TRIP_LATCHED|pump"),
            "reported once; latched after the sensor recovered");
      m2 = lines.size(); cmd("ack");
      CHECK(hasLine(m2, "EV:ACK|E03") && tripCode == 0, "ack clears it");
    });
  }
  subCase("fuel off: invalid 10 s idle and 5 s with the starter alone -> no trip", [] {
    boot(); waitEgtOk();
    size_t m = lines.size();
    simEgtFault = MAX31855_FAULT_SHORT_GND; runMs(10000);
    cmd("starter 1300"); runMs(5000); cmd("starter off"); runMs(1500);
    CHECK(countSince(m, "ERR:E0") == 0 && tripCode == 0 && webField(lastWebData(), "EGT") == "ERR(SHORT_GND)", "no trip, EGT=ERR(SHORT_GND)");
  });
  subCase("ESC calibration with the EGT invalid -> no E03 (pump ESC at 2000 us, valves closed)", [] {
    boot(); waitEgtOk();
    simEgtFault = MAX31855_FAULT_OPEN; egtWaitValid(false, 1000);
    size_t m = lines.size(); cmd("esccal start");
    CHECK(escCalActive && fuelOn() && !tripFuelOn(), "calibration running (fuelOn() true, tripFuelOn() false)");
    runMs(7000);
    CHECK(!escCalActive && countSince(m, "ERR:E0") == 0 && tripCode == 0, "no trip during or after the calibration");
  });
  subCase("ESC calibration with a valid EGT over the limit -> E02 still active", [] {
    boot(); waitEgtOk(); settleEgt(900);
    size_t m = lines.size(); cmd("esccal start");
    runMs(300);
    CHECK(countSince(m, "ERR:E02|PEGT=") == 1 && tripCode == 2 && !escCalActive, "E02 trips, calibration stopped");
  });
  subCase("flapping sensor: 2 good + 4 FAULT frames repeating (EGT never invalid 1 s)", [] {
    boot(); waitEgtOk(); settleEgt(300); startFuel(1300);
    size_t m = lines.size(); uint64_t t0 = sim_us;
    int n = 0;
    simEgtHook = [&n] { simEgtFault = (n++ % 6) < 2 ? 0 : MAX31855_FAULT_OPEN; };
    uint32_t inv = 0, maxInv = 0;
    for (int i = 0; i < 6000 && tripCode == 0; i++) { runMs(1); inv = egt.ok ? 0 : inv + 1; maxInv = std::max(maxInv, inv); }
    auto e3 = since(m, "ERR:E03|");
    CHECK(e3.size() == 1 && e3[0].s == "ERR:E03|EGT_INVALID|FAULT=OPEN" && maxInv < 1000,
          "E03 %.0f ms after the flapping began (continuous invalid at most %u ms)", e3.empty() ? -1.0 : (e3[0].t_us - t0) / 1e3, maxInv);
    CHECK(!e3.empty() && e3[0].t_us - t0 <= 2900000, "within 24 reads");
  });
  subCase("strict alternation (12 of 24 bad) and a 5-frame burst: no trip", [] {
    boot(); waitEgtOk(); settleEgt(300); startFuel(1300);
    size_t m = lines.size();
    int n = 0;
    simEgtHook = [&n] { simEgtFault = (n++ % 2) ? MAX31855_FAULT_OPEN : 0; };
    runMs(10000);
    simEgtHook = nullptr; simEgtFault = 0; runMs(3000);
    const uint32_t F = egtWord(0, 25, MAX31855_FAULT_OPEN);
    for (int i = 0; i < 5; i++) simEgtWords.push_back(F);
    runMs(5000);
    CHECK(countSince(m, "ERR:E0") == 0 && tripCode == 0 && fuelOn(), "no trip, fuel still on");
  });
}

// ---- fuel commands refused while the EGT is invalid; accepted again once it is valid ----
static void sc_egt_refusals() {
  boot(); waitEgtOk(); runMs(200);
  simEgtFixedWord = 0;   // all-zero words
  runMs(700);
  CHECK(!egt.ok, "EGT invalid 700 ms after the frames went bad");
  struct { const char* c; const char* r; } ref[] = {
    {"valve1 on", "ERR:REFUSED|EGT_INVALID|valve1 on"}, {"valve2 on", "ERR:REFUSED|EGT_INVALID|valve2 on"},
    {"pump 1300", "ERR:REFUSED|EGT_INVALID|pump"}, {"pump 1500", "ERR:REFUSED|EGT_INVALID|pump"}};
  for (auto& r : ref) {
    size_t m = lines.size(); cmd(r.c);
    auto nt = nonTelemetry(m);
    CHECK(hasLine(m, r.r) && nt.size() == 2, "'%s' -> %s (and nothing else)", r.c, r.r);
  }
  CHECK(!valve1Cmd && !valve2Cmd && pumpTargetUs == 1000 && fuelPadsOff(), "nothing energised");
  size_t m = lines.size(); cmd("starter 1200"); cmd("ign on");
  CHECK(hasLine(m, "STARTER=1200") && ignCmd, "starter and igniter are not fuel: accepted");
  cmd("ign off"); cmd("starter off"); runMs(1500);
  simEgtFixedWord = -1;
  uint32_t t = egtWaitValid(true, 1000);
  m = lines.size(); cmd("valve1 on"); cmd("pump 1300");
  CHECK(t <= 241 && hasLine(m, "VALVE1 ON") && countSince(m, "ERR:REFUSED") == 0 && valve1Cmd && pumpTargetUs == 1300,
        "valid again after %u ms -> accepted", t);
}

// ---- estop with the EGT invalid: fail-closed purge, ended by the 60 s rule ----
static void sc_egt_estop_purge() {
  loopStepUs = 1000;
  simResetReason = ESP_RST_SW;    // a reset other than power-on: the engine may still be hot
  boot(); waitEgtOk();
  simEgtFixedWord = 0xFFFFFFFF;   // DO open
  egtWaitValid(false, 1000);
  size_t m = lines.size(); uint64_t t0 = sim_us;
  cmd("estop");
  CHECK(hasLine(m, "EV:A03|EGT=ERR") && countSince(m, "EV:A0") == 1 && purgeActive && startTargetUs == 1300, "EV:A03|EGT=ERR, purge at 1300 us");
  runMs(1000);
  std::string w = lastWebData();
  CHECK(webField(w, "EGT") == "ERR(SPI/WIRING)" && webField(w, "PURGE") == "1", "EGT=ERR(SPI/WIRING) PURGE=1");
  runMs(58500);
  CHECK(purgeActive, "still purging at 59.5 s");
  runMs(1500);
  auto a6 = since(m, "EV:A06");
  CHECK(a6.size() == 1 && a6[0].s == "EV:A06|COOL_TIMEOUT" && a6[0].t_us - t0 >= 59999000 && a6[0].t_us - t0 <= 60010000,
        "EV:A06|COOL_TIMEOUT after %.3f s (60 s rule, -1 ms millis() truncation)", a6.empty() ? -1.0 : (a6[0].t_us - t0) / 1e6);
  CHECK(!purgeActive && startTargetUs == 1000 && countSince(m, "ERR:E0") == 0, "starter off, no trip (fuel was off)");
}

// ---- the projection limit applies only above 100 C ----
static void sc_egt_pegt_100() {
  boot(); waitEgtOk(); cmd("set pegtmax 300");
  startFuel(1300);
  size_t m = lines.size(); uint64_t t0 = sim_us, tHold = t0 + 730000, tUp = tHold + 3000000;
  simEgtHook = [t0, tHold, tUp] {
    if (sim_us < tHold) simEgtC = 25.0 + 100.0 * (double)(sim_us - t0) / 1e6;
    else if (sim_us < tUp) simEgtC = 98.0;
    else simEgtC = 98.0 + 100.0 * (double)(sim_us - tUp) / 1e6;
  };
  int overBelow100 = 0; uint32_t lastRead = egt.lastReadMs; float maxProj = 0;
  while (sim_us < tUp) {
    runMs(1);
    if (egt.lastReadMs != lastRead) {
      lastRead = egt.lastReadMs;
      if (egt.ok && egt.c <= 100.0f && egt.cProjected3s > pegtLimit) overBelow100++;
      if (egt.ok) maxProj = std::max(maxProj, egt.cProjected3s);
    }
  }
  CHECK(overBelow100 >= 2 && countSince(m, "ERR:E0") == 0,
        "%d samples with EGT <= 100 C and PEGT > 300 C (max %.1f): no trip", overBelow100, maxProj);
  for (int i = 0; i < 3000 && tripCode == 0; i++) runMs(1);
  auto e2 = since(m, "ERR:E02|PEGT=");
  CHECK(e2.size() == 1 && egtNum(e2[0].s, "|EGT=") > 100.0 && egtNum(e2[0].s, "PEGT=") > 300.0, "above 100 C it trips: %s",
        e2.empty() ? "-" : e2[0].s.c_str());
}

// ---- +-0.5 C noise just under the limits, fuel on: no trip ----
static void sc_egt_noise() {
  struct { const char* what; const char* set; double c; uint32_t s; } cs[] = {
    {"EGT 799.25 +- 0.5 C, egtmax 800 (pegtmax 1200), 1 h", "set pegtmax 1200", 799.25, 3600},
    {"EGT 732 +- 0.5 C (PEGT_MAX - 8 C), defaults, 1 h", nullptr, 732.0, 3600},
    {"EGT 730 +- 0.5 C (PEGT_MAX - 10 C), defaults, 1 h", nullptr, 730.0, 3600},
  };
  for (auto& k : cs) {
    subCase(k.what, [&k] {
      loopStepUs = 1000;
      boot(); waitEgtOk(); if (k.set) cmd(k.set);
      settleEgt(k.c); startFuel(1300);
      size_t m = lines.size(); egtLcg = 777;
      double base = k.c;
      simEgtHook = [base] { simEgtC = base - 0.5 + egtUni(); };
      float maxC = 0, maxP = 0; uint32_t lastRead = egt.lastReadMs;
      uint64_t end = sim_us + (uint64_t)k.s * 1000000ULL;
      while (sim_us < end && tripCode == 0) {
        runMs(10);
        if (egt.lastReadMs != lastRead && egt.ok) { lastRead = egt.lastReadMs; maxC = std::max(maxC, egt.c); maxP = std::max(maxP, egt.cProjected3s); }
      }
      CHECK(countSince(m, "ERR:E0") == 0 && tripCode == 0 && fuelOn() && sim_us >= end, "no trip for %.0f s, %u frames (max EGT %.2f, max PEGT %.2f)", (sim_us - (end - (uint64_t)k.s * 1000000ULL)) / 1e6, egtGuard.goodFrames(), maxC, maxP);
    });
  }
}

// ---- loose connector with fuel on: valid-looking frames between fault bursts never confirm a sample -> E03 UNCONFIRMED ----
static int e03uIdx = 0;
static void sc_egt_e03_unconfirmed() {
  loopStepUs = 2000;
  boot(); waitEgtOk(); settleEgt(600);
  startFuel(1300);
  size_t m = lines.size();
  simEgtHook = [] {   // 5 OPEN frames, then H L H L H H (L = 400 C low glitch), repeated
    const char s = "FFFFFHLHLHH"[e03uIdx++ % 11];
    if (s == 'F') simEgtFault = MAX31855_FAULT_OPEN; else { simEgtFault = 0; simEgtC = s == 'H' ? 600 : 200; }
  };
  runMs(5000);
  simEgtHook = nullptr;
  auto e3 = since(m, "ERR:E03|");
  CHECK(e3.size() == 1 && e3[0].s == "ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED", "one ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED (%s)", e3.empty() ? "-" : e3[0].s.c_str());
  CHECK(tripCode == 3 && fuelPadsOff(), "E03 latched, fuel off");
  CHECK(sdEventsContaining("ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED") == 1, "logged to SD");
}

// ---- E03 UNCONFIRMED: the purge decision does not use the rejected EGT value (last provisional pair low or high) ----
static void sc_egt_e03_unconfirmed_purge() {
  struct V { const char* pat; const char* what; };
  for (V v : {V{"FFFFFHLHLHLL", "last provisional pair low (40 C)"}, V{"FFFFFHLHLHH", "last provisional pair high (700 C)"}}) {
    subCase(std::string("true EGT 700 C, ") + v.what + ": E03, purge", [v] {
      static const char* pat; pat = v.pat;
      loopStepUs = 2000;
      boot(); waitEgtOk(); settleEgt(700);
      startFuel(1300); runMs(2000);
      size_t m = lines.size(); e03uIdx = 0;
      simEgtHook = [] {
        const char s = pat[e03uIdx++ % strlen(pat)];
        if (s == 'F') simEgtFault = MAX31855_FAULT_OPEN; else { simEgtFault = 0; simEgtC = s == 'H' ? 700 : 40; }
      };
      runMs(5000);
      auto e3 = since(m, "ERR:E03|"); auto ev = since(m, "EV:A0");
      CHECK(e3.size() == 1 && e3[0].s == "ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED", "one E03 UNCONFIRMED (%s)", e3.empty() ? "-" : e3[0].s.c_str());
      CHECK(ev.size() == 1 && ev[0].s == "EV:A03|EGT=ERR", "EV:A03|EGT=ERR (%s)", ev.empty() ? "-" : ev[0].s.c_str());
      runMs(20000);
      CHECK(purgeActive && startTargetUs == PURGE_STARTER_US && near(padOut(PIN_ESC_START), PURGE_STARTER_US) && fuelPadsOff(),
            "purge running at %d us 20 s later (purge %d, pad %ld)", PURGE_STARTER_US, (int)purgeActive, padOut(PIN_ESC_START));
      simEgtHook = nullptr;
    });
  }
  subCase("starter running at 1100 us, last provisional pair low: E03 raises it to the purge speed", [] {
    loopStepUs = 2000;
    boot(); waitEgtOk(); settleEgt(700);
    startFuel(1300, 1100); runMs(2000);
    size_t m = lines.size(); e03uIdx = 0;
    simEgtHook = [] {
      const char s = "FFFFFHLHLHLL"[e03uIdx++ % 12];
      if (s == 'F') simEgtFault = MAX31855_FAULT_OPEN; else { simEgtFault = 0; simEgtC = s == 'H' ? 700 : 40; }
    };
    runMs(5000);
    auto ev = since(m, "EV:A0");
    CHECK(ev.size() == 1 && ev[0].s == "EV:A03|START=1300" && purgeActive && startTargetUs == PURGE_STARTER_US,
          "EV:A03|START=1300, purge armed (%s, purge %d)", ev.empty() ? "-" : ev[0].s.c_str(), (int)purgeActive);
    simEgtHook = nullptr;
  });
}
