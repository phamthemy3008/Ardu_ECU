// Serial output never blocks the control loop (UART model of core 3.3.11, see harness.cpp), STOP lines, E-stop button.
// Pasted text arrives at 115200 baud (one byte per 86.8 us) into a driver ring of 1024 + 128 (FIFO) bytes; bytes that
// find the ring full are lost (counted), like the IDF UART driver.
static std::string serPaste; static size_t serPastePos = 0; static uint64_t serRxLost = 0;
static size_t serMarkPos = 0; static uint64_t serMarkUs = 0;   // time at which byte serMarkPos - 1 arrived
static SimTimer* serRxTimer = nullptr;
static void serRxTick(void*) {
  if (serPastePos >= serPaste.size()) return;
  if (Serial.rx.size() < 1024 + 128) Serial.rx.push_back(serPaste[serPastePos]); else serRxLost++;
  if (++serPastePos == serMarkPos) serMarkUs = sim_us;
}
static void serPasteStart(const std::string& text, size_t markPos = 0) {
  serPaste = text; serPastePos = 0; serRxLost = 0; serMarkPos = markPos; serMarkUs = 0;
  if (!serRxTimer) { esp_timer_create_args_t a = {}; a.callback = serRxTick; a.name = "ser_rx"; esp_timer_create(&a, &serRxTimer); esp_timer_start_periodic(serRxTimer, 87); }
}
static bool serPasteDone() { return serPastePos >= serPaste.size(); }
static uint64_t serLoopMaxUs = 0;
static void serRunMs(uint32_t ms) {
  uint64_t end = sim_us + (uint64_t)ms * 1000ULL;
  while (sim_us < end && !simPanicked) {
    uint64_t t0 = sim_us; loopOnce(); uint64_t d = sim_us - t0; if (d > serLoopMaxUs) serLoopMaxUs = d;
    loopAdvance(loopStepUs); flushOut();
  }
}
// Button input LOW pulses: period periodUs, LOW lowUs, first pulse at t0, input HIGH again from endUs on. The timer
// fires at each edge (microsecond resolution), so reads inside a supervisor tick see the exact level.
static double btnPulseP = 0, btnPulseW = 0; static uint64_t btnPulseT0 = 0, btnPulseEnd = 0; static SimTimer* btnPulseTim = nullptr;
static void btnPulseEdge(void*) {
  if (sim_us >= btnPulseEnd) { pinInput[PIN_BUTTON] = HIGH; btnPulseTim->active = false; return; }
  const double rel = (double)(sim_us - btnPulseT0), k = floor(rel / btnPulseP), ph = rel - k * btnPulseP;
  const bool low = ph < btnPulseW;
  pinInput[PIN_BUTTON] = low ? LOW : HIGH;
  uint64_t next = (uint64_t)ceil((double)btnPulseT0 + k * btnPulseP + (low ? btnPulseW : btnPulseP));
  if (next <= sim_us) next = sim_us + 1;
  btnPulseTim->next_us = next < btnPulseEnd ? next : btnPulseEnd;
}
static void btnPulses(double periodUs, double lowUs, uint64_t t0, uint64_t endUs) {
  btnPulseP = periodUs; btnPulseW = lowUs; btnPulseT0 = t0; btnPulseEnd = endUs;
  if (!btnPulseTim) { esp_timer_create_args_t a = {}; a.callback = btnPulseEdge; a.name = "btn_pulse"; esp_timer_create(&a, &btnPulseTim); }
  btnPulseTim->period_us = 1; btnPulseTim->next_us = t0 > sim_us ? t0 : sim_us; btnPulseTim->active = true;
}
static uint64_t btnSupNextTickUs() { for (SimTimer* t : simTimers) if (t->active && t->name == "ecu_sup") return t->next_us; return 0; }
static void runUntilUs(uint64_t t) { while (sim_us < t && !simPanicked) { loopOnce(); loopAdvance(loopStepUs); flushOut(); } }
static std::string serRepeat(const std::string& line, int n) { std::string s; for (int i = 0; i < n; i++) { s += line; s += '\n'; } return s; }
// first time >= t (us) at which pin was written with a value matching pred; -1 = never
static double serFirstPinUs(uint64_t t, int pin, const std::function<bool(long)>& pred) {
  for (auto& e : pinLog) if (e.t_us >= t && e.pin == pin && pred(e.value)) return (double)(e.t_us - t);
  return -1;
}
static double serFirstLineUs(uint64_t t, const std::string& prefix) {
  for (auto& l : lines) if (l.t_us >= t && starts(l.s, prefix)) return (double)(l.t_us - t);
  return -1;
}
static long serDroppedSum(size_t m) { long n = 0; for (auto& l : since(m, "EV:RX_BUSY|DROPPED=")) n += atol(l.s.c_str() + 19); return n; }
static long serStatusField(const std::string& k) {   // value of " | <k>=" in the last plain status reply
  for (size_t i = lines.size(); i-- > 0;) {
    const std::string& s = lines[i].s;
    size_t p = s.find(" | " + k + "=");
    if (starts(s, "EGT=") && p != std::string::npos) return atol(s.c_str() + p + 4 + k.size());
  }
  return -999999;
}
// both availableForWrite() models: the measured formula, and the worst case capped at 2020 B while the ring is not empty
static void serBothModes(const std::string& tag, const std::function<void()>& fn) {
  for (int cap = 0; cap < 2; cap++) subCase(tag + (cap ? " [avail capped 2020]" : " [avail formula]"), [cap, fn] {
    simTxUsPerByte = 1e6 / 11520.0; simTxCap2020 = cap != 0; fn();
  });
}

// ---- burst of pasted lines while the engine runs on fuel: the loop never waits for the UART ----
static void sc_ser_burst() {
  // STOP floods (thousands of identical STOP lines, each one prints its EV line) have their own limits: a write may wait
  // for ring room up to 3 ms and a loop pass up to 5 ms; every other burst: no write waits longer than 2 ms
  struct V { const char* tag; std::string text; bool stopBurst; double writeLimUs = 2000, passLimUs = 0; };
  std::string mixed;
  for (int i = 0; i < 20; i++) mixed += "status\nshowcfg\nx\ngetcfg\nhelp\nrpmdetail\nsdstatus\ncfg\nset maxrpm 160000\nhb\n";
  std::string cfg; for (int i = 0; i < 250; i++) cfg += (i % 50 == 49) ? "hb\n" : "cfg\n";   // dashboard heartbeat in the paste
  const V vs[] = {{"cfg x250", cfg, false}, {"showcfg x120", serRepeat("showcfg", 120), false}, {"help x200", serRepeat("help", 200), false},
                  {"x x300", serRepeat("x", 300), false}, {"pump off x100", serRepeat("pump off", 100), true},
                  {"valve2 off x100", serRepeat("valve2 off", 100), true}, {"mixed paste", mixed, false},
                  {"off x3000", serRepeat("off", 3000), true, 3000, 5000}, {"estop x1500", serRepeat("estop", 1500), true, 3000, 5000},
                  {"alloff x1500", serRepeat("alloff", 1500), true, 3000, 5000}};
  for (const V& v : vs) {
    serBothModes(v.tag, [v] {
      boot(); engStart(100000); cmd("valve2 on"); sendRaw("hb"); runMs(5);
      static SimTimer* hbT = nullptr;                                   // dashboard heartbeat once the paste is in
      esp_timer_create_args_t a = {}; a.name = "hb";
      a.callback = [](void*) { if (serPasteDone()) { for (char c : std::string("hb\n")) Serial.rx.push_back(c); } };
      esp_timer_create(&a, &hbT); esp_timer_start_periodic(hbT, 500000);
      rpmResetStats(); simTxMaxBlockUs = 0; serLoopMaxUs = 0;
      size_t m = lines.size(); const uint64_t t0 = sim_us; const uint64_t tx0 = Serial.txBytes;
      serPasteStart(v.text);
      serRunMs(3000);
      const long dropped = serDroppedSum(m);
      int executed = 0;
      for (auto& l : since(m, "-> [RX Received]: ")) if (l.s != "-> [RX Received]: hb") executed++;
      printf("      [%s] longest loop pass %.2f ms | longest write %.2f ms | RPM service gap %.2f ms | TX %.1f kB | lines executed %d, "
             "not executed %ld (%d EV:RX_BUSY) | rx lost %llu | E05 %d E04 %d panic %d\n", v.tag, serLoopMaxUs / 1e3,
             simTxMaxBlockUs / 1e3, rpmSvcGapMaxUs / 1e3, (Serial.txBytes - tx0) / 1e3, executed, dropped, countSince(m, "EV:RX_BUSY"),
             (unsigned long long)serRxLost, countSince(m, "ERR:E05"), countSince(m, "ERR:E04"), (int)simPanicked);
      CHECK(!simPanicked && countSince(m, "ERR:E05") == 0 && countSince(m, "ERR:E04") == 0 && tripCode == 0, "no E05 / E04 / task-WDT reset");
      CHECK(simTxMaxBlockUs <= v.writeLimUs, "longest wait inside one serial write %.2f ms <= %.0f ms", simTxMaxBlockUs / 1e3, v.writeLimUs / 1e3);
      if (v.passLimUs > 0) CHECK(serLoopMaxUs <= v.passLimUs, "longest loop pass %.2f ms <= %.0f ms", serLoopMaxUs / 1e3, v.passLimUs / 1e3);
      CHECK(rpmSvcGapMaxUs <= 10000, "RPM service gap %.2f ms <= 10 ms", rpmSvcGapMaxUs / 1e3);
      CHECK(serRxLost == 0, "RX ring never overflows (%llu bytes lost)", (unsigned long long)serRxLost);
      if (!v.stopBurst) {
        CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && padOut(PIN_ESC_PUMP) > 1200, "engine still on fuel");
        const int sent = (int)std::count(v.text.begin(), v.text.end(), '\n');
        int hbs = 0; for (size_t p = 0; (p = v.text.find("hb\n", p)) != std::string::npos; p += 3) if (p == 0 || v.text[p - 1] == '\n') hbs++;
        CHECK(executed + dropped == sent - hbs, "every line executed or reported: %d executed + %ld not executed = %d lines", executed, dropped, sent - hbs);
        CHECK(dropped == 0 || countSince(m, "ERR:REFUSED|BUSY|") >= 1, "the first line not executed is answered ERR:REFUSED|BUSY|<word>");
        cmd("status");
        CHECK(serStatusField("rxdrop") == dropped && serStatusField("txmin") >= 0 && serStatusField("txmin") < 4096,
              "status: rxdrop=%ld (expected %ld) txmin=%ld", serStatusField("rxdrop"), dropped, serStatusField("txmin"));
      } else {
        CHECK(!fuelOn() || !strcmp(v.tag, "valve2 off x100"), "STOP burst executed");
        CHECK(countSince(m, "ERR:REFUSED|BUSY") == 0 && dropped == 0, "STOP lines are never refused");
      }
    });
  }
}

// ---- floods of DIFFERENT STOP lines (not coalesced, one EV line each): bounded, outputs off after the first line ----
static void sc_ser_stop_mixed() {
  struct V { const char* tag; std::string text; };
  std::string a, b, c, d;
  for (int i = 0; i < 750; i++) a += "estop\nalloff\n";
  for (int i = 0; i < 300; i++) b += "estop\nvalve1 off\nign off\npump off\nalloff\n";
  for (int i = 0; i < 500; i++) c += "estop\nstatus\n";
  for (int i = 0; i < 500; i++) d += "estop\nestop#00\ncoolstop\n";
  const V vs[] = {{"estop/alloff x750", a}, {"5 STOP words x300", b}, {"estop/status x500", c}, {"estop/estop#00/coolstop x500", d}};
  for (const V& v : vs) for (int hot = 0; hot < 2; hot++) serBothModes(std::string(v.tag) + (hot ? ", EGT 400 C" : ", cold"), [v, hot] {
    boot(); engStart(100000); if (hot) settleEgt(400); cmd("valve2 on"); sendRaw("hb"); runMs(5);
    static SimTimer* hbT = nullptr;                                   // dashboard heartbeat
    esp_timer_create_args_t ha = {}; ha.name = "hb";
    ha.callback = [](void*) { for (char ch : std::string("hb\n")) Serial.rx.push_back(ch); };
    esp_timer_create(&ha, &hbT); esp_timer_start_periodic(hbT, 500000);
    rpmResetStats(); simTxMaxBlockUs = 0; serLoopMaxUs = 0;
    size_t m = lines.size();
    serPasteStart(v.text, 6);                                         // serMarkUs: the first line ("estop") is complete
    serRunMs(4000);
    size_t ser = 0, pad = 0;
    for (size_t i = 0; i < simEvt.size(); i++) {
      if (simEvt[i].t_us < serMarkUs) continue;
      if (!ser && !strcmp(simEvt[i].kind, "serial")) ser = i;
      if (!pad && !strcmp(simEvt[i].kind, "gpio") && simEvt[i].pin == PIN_VALVE_1 && simEvt[i].value == 0) pad = i;
    }
    const double padUs = serFirstPinUs(serMarkUs, PIN_VALVE_1, [](long x) { return x == 0; });
    printf("      [%s%s] longest loop pass %.2f ms | longest write %.2f ms | RPM service gap %.2f ms | rx lost %llu | EV:A0 %d | "
           "valve1 LOW %.0f us after the first line\n", v.tag, hot ? " hot" : " cold", serLoopMaxUs / 1e3, simTxMaxBlockUs / 1e3,
           rpmSvcGapMaxUs / 1e3, (unsigned long long)serRxLost, countSince(m, "EV:A0"), padUs);
    CHECK(pad && ser && pad < ser && padUs >= 0 && padUs < 1000, "first line: valve1 LOW %.0f us after it, before its first serial write", padUs);
    CHECK(!fuelOn() && !ignCmd && fuelPadsOff(), "fuel and igniter off");
    CHECK(!simPanicked && countSince(m, "ERR:E05") == 0 && countSince(m, "ERR:E04") == 0, "no E05 / E04 / task-WDT reset");
    CHECK(serLoopMaxUs <= 60000, "longest loop pass %.2f ms <= 60 ms", serLoopMaxUs / 1e3);
  });
}

// ---- deadlines during a burst: over-speed, estop line, button, running purge ----
static void sc_ser_deadlines() {
  serBothModes("E06 during a 60 x showcfg paste", [] {
    boot(); engStart(150000); rpmResetStats(); simTxMaxBlockUs = 0; serLoopMaxUs = 0;
    const double ts = sim_us / 1e6 + 0.100;
    engSegs.push_back({ts, engAt(ts), 200000, 25000});                // crosses 160k at ts + 0.4 s
    const uint64_t tc = (uint64_t)((ts + 0.4) * 1e6);
    serPasteStart(serRepeat("showcfg", 60) + serRepeat("cfg", 60));
    serRunMs(2000);
    const double e06 = serFirstLineUs(tc, "ERR:E06");
    printf("      E06 %.1f ms after the crossing, longest loop pass %.2f ms, longest write %.2f ms\n", e06 / 1e3, serLoopMaxUs / 1e3, simTxMaxBlockUs / 1e3);
    CHECK(e06 >= 0 && e06 <= 60000 && tripCode == 6 && countSince(0, "ERR:E05") == 0, "E06 %.1f ms after the crossing (<= 60 ms), no E05", e06 / 1e3);
  });
  serBothModes("estop in the middle of a showcfg burst", [] {
    boot(); engStart(100000); serLoopMaxUs = 0;
    const std::string pre = serRepeat("showcfg", 60) + "estop\n";
    serPasteStart(pre + serRepeat("showcfg", 60), pre.size());
    serRunMs(3000);
    const double cut = serFirstPinUs(serMarkUs, PIN_VALVE_1, [](long v) { return v == 0; });
    printf("      estop line complete at %.1f ms; valve1 LOW %.0f us later; EV line %.0f us later\n", serMarkUs / 1e3, cut,
           serFirstLineUs(serMarkUs, "EV:A0"));
    CHECK(serMarkUs > 0 && cut >= 0 && cut <= loopStepUs + 500, "estop acted on within one loop pass (%.0f us)", cut);
    CHECK(countSince(0, "EV:A0") == 1, "one EV line");
  });
  serBothModes("button press 50 ms into a showcfg burst", [] {
    boot(); engStart(100000); serLoopMaxUs = 0;
    static SimTimer* bt = nullptr; static uint64_t tb = 0;
    tb = sim_us + 50000;
    esp_timer_create_args_t a = {}; a.name = "btn";
    a.callback = [](void*) { if (sim_us >= tb) { pinInput[PIN_BUTTON] = LOW; bt->active = false; } };
    esp_timer_create(&a, &bt); esp_timer_start_periodic(bt, 1000);
    size_t m = lines.size();
    serPasteStart(serRepeat("showcfg", 120));
    serRunMs(1000);
    const double cut = serFirstPinUs(tb, PIN_VALVE_1, [](long v) { return v == 0; }), ln = serFirstLineUs(tb, "-> [BUTTON]");
    printf("      press at %.1f ms: valve1 LOW %.1f ms later, [BUTTON] line %.1f ms later\n", tb / 1e3, cut / 1e3, ln / 1e3);
    CHECK(cut >= 0 && cut <= (BTN_DEBOUNCE_MS + 2) * 1000.0 && countSince(m, "-> [BUTTON]") == 1, "button honoured within the debounce time (%.1f ms)", cut / 1e3);
  });
  serBothModes("running purge + cfg x250", [] {
    boot(); engStart(100000); simEgtC = 500; runMs(1500);
    cmd("estop"); runMs(2000);
    CHECK(purgeActive && startTargetUs == PURGE_STARTER_US, "purge running before the burst");
    serLoopMaxUs = 0; simTxMaxBlockUs = 0;
    serPasteStart(serRepeat("cfg", 250));
    serRunMs(10000);
    printf("      longest loop pass %.2f ms, longest write %.2f ms, purge %d, starter pad %ld us\n", serLoopMaxUs / 1e3, simTxMaxBlockUs / 1e3,
           (int)purgeActive, padOut(PIN_ESC_START));
    CHECK(!simPanicked && purgeActive && near(padOut(PIN_ESC_START), PURGE_STARTER_US), "the purge survives the burst");
  });
}

// ---- the dashboard's own sequences never lose a line ----
static void sc_ser_dash_seq() {
  serBothModes("dashboard sequences", [] {
    boot(); sendCrc("getcfg"); sendCrc("help"); runMs(300);
    size_t m0 = 0;
    CHECK(countSince(m0, "CONFIG_DATA|") == 1 && countSince(m0, "===== ECU Manual V1 - commands") == 1, "boot + getcfg + help: config and full help");
    // engine start as the dashboard sends it (CRC lines: plain lines are noise once CRC lines were seen)
    engUse(); waitEgtOk();
    sendCrc("starter 1300"); runMs(5); engTo(6000, 6000); runMs(1500);
    sendCrc("valve1 on"); sendCrc("pump 1300"); sendCrc("ign on"); runMs(5);
    engTo(100000, 20000);
    runUntil([] { return engNow() >= 100000; }, 30000);
    sendCrc("starter off"); runMs(5);
    CHECK(valve1Cmd && ignCmd && pumpTargetUs == 1300 && startTargetUs == 1000, "engine running on fuel");
    static SimTimer* hbT = nullptr;
    esp_timer_create_args_t a = {}; a.name = "hb";
    a.callback = [](void*) { char b[8]; snprintf(b, sizeof(b), "#%02X", crc8("hb", 2)); for (char c : std::string("hb") + b + "\n") Serial.rx.push_back(c); };
    esp_timer_create(&a, &hbT); esp_timer_start_periodic(hbT, 1000000);
    size_t m = lines.size(); simTxMaxBlockUs = 0;
    sendCrc("set pegtmax 741"); sendCrc("set egtmax 801"); sendCrc("set maxrpm 160001"); sendCrc("getcfg"); runMs(300);
    sendCrc("set startset 1201"); sendCrc("set pumpset 1301"); sendCrc("set startstep 11"); sendCrc("set pumpstep 11"); sendCrc("savecfg"); runMs(300);
    sendCrc("getcfg"); sendCrc("showcfg"); sendCrc("status"); sendCrc("pump 1350"); runMs(300);
    for (int i = 0; i < 30; i++) { sendCrc("pump " + std::to_string(1300 + (i % 5) * 10)); sendCrc("starter " + std::to_string(1000 + (i % 3) * 5)); runMs(100); }
    runMs(500);
    printf("      BUSY refusals %d, EV:RX_BUSY %d, longest write %.2f ms\n", countSince(m, "ERR:REFUSED|BUSY"), countSince(m, "EV:RX_BUSY"), simTxMaxBlockUs / 1e3);
    CHECK(countSince(m, "ERR:REFUSED|BUSY") == 0 && countSince(m, "EV:RX_BUSY") == 0, "no dashboard line refused BUSY");
    CHECK(pegtLimit == 741 && egtMaxLimit == 801 && maxRpmLimit == 160001 && startSetUs == 1201 && pumpSetUs == 1301 && startStepUs == 11 && pumpStepUs == 11,
          "every setter applied");
    CHECK(countSince(m, "CONFIG_DATA|") >= 9 && countSince(m, "===== SETUP") == 1 && countSince(m, "ERR:REFUSED|ENGINE_LIVE|savecfg") == 1,
          "getcfg / showcfg / savecfg answered");
    CHECK(countSince(m, "-> [RX OK]: pump ") == 31 && countSince(m, "-> [RX OK]: starter ") == 30 && pumpTargetUs == 1340, "every slider line executed");
    CHECK(simTxMaxBlockUs <= 2000 && tripCode == 0, "no TX wait (%.2f ms), no trip", simTxMaxBlockUs / 1e3);
  });
}

// ---- STOP lines: outputs first, echo after; identical STOP lines in one pass coalesced; replies only with room ----
static void sc_ser_stop_lines() {
  struct V { const char* line; int pin; };
  const V vs[] = {{"valve1 off", PIN_VALVE_1}, {"valve2 off", PIN_VALVE_2}, {"pump off", PIN_VALVE_1}, {"ign off", PIN_IGN},
                  {"estop", PIN_VALVE_1}, {"alloff", PIN_VALVE_1}, {"pump 1000", PIN_VALVE_1}};
  for (const V& v : vs) {
    subCase(std::string("full TX ring: '") + v.line + "' writes the pad before anything is printed", [v] {
      boot(); engStart(100000); cmd("valve2 on");
      if (!strcmp(v.line, "valve1 off")) cmd("valve2 off");                     // valve1 is the last open valve: EV:A02 branch
      simTxUsPerByte = 1e6 / 11520.0;
      for (int i = 0; i < 3; i++) Serial.write((const uint8_t*)HELP_TEXT, sizeof(HELP_TEXT) - 1);   // ring full
      sendRaw(v.line);
      const size_t e0 = simEvt.size(); const uint64_t t0 = sim_us;
      loopOnce();
      size_t ser = 0, pad = 0;
      for (size_t i = e0; i < simEvt.size(); i++) {
        if (!ser && !strcmp(simEvt[i].kind, "serial")) ser = i;
        if (!pad && !strcmp(simEvt[i].kind, "gpio") && simEvt[i].pin == v.pin && simEvt[i].value == 0) pad = i;
      }
      const double padUs = serFirstPinUs(t0, v.pin, [](long x) { return x == 0; });
      CHECK(pad && (!ser || pad < ser) && padUs >= 0 && padUs < 100, "'%s': pad LOW %.0f us after the line, before the first serial write", v.line, padUs);
    });
  }
  subCase("identical STOP lines in one pass: one action, one EV line, one SD row", [] {
    boot(); engStart(100000);
    size_t m = lines.size(); const int r0 = sdEventsContaining("EV:A0");
    for (int i = 0; i < 5; i++) sendRaw("estop");
    sendRaw("estop#00");
    runMs(5);
    CHECK(countSince(m, "EV:A0") == 1 && sdEventsContaining("EV:A0") - r0 == 1 && !fuelOn(), "6 x estop: %d EV lines", countSince(m, "EV:A0"));
    m = lines.size(); runMs(2000);
    sendRaw("estop"); sendRaw("pump off"); sendRaw("estop"); runMs(5);
    CHECK(countSince(m, "EV:A0") == 2, "estop, pump off, estop: not consecutive -> two estop EV lines");
    m = lines.size(); runMs(2000);
    sendRaw("estop"); sendRaw("starter 1300"); sendRaw("estop"); runMs(5);
    CHECK(countSince(m, "EV:A0") == 2, "estop, starter 1300, estop in one pass: a non-STOP line between -> two EV lines (%d)", countSince(m, "EV:A0"));
  });
  subCase("TX busy: a pump raise is not executed (BUSY), a reduction is", [] {
    boot(); engStart(100000);
    const int p0 = pumpTargetUs;
    simTxUsPerByte = 1e6 / 11520.0;
    for (int i = 0; i < 3; i++) Serial.write((const uint8_t*)HELP_TEXT, sizeof(HELP_TEXT) - 1);   // ring full
    size_t m = lines.size(); sendRaw("pump " + std::to_string(p0 + 200)); loopOnce(); flushOut();
    CHECK(pumpTargetUs == p0 && countSince(m, "ERR:REFUSED|BUSY|pump") == 1, "raise refused BUSY, pump target %d unchanged (%d)", p0, pumpTargetUs);
    sendRaw("pump " + std::to_string(p0 - 50)); loopOnce(); flushOut();
    CHECK(pumpTargetUs == p0 - 50, "reduction executed while busy (%d)", pumpTargetUs);
  });
  subCase("EV line right after non-essential output near the TX limit never waits", [] {
    boot(); engStart(100000);
    simTxUsPerByte = 1e6 / 11520.0; runMs(500);
    int tried = 0, waited = 0;
    for (int fill = 0; fill <= 4000; fill += 8) {   // ring filled with fill bytes, then 'help' (non-essential) and 'estop'
      fflush(stdout);
      pid_t pid = fork();
      if (pid == 0) {
        std::string f(fill, 'x'); if (fill) Serial.write((const uint8_t*)f.data(), f.size());
        if (Serial.availableForWrite() < TX_ESS_RESERVE + 64) _exit(2);   // only states the firmware itself can be in
        sendRaw("help"); sendRaw("estop");
        simTxMaxBlockUs = 0; loopOnce(); flushOut();
        _exit(simTxMaxBlockUs > 0 ? 1 : (fuelOn() ? 3 : 0));
      }
      int stt = 0; waitpid(pid, &stt, 0);
      const int rc = WIFEXITED(stt) ? WEXITSTATUS(stt) : 9;
      if (rc == 2) continue;
      tried++;
      if (rc != 0) { waited++; if (waited <= 3) printf("      fill %d B: %s\n", fill, rc == 1 ? "EV line waited for ring room" : "estop not executed"); }
    }
    CHECK(tried > 300 && waited == 0, "%d fill levels: the EV line never waited (%d did)", tried, waited);
  });
  subCase("STOP echo comes after the action", [] {
    boot(); engStart(100000);
    size_t m = lines.size(); sendRaw("ign off"); runMs(5);
    auto l = since(m);
    size_t ie = 0, ia = 0;
    for (size_t i = 0; i < l.size(); i++) { if (l[i].s == "-> [RX Received]: ign off") ie = i + 1; if (l[i].s == "IGN OFF") ia = i + 1; }
    CHECK(ie && ia && ia < ie && pinState[PIN_IGN] == 0, "IGN OFF reply before the echo");
  });
  subCase("stale / noise lines while TX is busy: counted, one summary", [] {
    boot(); engStart(100000);
    simTxUsPerByte = 1e6 / 11520.0;
    for (int i = 0; i < 3; i++) Serial.write((const uint8_t*)HELP_TEXT, sizeof(HELP_TEXT) - 1);
    size_t m = lines.size();
    for (int i = 0; i < 40; i++) sendRaw("status#00");   // bad CRC: noise
    runMs(1);
    CHECK(countSince(m, "-> [RX NOISE DROPPED]") == 0, "no noise echo while busy");
    runMs(1000);
    auto s = since(m, "-> [RX DROPPED] ");
    CHECK(s.size() == 1 && s[0].s == "-> [RX DROPPED] 40 stale/noise lines not shown (serial output busy)", "one summary: %s", s.empty() ? "-" : s[0].s.c_str());
  });
}

// ---- hardware E-stop button sampled in the supervisor tick (loop stalled) ----
static void sc_safety_button_supervisor() {
  for (int pressMs : {100, 300}) {
    subCase("press " + std::to_string(pressMs) + " ms during a 700 ms loop stall", [pressMs] {
      boot(); settleEgt(300); startFuel(1300); runMs(500);
      size_t m = lines.size(); const int r0 = sdEventsContaining("CAUSE=BUTTON");
      static uint64_t tDown, tUp; static SimTimer* bt = nullptr;
      tDown = sim_us + 100000 + 17000; tUp = tDown + (uint64_t)pressMs * 1000;
      esp_timer_create_args_t a = {}; a.name = "btn";
      a.callback = [](void*) { pinInput[PIN_BUTTON] = (sim_us >= tDown && sim_us < tUp) ? LOW : HIGH; };
      esp_timer_create(&a, &bt); esp_timer_start_periodic(bt, 1000);
      stallMs(700);
      const double cut = serFirstPinUs(tDown, PIN_VALVE_1, [](long v) { return v == 0; });
      const double pump = serFirstPinUs(tDown, PIN_ESC_PUMP, [](long v) { return v <= ESC_SAFE_US + 2; });
      runMs(1000);
      printf("      valve1 LOW %.1f ms, pump 1000 %.1f ms after the press; EV lines %d, [BUTTON] %d\n", cut / 1e3, pump / 1e3,
             countSince(m, "EV:A0"), countSince(m, "-> [BUTTON]"));
      CHECK(cut >= 0 && cut <= 150000 && pump >= 0 && pump <= 150000 && pinState[PIN_IGN] == 0, "fuel and igniter off within 150 ms of the press");
      CHECK(countSince(m, "EV:A0") == 1 && countSince(m, "-> [BUTTON]") == 1 && sdEventsContaining("CAUSE=BUTTON") - r0 == 1 && countSince(m, "ERR:E05") == 0,
            "exactly one E-STOP report (cause BUTTON)");
      CHECK(!fuelOn() && !ignCmd && estopHoldActive, "normal E-STOP state afterwards");
      bt->active = false; pinInput[PIN_BUTTON] = HIGH;
    });
  }
  subCase("1 ms glitches at random times: no cut", [] {
    boot(); startFuel(1300); runMs(200);
    size_t m = lines.size();
    static uint32_t seed = 12345; static uint64_t gEnd = 0; static SimTimer* gt = nullptr;
    esp_timer_create_args_t a = {}; a.name = "emi";
    a.callback = [](void*) {
      seed = seed * 1103515245u + 12345u;
      if (sim_us >= gEnd && ((seed >> 16) % 200) == 0) gEnd = sim_us + 1000;   // 1 ms glitches, ~5 per second
      pinInput[PIN_BUTTON] = sim_us < gEnd ? LOW : HIGH;
    };
    esp_timer_create(&a, &gt); esp_timer_start_periodic(gt, 1000);
    stallMs(700); runMs(4000); stallMs(700); runMs(500);
    gt->active = false; pinInput[PIN_BUTTON] = HIGH;
    CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && countSince(m, "EV:A0") == 0, "glitches never cut fuel");
  });
  subCase("button held at boot: no cut, a later press works", [] {
    pinInput[PIN_BUTTON] = LOW; setenv("SIM_KEEP_BUTTON", "1", 1);
    boot(); runMs(200);
    startFuel(1300); stallMs(500); runMs(1000);
    size_t m = lines.size();
    CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && countSince(0, "EV:A0") == 0, "held at boot: fuel stays on");
    pinInput[PIN_BUTTON] = HIGH; runMs(200); pinInput[PIN_BUTTON] = LOW; stallMs(300); runMs(100);
    CHECK(!fuelOn() && countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A0") == 1, "released and pressed again: E-STOP");
    unsetenv("SIM_KEEP_BUTTON");
  });
  // a press that begins 20 ms before the stall (the loop debounce has not accepted it yet), phases of the 50 ms tick
  // (a sample is 4 reads over 177 us: a 100 ms press holds two complete samples unless it starts within 177 us before a tick)
  for (int ph = 1; ph < 50; ph += 5) {
    subCase("100 ms press beginning 20 ms before a 700 ms stall, tick phase " + std::to_string(ph) + " ms", [ph] {
      boot(); settleEgt(300); startFuel(1300); runMs(500);
      size_t m = lines.size();
      uint64_t p = btnSupNextTickUs() + (uint64_t)ph * 1000;
      if (p < sim_us + 5000) p += 50000;
      btnPulses(1e9, 100000, p, p + 100000);
      runUntilUs(p + 20000); stallMs(700); runMs(500);
      const double cut = serFirstPinUs(p, PIN_VALVE_1, [](long v) { return v == 0; });
      CHECK(cut >= 0 && cut <= 150000 && pinState[PIN_IGN] == 0, "fuel off within 150 ms of the press (%.1f ms)", cut / 1e3);
      CHECK(countSince(m, "EV:A0") == 1 && countSince(m, "-> [BUTTON]") == 1, "exactly one E-STOP report (%d EV, %d BUTTON)",
            countSince(m, "EV:A0"), countSince(m, "-> [BUTTON]"));
    });
  }
  // LOW pulses placed on supervisor ticks inside a stall (the loop does not service the button there)
  for (int w : {50, 100}) {
    subCase(std::to_string(w) + " us LOW on every supervisor tick of a 700 ms stall: no cut", [w] {
      boot(); settleEgt(300); startFuel(1300); runMs(500);
      size_t m = lines.size();
      const uint64_t t = btnSupNextTickUs() - 10;
      btnPulses(50000.0, w, t, t + 700000);
      stallMs(700); runMs(500);
      CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && countSince(m, "EV:A0") == 0, "short pulses on the ticks never cut fuel");
    });
  }
  subCase("1 ms LOW on every second supervisor tick of a 700 ms stall: no cut", [] {
    boot(); settleEgt(300); startFuel(1300); runMs(500);
    size_t m = lines.size();
    const uint64_t t = btnSupNextTickUs() - 10;
    btnPulses(100000.0, 1000, t, t + 700000);
    stallMs(700); runMs(500);
    CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && countSince(m, "EV:A0") == 0, "one LOW tick at a time never cuts fuel");
  });
  // interference that holds the line LOW over two consecutive samples is a press for the supervisor (accepted residual)
  subCase("1 ms LOW on two consecutive supervisor ticks of a stall: cut (accepted residual)", [] {
    boot(); settleEgt(300); startFuel(1300); runMs(500);
    size_t m = lines.size();
    const uint64_t t = btnSupNextTickUs() + 100000 - 10;
    btnPulses(50000.0, 1000, t, t + 100000);
    stallMs(700); runMs(500);
    CHECK(!fuelOn() && countSince(m, "EV:A0") == 1 && countSince(m, "-> [BUTTON]") == 1, "two LOW ticks: one E-STOP");
  });
}

// ---- interference on the button input while the loop runs; reports and the 3 s hold after a supervisor cut ----
// (9970 / 500 us, LOW over two consecutive samples, is the accepted residual: scenario button_residual)
static void sc_safety_button_interference() {
  struct P { double period, low; };
  for (P p : {P{500.01, 50}, P{9990.0, 200}, P{10010.0, 100}}) {
    char tag[96]; snprintf(tag, sizeof(tag), "loop running, 20 s of LOW pulses %.2f us / %.0f us: no cut", p.period, p.low);
    subCase(tag, [p] {
      boot(); settleEgt(300); startFuel(1300); runMs(200);
      size_t m = lines.size();
      btnPulses(p.period, p.low, sim_us + 1000, sim_us + 1000 + 20000000ULL);
      runMs(20100);
      CHECK(fuelOn() && pinState[PIN_VALVE_1] == 1 && countSince(m, "EV:A0") == 0 && countSince(m, "-> [BUTTON]") == 0,
            "fuel stays on, no E-STOP (%d EV:A0)", countSince(m, "EV:A0"));
    });
  }
  for (P p : {P{9970.0, 500}, P{500.01, 50}, P{10010.0, 100}}) {
    char tag[112]; snprintf(tag, sizeof(tag), "supervisor cut, then 6 s of %.2f / %.0f us pulses: no further report, no 3 s hold, purge kept", p.period, p.low);
    subCase(tag, [p] {
      boot(); settleEgt(300); startFuel(1300); runMs(500);
      size_t m = lines.size();
      const uint64_t s0 = sim_us;
      btnPulses(1e9, 620000, s0 + 100000, s0 + 720000);   // press from 100 ms into the stall until 20 ms after it
      stallMs(700); runUntilUs(s0 + 720000);
      btnPulses(p.period, p.low, sim_us, sim_us + 6000000);
      runMs(6100);
      CHECK(countSince(m, "EV:A03") == 1 && countSince(m, "-> [BUTTON]") == 1, "one E-STOP with purge (%d EV:A03)", countSince(m, "EV:A03"));
      CHECK(countSince(m, "EV:A05") == 0 && purgeActive && startTargetUs >= PURGE_STARTER_US,
            "no ALL-OFF, purge running (A05 %d, purge %d, starter %d)", countSince(m, "EV:A05"), (int)purgeActive, startTargetUs);
    });
  }
  subCase("press in a stall released, pressed again after the stall: a second report, hold counted from the new press", [] {
    boot(); settleEgt(300); startFuel(1300); runMs(500);
    size_t m = lines.size();
    const uint64_t s0 = sim_us;
    btnPulses(1e9, 100000, s0 + 100000, s0 + 200000);
    stallMs(700); runUntilUs(s0 + 800000);
    btnPulses(1e9, 3200000, sim_us, sim_us + 3200000);
    runMs(2900);
    CHECK(countSince(m, "EV:A03") == 2 && countSince(m, "-> [BUTTON]") == 2 && countSince(m, "EV:A05") == 0,
          "two E-STOP reports, no ALL-OFF 2.9 s into the new press (%d EV:A03, %d EV:A05)", countSince(m, "EV:A03"), countSince(m, "EV:A05"));
    runMs(400);
    CHECK(countSince(m, "EV:A05") == 1 && countSince(m, "EV:A03") == 2, "ALL-OFF after 3 s of the new press");
  });
  subCase("hold of 3.2 s that starts inside a stall: E-STOP, then ALL-OFF", [] {
    boot(); settleEgt(300); startFuel(1300); runMs(500);
    size_t m = lines.size();
    const uint64_t s0 = sim_us;
    btnPulses(1e9, 3200000, s0 + 100000, s0 + 3300000);
    stallMs(700); runMs(3000);
    CHECK(countSince(m, "EV:A03") == 1 && countSince(m, "-> [BUTTON]") == 1 && countSince(m, "EV:A05") == 1,
          "one E-STOP and one ALL-OFF (%d EV:A03, %d EV:A05)", countSince(m, "EV:A03"), countSince(m, "EV:A05"));
  });
}
