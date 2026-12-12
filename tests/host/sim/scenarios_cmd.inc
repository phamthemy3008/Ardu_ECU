// =============================== Serial framing, command gating, link watchdog, config, esccal ===============================
// Included by harness.cpp after scenarios_safety.inc (uses its helpers). Every scenario runs in its own forked process.
static const char* const SIM_STOP_CMDS[] = {"estop", "coolstop", "alloff", "stop", "off", "shutdown", "pump off", "ign off",
                                       "valve1 off", "valve2 off", "starter off", "esccal cancel", "esccal off"};
static const char* ESCCAL_WARN =
    "WARNING: ESC CAL drives BOTH ESCs (pump + starter) to 2000us full throttle for 5 s. Valves closed, igniter off. Any stop command cancels.";

static std::string withCrc(const std::string& c, bool lowerHex = false) { char b[8]; snprintf(b, sizeof(b), lowerHex ? "#%02x" : "#%02X", hcrc8(c)); return c + b; }
static std::string withBadCrc(const std::string& c) { char b[8]; snprintf(b, sizeof(b), "#%02X", (unsigned)(hcrc8(c) ^ 0x5A)); return c + b; }
static void pushBytes(const std::string& b) { for (char c : b) Serial.rx.push_back(c); }
static bool outHas(const std::string& s) { return Serial.out.find(s) != std::string::npos; }
static bool sdHas(const std::string& s) { for (auto& l : sdQueueLines) if (l.find(s) != std::string::npos) return true; return false; }
template <typename T> static void nvsPut(const char* k, T v) { nvsStore[k] = std::string((const char*)&v, sizeof(T)); }
template <typename T> static T nvsGet(const char* k, T d) {
  if (!nvsStore.count(k) || nvsStore[k].size() != sizeof(T)) return d;
  T v; memcpy(&v, nvsStore[k].data(), sizeof(T)); return v;
}
static bool escBoth(long v) { return near(us(PIN_ESC_PUMP), v) && near(us(PIN_ESC_START), v); }
static bool valvesIgnLow() { return pinState[PIN_VALVE_1] == 0 && pinState[PIN_VALVE_2] == 0 && pinState[PIN_IGN] == 0 && !valve1Cmd && !valve2Cmd && !ignCmd; }
// run with an "hb" every 500 ms (what the dashboard does)
static void runHb(uint32_t ms) {
  uint64_t end = sim_us + (uint64_t)ms * 1000ULL;
  while (sim_us < end) {
    sendRaw("hb");
    uint64_t left = (end - sim_us) / 1000ULL;
    runMs(left >= 500 ? 500 : (left ? (uint32_t)left : 1));
  }
}
// output lines since `from`, periodic telemetry excluded
static std::vector<OutLine> nonTelemetry(size_t from) {
  std::vector<OutLine> r;
  for (auto& l : since(from)) if (!starts(l.s, "WEB_DATA|")) r.push_back(l);
  return r;
}
// sub-case in a forked child (copy of the current state); a failing child counts as one failure here
static void subCase(const std::string& what, const std::function<void()>& fn) {
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) { failures = 0; fn(); fflush(stdout); _exit(failures ? 1 : 0); }
  int stt = 0; waitpid(pid, &stt, 0);
  CHECK(WIFEXITED(stt) && WEXITSTATUS(stt) == 0, "sub-case: %s", what.c_str());
}
static long msField(const std::string& line, const char* prefix) { return starts(line, prefix) ? atol(line.c_str() + strlen(prefix)) : -1; }

// ---- checksum mode: on with a valid CRC line, off 5000 ms after the last one ----
static void sc_cmd_csum_expiry() {
  boot(); runMs(100);
  size_t m = lines.size(); sendCrc("set pumpstep 21"); runMs(5);
  CHECK(hasLine(m, "-> [RX OK]: set pumpstep 21") && pumpStepUs == 21 && checksumModeActive(), "valid CRC line accepted (echo without the suffix), checksum mode on");
  uint32_t t0 = csLastMs;
  m = lines.size(); cmd("set pumpstep 22");
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: set pumpstep 22") && pumpStepUs == 21, "plain non-STOP line dropped in checksum mode");
  while (millis() - t0 < 4999) runMs(1);
  m = lines.size(); sendRaw("set pumpstep 23"); loopOnce();
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: set pumpstep 23") && pumpStepUs == 21, "still dropped 4999 ms after the CRC line");
  while (millis() - t0 < 5000) runMs(1);
  m = lines.size(); cmd("set pumpstep 24");
  CHECK(hasLine(m, "-> [RX Received]: set pumpstep 24") && pumpStepUs == 24 && !checksumModeActive(), "accepted again at 5000 ms (mode expired)");
  // lower-case hex CRC re-enters the mode
  m = lines.size(); sendRaw(withCrc("set pumpstep 25", true)); runMs(5);
  CHECK(hasLine(m, "-> [RX OK]: set pumpstep 25") && pumpStepUs == 25 && checksumModeActive(), "lower-case hex CRC accepted, mode on again");
  uint32_t t1 = csLastMs;
  // a WRONG CRC is dropped and does not extend the mode
  while (millis() - t1 < 3000) runMs(10);
  m = lines.size(); std::string bad = withBadCrc("set pumpstep 26"); sendRaw(bad); runMs(5);
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: " + bad) && pumpStepUs == 25 && csLastMs == t1, "wrong CRC dropped, mode not extended");
  while (millis() - t1 < 5000) runMs(1);
  m = lines.size(); cmd("set pumpstep 27");
  CHECK(hasLine(m, "-> [RX Received]: set pumpstep 27") && pumpStepUs == 27, "mode ends 5000 ms after the last VALID CRC line");
}

// ---- STOP commands without CRC are accepted in checksum mode ----
static void sc_cmd_stop_plain() {
  boot(); waitEgtOk(); runMs(100);
  for (const char* s : SIM_STOP_CMDS) {
    sendCrc("status"); runMs(5);
    bool cs = checksumModeActive();
    size_t m = lines.size(); cmd(s);
    CHECK(cs && hasLine(m, std::string("-> [RX Received]: ") + s) && countSince(m, "-> [RX NOISE") == 0, "plain '%s' accepted in checksum mode", s);
    runMs(1600);   // past the estop hold
  }
  sendCrc("status"); runMs(5);
  size_t m = lines.size(); cmd("valve1 on");
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: valve1 on") && !valve1Cmd, "plain non-STOP dropped in the same state");
  sendCrc("starter 1200"); runMs(20); sendCrc("valve1 on"); sendCrc("pump 1300"); sendCrc("ign on"); sendCrc("starter off"); runMs(2000);   // A5: starter drives first
  CHECK(valve1Cmd && ignCmd && near(us(PIN_ESC_PUMP), 1300) && checksumModeActive(), "engine running from CRC commands");
  m = lines.size(); cmd("  IGN   Off ");
  CHECK(!ignCmd && pinState[PIN_IGN] == 0 && hasLine(m, "IGN OFF"), "'  IGN   Off ' (case, extra spaces) -> ign off");
  m = lines.size(); cmd("Pump OFF");
  CHECK(hasLine(m, "-> [RX Received]: Pump OFF") && hasLine(m, "EV:A01") && pumpTargetUs == 1000 && !valve1Cmd && fuelPadsOff(), "'Pump OFF' -> pump off + valves closed");
  m = lines.size(); cmd("ESTOP");
  CHECK(hasLine(m, "-> [RX Received]: ESTOP") && hasLine(m, "EV:A04") && estopHoldActive, "'ESTOP' -> estop");
}

// ---- STOP commands with a wrong / mangled CRC are accepted ----
static void sc_cmd_stop_bad_crc() {
  boot(); waitEgtOk(); runMs(100);
  struct Case { std::string line; std::string echo; std::string effect; };
  std::vector<Case> t = {
    {withBadCrc("estop"), "-> [RX Received]: estop", "EV:A04"},
    {withBadCrc("alloff"), "-> [RX Received]: alloff", "EV:A05"},
    {"pump off#Z1", "-> [RX Received]: pump off", "EV:A01"},
    {"ign off#", "-> [RX Received]: ign off", "IGN OFF"},
    {withBadCrc("valve1 off"), "-> [RX Received]: valve1 off", "EV:A02"},
    {withBadCrc("ESTOP"), "-> [RX Received]: ESTOP", "EV:A04"},
    {"estop#0", "-> [RX Received]: estop", "EV:A04"},
  };
  for (auto& c : t) {
    runMs(1600);
    sendCrc("starter 1200"); runMs(20); sendCrc("valve1 on"); sendCrc("pump 1300"); sendCrc("ign on"); sendCrc("starter off"); runMs(1600);   // A5
    bool pre = valve1Cmd && ignCmd && pumpTargetUs == 1300 && checksumModeActive();
    size_t m = lines.size(); sendRaw(c.line); runMs(5);
    CHECK(pre && hasLine(m, c.echo) && hasLine(m, c.effect) && countSince(m, "-> [RX NOISE") == 0,
          "'%s' accepted in checksum mode: '%s' + '%s'", c.line.c_str(), c.echo.c_str(), c.effect.c_str());
  }
  CHECK(fuelPadsOff(), "last estop: fuel and igniter off");
}

// ---- non-STOP lines with a wrong CRC are dropped ----
static void sc_cmd_nonstop_bad_crc() {
  boot(); waitEgtOk(); runMs(100);
  std::string l = withBadCrc("set pumpstep 30");
  size_t m = lines.size(); sendRaw(l); runMs(5);
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: " + l) && pumpStepUs == 10 && !checksumModeActive(), "wrong CRC dropped outside checksum mode; mode not entered");
  cmd("valve1 on");
  m = lines.size(); cmd("pump 1300#a");
  CHECK(hasLine(m, "ERR:REFUSED|RANGE|pump") && pumpTargetUs == 1000, "'#a' is not a CRC: whole text parsed strictly -> RANGE, pump untouched");
  sendCrc("pump 1200"); runMs(2000);
  CHECK(near(us(PIN_ESC_PUMP), 1200) && checksumModeActive(), "pump 1200 by CRC");
  for (const char* b : {"pump 1500", "valve2 on", "ign on", "set egtmax 900", "starter 1600", "set pumpstep 31"}) {
    l = withBadCrc(b);
    m = lines.size(); sendRaw(l); runMs(20);
    CHECK(hasLine(m, "-> [RX NOISE DROPPED]: " + l) && nonTelemetry(m).size() == 1, "'%s' dropped, nothing else printed", l.c_str());
  }
  CHECK(pumpTargetUs == 1200 && !valve2Cmd && !ignCmd && egtMaxLimit == 800.0f && startTargetUs == 1000 && pumpStepUs == 10, "nothing changed");
  m = lines.size(); sendRaw(withBadCrc("hb")); runMs(5);
  CHECK(nonTelemetry(m).empty() && !linkArmed, "wrong-CRC hb: silent and not arming");
  m = lines.size(); sendRaw(withCrc("pump 1250", true)); runMs(5);
  CHECK(hasLine(m, "-> [RX OK]: pump 1250") && pumpTargetUs == 1250, "correct lower-case CRC accepted");
}

// ---- line length, partial lines, CR LF, non-printable bytes, hb never echoed ----
static void sc_cmd_rx_limits() {
  boot(); waitEgtOk(); runMs(100);
  std::string l255 = "set pumpstep 41" + std::string(255 - 15, ' ');
  size_t m = lines.size(); sendRaw(l255); runMs(5);
  CHECK(l255.size() == 255 && pumpStepUs == 41 && countSince(m, "-> [RX Received]: set pumpstep 41") == 1 && countSince(m, "-> [RX OVERFLOW") == 0, "255-char line accepted");
  std::string l256 = "set pumpstep 42" + std::string(256 - 15, ' ');
  m = lines.size(); sendRaw(l256); runMs(5);
  CHECK(hasLine(m, "-> [RX OVERFLOW DROPPED]") && pumpStepUs == 41 && countSince(m, "-> [RX Received]") == 0, "256-char line dropped whole");
  m = lines.size(); sendRaw(std::string(300, 'x') + "estop"); runMs(5);
  CHECK(hasLine(m, "-> [RX OVERFLOW DROPPED]") && countSince(m, "EV:A0") == 0, "over-long line dropped even when it ends in a STOP word");
  m = lines.size(); cmd("set pumpstep 43");
  CHECK(pumpStepUs == 43 && hasLine(m, "-> [RX Received]: set pumpstep 43"), "the next line is clean");
  m = lines.size(); pushBytes("set pump"); runMs(300); cmd("status");
  CHECK(hasLine(m, "-> [RX Received]: status") && countSince(m, "-> [RX Received]: set pump") == 0, "partial line discarded after 250 ms without new bytes");
  pushBytes("set pumps"); runMs(200); cmd("tep 44");
  CHECK(pumpStepUs == 44, "partial line completed within 250 ms is kept");
  m = lines.size(); pushBytes("set pumpstep 45\r\n"); runMs(5);
  CHECK(pumpStepUs == 45 && hasLine(m, "-> [RX Received]: set pumpstep 45"), "CR LF line");
  cmd("valve1 on");
  m = lines.size(); sendRaw(std::string("valve1 o") + '\0' + "ff"); runMs(5);
  CHECK(!valve1Cmd && hasLine(m, "-> [RX Received]: valve1 off"), "stray non-printable byte inside a STOP: still the STOP");
  m = lines.size(); sendRaw("\xff\xfe" "zz9\x02" "estop"); runMs(5);
  CHECK(hasLine(m, "-> [RX Received]: estop") && hasLine(m, "EV:A04"), "garbage + non-printable byte + 'estop' -> estop runs");
  runMs(1600);
  m = lines.size(); sendRaw("ab\x01" "valve1 on"); runMs(5);
  CHECK(!valve1Cmd && countSince(m, "VALVE1 ON") == 0, "garbage + non-printable byte + non-STOP -> nothing runs");
  m = lines.size(); cmd("hb"); cmd(" HB ");
  CHECK(linkArmed && countSince(m, "-> [RX") == 0, "hb never echoed");
}

// ---- link watchdog with fuel on: ERR:E04 + latch + EV:LINK|DISARMED ----
static void sc_cmd_link_fuel() {
  boot(); waitEgtOk(); runMs(600);
  CHECK(webField(lastWebData(), "LINK") == "IDLE", "LINK=IDLE before the first hb (%s)", webField(lastWebData(), "LINK").c_str());
  size_t m = lines.size(); cmd("hb");
  CHECK(hasLine(m, "EV:LINK|ARMED") && linkArmed && countSince(m, "-> [RX") == 0, "first hb arms the watchdog; hb not echoed");
  runHb(1500);
  CHECK(countSince(m, "EV:LINK|ARMED") == 1 && webField(lastWebData(), "LINK") == "ARMED", "ARMED printed once; LINK=ARMED");
  CHECK(sdEventsContaining("EV:LINK|ARMED") == 1, "ARMED logged to SD");
  sendRaw("hb"); startFuel(1300); runHb(4000);
  CHECK(tripCode == 0 && valve1Cmd && ignCmd, "hb every 500 ms keeps the engine running");
  for (int i = 0; i < 5; i++) { sendCrc("status"); runMs(1000); }
  CHECK(tripCode == 0 && valve1Cmd, "CRC-valid lines feed the watchdog too");
  m = lines.size(); uint32_t t0 = linkLastMs;
  while (tripCode == 0 && millis() - t0 < 6000) runMs(1);
  uint32_t dt = millis() - t0;
  auto e4 = since(m, "ERR:E04|LINK_LOST|MS=");
  long ms = e4.empty() ? -1 : msField(e4[0].s, "ERR:E04|LINK_LOST|MS=");
  CHECK(e4.size() == 1 && tripCode == 4, "one ERR:E04|LINK_LOST line, E04 latched");
  CHECK(dt >= 3000 && dt <= 3001 && ms >= 3000 && ms <= 3001, "trip %u ms after the last feed, MS=%ld", dt, ms);
  CHECK(fuelPadsOff() && !valve1Cmd && !ignCmd && pumpTargetUs == 1000, "fuel + igniter cut");
  CHECK(countSince(m, "EV:A0") == 1 && hasLine(m, "EV:A04"), "one estop EV line (cold engine: EV:A04)");
  int iE = -1, iD = -1;
  for (size_t i = m; i < lines.size(); i++) { if (starts(lines[i].s, "ERR:E04")) iE = (int)i; if (lines[i].s == "EV:LINK|DISARMED") iD = (int)i; }
  CHECK(iE >= 0 && iD > iE && !linkArmed, "EV:LINK|DISARMED after ERR:E04");
  CHECK(sdEventsContaining("ERR:E04|LINK_LOST|MS=") == 1 && sdEventsContaining("EV:LINK|DISARMED") == 1, "E04 and DISARMED logged to SD");
  runMs(600);
  CHECK(webField(lastWebData(), "TRIP") == "E04" && webField(lastWebData(), "LINK") == "IDLE", "TRIP=E04, LINK=IDLE");
  runMs(5000);
  CHECK(countSince(m, "ERR:E04") == 1 && countSince(m, "EV:LINK|DISARMED") == 1, "reported once");
  size_t m2 = lines.size(); cmd("valve1 on");
  CHECK(hasLine(m2, "ERR:REFUSED|TRIP_LATCHED|valve1 on"), "latched until ack");
  m2 = lines.size(); cmd("hb");
  CHECK(hasLine(m2, "EV:LINK|ARMED"), "the next hb re-arms");
  m2 = lines.size(); cmd("ack");
  CHECK(hasLine(m2, "EV:ACK|E04") && tripCode == 0, "ack -> EV:ACK|E04");
}

// ---- link loss with nothing on: only a disarm; starter alone counts as running ----
static void sc_cmd_link_idle() {
  boot(); waitEgtOk(); runMs(100);
  size_t m = lines.size(); cmd("hb"); uint32_t t0 = linkLastMs;
  uint32_t next = 1000;
  while (linkArmed && millis() - t0 < 5000) { if (millis() - t0 >= next) { sendRaw("status"); next += 1000; } runMs(1); }
  uint32_t dt = millis() - t0;
  CHECK(!linkArmed && hasLine(m, "EV:LINK|DISARMED") && dt >= 3000 && dt <= 3001, "disarmed %u ms after the hb (plain commands are not heartbeats)", dt);
  CHECK(tripCode == 0 && countSince(m, "ERR:E04") == 0 && countSince(m, "EV:A0") == 0 && !estopHoldNow(), "nothing on: no trip, no estop, no hold");
  m = lines.size(); cmd("valve1 on");
  CHECK(hasLine(m, "VALVE1 ON"), "fuel commands accepted right after the disarm");
  cmd("valve1 off");
  m = lines.size(); cmd("hb");
  CHECK(hasLine(m, "EV:LINK|ARMED"), "re-armed by the next hb");
  cmd("starter 1300"); runHb(1500);
  m = lines.size(); t0 = linkLastMs;
  while (tripCode == 0 && millis() - t0 < 5000) runMs(1);
  CHECK(tripCode == 4 && countSince(m, "ERR:E04|LINK_LOST|MS=") == 1 && hasLine(m, "EV:A03|START=1300") && hasLine(m, "EV:LINK|DISARMED"),
        "starter only running: E04 + latch, starter kept (EV:A03|START=1300)");
  CHECK(startTargetUs == 1300 && purgeActive && fuelPadsOff(), "starter keeps cooling");
}

// ---- set linktimeout: range, 0 = off, custom value, persisted ----
static void sc_cmd_link_timeout() {
  boot(); waitEgtOk(); runMs(100);
  for (const char* b : {"999", "10001", "-1", "abc", "1e3", "", "3000.0", "0x3E8", "nan", "3000 1"}) {
    size_t m = lines.size(); cmd(std::string("set linktimeout ") + b);
    CHECK(hasLine(m, "ERR:REFUSED|RANGE|set linktimeout") && linkTimeoutMs == 3000, "'set linktimeout %s' -> RANGE", b);
  }
  size_t m = lines.size(); cmd("set linktimeout 1000"); cmd("set linktimeout 10000");
  CHECK(hasLine(m, "linkTimeoutMs=1000") && hasLine(m, "linkTimeoutMs=10000") && linkTimeoutMs == 10000, "1000 and 10000 accepted");
  m = lines.size(); cmd("set linktimeout 0");
  auto cfg = since(m, "CONFIG_DATA|");
  CHECK(hasLine(m, "linkTimeoutMs=0") && linkTimeoutMs == 0 && cfg.size() == 1 && cfg[0].s.find(" | LINK_TO=0 | ") != std::string::npos, "0 accepted, CONFIG_DATA LINK_TO=0");
  runMs(600);
  CHECK(webField(lastWebData(), "LINK") == "OFF", "LINK=OFF");
  m = lines.size(); cmd("hb");
  CHECK(!linkArmed && countSince(m, "EV:LINK") == 0, "hb does not arm when the watchdog is off");
  startFuel(1300); runMs(10000);
  CHECK(tripCode == 0 && valve1Cmd && countSince(m, "ERR:E04") == 0, "no link trip with linktimeout 0 (10 s without hb, fuel on)");
  m = lines.size(); cmd("set linktimeout 1500");
  CHECK(hasLine(m, "linkTimeoutMs=1500"), "allowed while live");
  cmd("hb"); uint32_t t0 = linkLastMs;
  while (tripCode == 0 && millis() - t0 < 4000) runMs(1);
  uint32_t dt = millis() - t0;
  CHECK(tripCode == 4 && dt >= 1500 && dt <= 1501, "custom 1500 ms timeout: E04 after %u ms", dt);
  cmd("ack"); runMs(1600);
  cmd("set linktimeout 3000"); cmd("hb");
  CHECK(linkArmed, "armed");
  m = lines.size(); cmd("set linktimeout 0");
  CHECK(!linkArmed && hasLine(m, "EV:LINK|DISARMED"), "set to 0 while armed -> disarmed at once");
  runMs(1500);
  CHECK(nvsGet<uint16_t>("linkto", 99) == 0, "persisted in NVS key 'linkto' (%u)", (unsigned)nvsGet<uint16_t>("linkto", 99));
}

// ---- every refusal reason with its exact reply ----
static void sc_cmd_refusals() {
  sdFiles["/ECUCFG.TXT"] = "egtmax=700\npump=1800\n";
  boot(); waitEgtOk(); runMs(100); strcpy(otaUrl, "https://ecu.example/fw/ECU_ManualV1.bin");
  auto only = [&](const std::string& c, const std::string& reply) {
    size_t m = lines.size(); cmd(c);
    auto nl = nonTelemetry(m);
    CHECK(hasLine(m, reply) && nl.size() == 2 && starts(nl[0].s, "-> [RX Received]: "), "'%s' -> %s (echo + reply only, %zu lines)", c.c_str(), reply.c_str(), nl.size());
  };
  // ENGINE_LIVE (starter running)
  cmd("starter 1300"); runMs(1500);
  int nv0 = nvsWrites, wb = WiFi.beginCalls, ws = WiFi.scanCalls, wm = WiFi.modeCalls, hg = simHttpGets;
  std::string sd0 = sdFiles["/ECUCFG.TXT"], url0 = otaUrl; bool sdl0 = sdLoggingEnabled;
  struct { const char* c; const char* r; } live[] = {
    {"loadcfg", "ERR:REFUSED|ENGINE_LIVE|loadcfg"}, {"savecfg", "ERR:REFUSED|ENGINE_LIVE|savecfg"},
    {"rpmreset", "ERR:REFUSED|ENGINE_LIVE|rpmreset"}, {"rpmdetail on", "ERR:REFUSED|ENGINE_LIVE|rpmdetail on"},
    {"set ppr 2", "ERR:REFUSED|ENGINE_LIVE|set ppr"}, {"set rpmfilter 300", "ERR:REFUSED|ENGINE_LIVE|set rpmfilter"},
    {"set rpmedge falling", "ERR:REFUSED|ENGINE_LIVE|set rpmedge"}, {"esccal start", "ERR:REFUSED|ENGINE_LIVE|esccal start"},
    {"set wifi LiveNet LivePw9", "ERR:REFUSED|ENGINE_LIVE|set wifi"}, {"set wifi off", "ERR:REFUSED|ENGINE_LIVE|set wifi"},
    {"wifi scan", "ERR:REFUSED|ENGINE_LIVE|wifi scan"}, {"scan wifi", "ERR:REFUSED|ENGINE_LIVE|wifi scan"},
    {"ota check", "ERR:REFUSED|ENGINE_LIVE|ota check"}, {"ota check force", "ERR:REFUSED|ENGINE_LIVE|ota check"},
    {"ota confirm", "ERR:REFUSED|ENGINE_LIVE|ota confirm"},
    {"ota confirm force", "ERR:REFUSED|ENGINE_LIVE|ota confirm"}, {"set ota confirm", "ERR:REFUSED|ENGINE_LIVE|ota confirm"},
#if ECU_ENABLE_ARDUINO_OTA
    {"set ota on", "ERR:REFUSED|ENGINE_LIVE|set ota on"},
#else
    {"set ota on", "ERR:REFUSED|DISABLED|set ota"},
#endif
    {"set ota url https://example.com/a.bin", "ERR:REFUSED|ENGINE_LIVE|set ota url"},
    {"set ota host https://example.com/b.bin", "ERR:REFUSED|ENGINE_LIVE|set ota host"},
    {"set sdlog on", "ERR:REFUSED|ENGINE_LIVE|set sdlog on"}, {"set sdlog off", "ERR:REFUSED|ENGINE_LIVE|set sdlog off"}};
  for (auto& r : live) only(r.c, r.r);
  CHECK(nvsWrites == nv0 && WiFi.beginCalls == wb && WiFi.scanCalls == ws && WiFi.modeCalls == wm && simHttpGets == hg && sdFiles["/ECUCFG.TXT"] == sd0 &&
        url0 == otaUrl && sdl0 == sdLoggingEnabled && !rpmDetailMode && pulsesPerRev == 1 && rpmMinPulseUs == 40 && rpmEdgeMode == RISING &&
        !escCalActive && egtMaxLimit == 800.0f && wifiSsid[0] == 0 && pumpTargetUs == 1000, "ENGINE_LIVE: nothing happened");
  // fuel only (starter off)
  cmd("starter off"); runMs(1500); cmd("valve1 on");
  only("loadcfg", "ERR:REFUSED|ENGINE_LIVE|loadcfg"); only("set ppr 2", "ERR:REFUSED|ENGINE_LIVE|set ppr"); only("ota check", "ERR:REFUSED|ENGINE_LIVE|ota check");
  cmd("valve1 off"); runMs(50);
  size_t m = lines.size();
  cmd("rpmdetail on"); cmd("rpmdetail off"); cmd("set ppr 2"); cmd("set ppr 1"); cmd("set sdlog off"); cmd("set sdlog on");
  CHECK(hasLine(m, "RPM detail ON.") && hasLine(m, "OK") && hasLine(m, "SD log OFF") && hasLine(m, "SD log ON") && countSince(m, "ERR:REFUSED") == 0,
        "not live: the same commands run");
  // TRIP_LATCHED (E04: link lost with valve1 open)
  sendRaw("hb"); cmd("valve1 on");
  for (int i = 0; i < 5000 && tripCode == 0; i++) runMs(1);
  CHECK(tripCode == 4, "E04 latched");
  runMs(1600);
  struct { const char* c; const char* r; } latched[] = {
    {"pump 1300", "ERR:REFUSED|TRIP_LATCHED|pump"}, {"valve1 on", "ERR:REFUSED|TRIP_LATCHED|valve1 on"}, {"valve2 on", "ERR:REFUSED|TRIP_LATCHED|valve2 on"},
    {"ign on", "ERR:REFUSED|TRIP_LATCHED|ign on"}, {"esccal start", "ERR:REFUSED|TRIP_LATCHED|esccal start"}};
  for (auto& r : latched) only(r.c, r.r);
  m = lines.size(); cmd("pump 1000"); cmd("starter 1200"); cmd("starter off");
  CHECK(hasLine(m, "PUMP=1000") && hasLine(m, "STARTER=1200") && hasLine(m, "STARTER OFF"), "pump 1000 / starter not refused while latched");
  runMs(1500); cmd("ack");
  // ESTOP_HOLD
  cmd("estop");
  struct { const char* c; const char* r; } hold[] = {
    {"pump 1300", "ERR:REFUSED|ESTOP_HOLD|pump"}, {"valve1 on", "ERR:REFUSED|ESTOP_HOLD|valve1 on"}, {"valve2 on", "ERR:REFUSED|ESTOP_HOLD|valve2 on"},
    {"ign on", "ERR:REFUSED|ESTOP_HOLD|ign on"}, {"esccal start", "ERR:REFUSED|ESTOP_HOLD|esccal start"}};
  for (auto& r : hold) only(r.c, r.r);
  runMs(1600);
  // EGT_INVALID
  simEgtFault = MAX31855_FAULT_OPEN;
  for (int i = 0; i < 40 && egt.ok; i++) runMs(50);
  CHECK(!egt.ok, "EGT invalid");
  only("valve1 on", "ERR:REFUSED|EGT_INVALID|valve1 on"); only("valve2 on", "ERR:REFUSED|EGT_INVALID|valve2 on");
  only("pump 1300", "ERR:REFUSED|EGT_INVALID|pump"); only("ota confirm", "ERR:REFUSED|EGT_INVALID|ota confirm");
  only("ota check", "ERR:REFUSED|EGT_INVALID|ota check"); only("check ota", "ERR:REFUSED|EGT_INVALID|ota check");
  m = lines.size(); cmd("ota confirm force");
  CHECK(hasLine(m, "HTTP OTA: No update pending to confirm."), "'ota confirm force' skips the EGT check");
  m = lines.size(); cmd("ota check force");
  CHECK(hasLine(m, "HTTP OTA: Manual check requested by user...") && hasLine(m, "EV:OTA_ERR|NO_WIFI"), "'ota check force' skips the EGT check");
  CHECK(!valve1Cmd && !valve2Cmd && pumpTargetUs == 1000, "nothing energised while EGT invalid");
  simEgtFault = 0; waitEgtOk();
  cmd("valve1 on"); cmd("pump 1300"); runMs(1600);
  simEgtFault = MAX31855_FAULT_OPEN;
  for (int i = 0; i < 40 && egt.ok; i++) runMs(50);   // ok holds 600 ms after the last good frame
  m = lines.size(); cmd("pump 1200"); cmd("pump 1400");
  CHECK(hasLine(m, "PUMP=1200") && hasLine(m, "ERR:REFUSED|EGT_INVALID|pump") && pumpTargetUs == 1200, "EGT invalid: lowering a running pump allowed, raising refused");
  cmd("pump off"); simEgtFault = 0; waitEgtOk();
  // ENGINE_HOT
  simEgtC = 150; runMs(1500);
  only("ota confirm", "ERR:REFUSED|ENGINE_HOT|ota confirm"); only("set ota confirm", "ERR:REFUSED|ENGINE_HOT|ota confirm");
  only("ota check", "ERR:REFUSED|ENGINE_HOT|ota check"); only("set ota check", "ERR:REFUSED|ENGINE_HOT|ota check");
  m = lines.size(); cmd("set ota check force");
  CHECK(hasLine(m, "HTTP OTA: Manual check requested by user...") && hasLine(m, "EV:OTA_ERR|NO_WIFI"), "'set ota check force' skips the hot check");
  m = lines.size(); cmd("ota confirm force");
  CHECK(hasLine(m, "HTTP OTA: No update pending to confirm."), "'ota confirm force' skips the hot check");
  simEgtC = 25; runMs(1500);
  m = lines.size(); cmd("ota confirm");
  CHECK(hasLine(m, "HTTP OTA: No update pending to confirm."), "cold + valid: ota confirm passes the gate");
  // RANGE
  std::vector<std::pair<std::string, std::string>> range = {
    {"pump abc", "pump"}, {"pump 2001", "pump"}, {"pump 999", "pump"}, {"pump 1300x", "pump"}, {"pump 1e3", "pump"}, {"pump nan", "pump"},
    {"starter nan", "starter"}, {"starter 4294968596", "starter"}, {"starter 0x5DC", "starter"}, {"starter -1300", "starter"}, {"starter 1500.5", "starter"},
    {"set ppr 3", "set ppr"}, {"set ppr 1.0", "set ppr"}, {"set rpmfilter 19", "set rpmfilter"}, {"set rpmfilter 251", "set rpmfilter"}, {"set rpmfilter 5001", "set rpmfilter"},
    {"set rpmfilter 300us", "set rpmfilter"}, {"set startset 999", "set startset"}, {"set startset 2001", "set startset"},
    {"set pumpset abc", "set pumpset"}, {"set startstep 0", "set startstep"}, {"set pumpstep 101", "set pumpstep"}, {"set pumpstep 5.5", "set pumpstep"},
    {"set linktimeout 500", "set linktimeout"}, {"set pegtmax nan", "set pegtmax"}, {"set egtmax inf", "set egtmax"}, {"set maxrpm 1e400", "set maxrpm"},
    {"set wifi \"Unterminated Pw1", "set wifi"}, {"set wifi " + std::string(33, 'S') + " pw", "set wifi"},
    {"set wifi Net " + std::string(64, 'p'), "set wifi"}, {"set ota url https://example.com/" + std::string(192 - 20, 'u'), "set ota url"}};
  std::string urlBefore = otaUrl;
  for (auto& r : range) only(r.first, "ERR:REFUSED|RANGE|" + r.second);
  CHECK(pumpTargetUs == 1000 && startTargetUs == 1000 && pulsesPerRev == 1 && rpmMinPulseUs == 40 && startSetUs == 1200 && pumpSetUs == 1200 &&
        startStepUs == 10 && pumpStepUs == 10 && linkTimeoutMs == 3000 && pegtLimit == 740.0f && egtMaxLimit == 800.0f && maxRpmLimit == 160000.0f &&
        wifiSsid[0] == 0 && urlBefore == otaUrl, "RANGE: nothing changed");
  CHECK(!outHas("ERR:PUMP_RANGE") && !outHas("ERROR: starter") && !outHas("ERROR: ppr"), "old range texts gone");
}

// ---- limit setters while live: RAM at once, NVS only after the engine is no longer live ----
static void sc_cmd_deferred_nvs() {
  boot(); waitEgtOk(); runMs(100);
  startFuel(1300);
  int nv0 = nvsWrites; size_t m = lines.size();
  struct { const char* c; const char* reply; } s[] = {
    {"set egtmax 790", "egtMaxLimit=790.0"}, {"set pegtmax 735", "pegtLimit=735.0"}, {"set maxrpm 150000", "maxRpmLimit=150000"},
    {"set linktimeout 4000", "linkTimeoutMs=4000"}, {"set startset 1250", "startSetUs=1250"}, {"set pumpset 1350", "pumpSetUs=1350"},
    {"set startstep 15", "startStepUs=15"}, {"set pumpstep 25", "pumpStepUs=25"}};
  for (auto& x : s) {
    size_t mm = lines.size(); cmd(x.c);
    CHECK(hasLine(mm, x.reply) && countSince(mm, "CONFIG_DATA|") == 1, "live: '%s' -> %s + CONFIG_DATA", x.c, x.reply);
  }
  CHECK(egtMaxLimit == 790.0f && pegtLimit == 735.0f && maxRpmLimit == 150000.0f && linkTimeoutMs == 4000 && startSetUs == 1250 && pumpSetUs == 1350 &&
        startStepUs == 15 && pumpStepUs == 25, "applied in RAM at once");
  runMs(3000);
  CHECK(nvsWrites == nv0 && countSince(m, "NVS: Saved") == 0, "no NVS write while live (3 s)");
  cmd("pump off"); runMs(1500);
  CHECK(nvsWrites == nv0 && countSince(m, "NVS: Saved") == 0, "igniter still on: still deferred");
  uint64_t tOff = sim_us; cmd("ign off");
  CHECK(!engineLive(), "engine no longer live");
  runMs(20);
  auto sv = since(m, "NVS: Saved");
  CHECK(sv.size() == 1 && sv[0].t_us >= tOff && sv[0].t_us - tOff < 10000, "one NVS save right after the engine stopped being live");
  CHECK(nvsGet<float>("egtMaxLimit", 0) == 790.0f && nvsGet<float>("pegtLimit", 0) == 735.0f && nvsGet<float>("maxRpmLimit", 0) == 150000.0f &&
        nvsGet<uint16_t>("linkto", 0) == 4000 && nvsGet<uint16_t>("startset", 0) == 1250 && nvsGet<uint16_t>("pumpset", 0) == 1350 &&
        nvsGet<uint8_t>("startstep", 0) == 15 && nvsGet<uint8_t>("pumpstep", 0) == 25, "NVS holds every new value");
  runMs(1200);
  m = lines.size();
  cmd("set egtmax 780"); runMs(100); cmd("set egtmax 770"); runMs(2000);
  sv = since(m, "NVS: Saved");   // >= 999 ms: millis() truncation (EGT reads leave sim time off the millisecond grid)
  CHECK(sv.size() == 2 && sv[1].t_us - sv[0].t_us >= 999000 && sv[1].t_us - sv[0].t_us < 1010000 && nvsGet<float>("egtMaxLimit", 0) == 770.0f,
        "not live: at most one NVS write per second, last value saved (gap %.3f ms)", sv.size() == 2 ? (sv[1].t_us - sv[0].t_us) / 1e3 : -1.0);
  cmd("starter 1300"); runMs(200);
  m = lines.size(); cmd("set egtmax 760"); runMs(3000);
  CHECK(countSince(m, "NVS: Saved") == 0 && egtMaxLimit == 760.0f, "starter (cooling) alone counts as live: deferred");
  cmd("starter off"); runMs(1500);
  CHECK(countSince(m, "NVS: Saved") == 1 && nvsGet<float>("egtMaxLimit", 0) == 760.0f, "saved after the starter ramped down");
}

// ---- NaN / garbage in NVS and in /ECUCFG.TXT -> defaults ----
static void sc_cmd_cfg_garbage() {
  subCase("NVS garbage -> defaults + notices", [] {
    nvsPut<float>("pegtLimit", NAN); nvsPut<float>("egtMaxLimit", INFINITY); nvsPut<float>("maxRpmLimit", 1e9f);
    nvsPut<uint8_t>("ppr", 7); nvsPut<uint32_t>("rpmfilter", 0); nvsPut<uint8_t>("rpmedge", 9);
    nvsPut<uint16_t>("startset", 50); nvsPut<uint16_t>("pumpset", 65535); nvsPut<uint8_t>("startstep", 0); nvsPut<uint8_t>("pumpstep", 200);
    nvsPut<uint16_t>("linkto", 500);
    boot(); runMs(100);
    CHECK(pegtLimit == 740.0f && egtMaxLimit == 800.0f && maxRpmLimit == 160000.0f && pulsesPerRev == 1 && rpmMinPulseUs == 40 && rpmEdgeMode == RISING &&
          startSetUs == 1200 && pumpSetUs == 1200 && startStepUs == 10 && pumpStepUs == 10 && linkTimeoutMs == 3000, "every garbage value replaced by its default");
    for (const char* n : {"CFG(NVS): pegtmax invalid -> default 740", "CFG(NVS): egtmax invalid -> default 800", "CFG(NVS): maxrpm invalid -> default 160000",
                          "CFG(NVS): ppr invalid -> default 1", "CFG(NVS): rpmfilter invalid -> default 40", "CFG(NVS): rpmedge invalid -> default RISING",
                          "CFG(NVS): startset invalid -> default 1200", "CFG(NVS): pumpset invalid -> default 1200", "CFG(NVS): startstep invalid -> default 10",
                          "CFG(NVS): pumpstep invalid -> default 10", "CFG(NVS): linktimeout invalid -> default 3000"})
      CHECK(hasLine(0, n), "notice '%s'", n);
    runMs(2000);
    CHECK(fuelPadsOff() && near(us(PIN_ESC_START), 1000) && tripCode == 0, "outputs safe, no trip");
  });
  subCase("NVS rpmfilter above the range -> clamped", [] {
    nvsPut<float>("pegtLimit", 740.0f); nvsPut<uint32_t>("rpmfilter", 99999);
    boot();
    CHECK(rpmMinPulseUs == 250 && hasLine(0, "CFG(NVS): rpmfilter out of range -> clamped to 250"), "clamped to 250 with a notice (%u)", (unsigned)rpmMinPulseUs);
    // RPM v2: the module then applies the limit/ppr rule (160000, ppr 1 -> 97 us) and says so
    CHECK(rpmV2.minPulseUs() == 97 && hasLine(0, "RPM FILTER: requested 250 us clamped to 97 us (limit/ppr)"), "limit/ppr clamp notice (%u)", (unsigned)rpmV2.minPulseUs());
  });
  subCase("NVS rpmfilter = old default 450 -> clamped", [] {
    nvsPut<float>("pegtLimit", 740.0f); nvsPut<uint32_t>("rpmfilter", 450);
    boot(); runMs(100);
    CHECK(rpmMinPulseUs == 250 && hasLine(0, "CFG(NVS): rpmfilter out of range -> clamped to 250"), "old default 450 -> 250 with a notice");
    size_t m = lines.size(); cmd("getcfg");
    CHECK(since(m, "CONFIG_DATA|").size() == 1 && since(m, "CONFIG_DATA|")[0].s.find(" | RPM_FILTER=97 | ") != std::string::npos, "CONFIG_DATA RPM_FILTER = effective 97");
  });
  subCase("/ECUCFG.TXT garbage -> defaults (loadcfg)", [] {
    sdFiles["/ECUCFG.TXT"] = "# test\nppr=abc\nrpmfilter=-5\nrpmedge=sideways\nstartset=12x\npumpset=\nstartstep=0x10\npumpstep=7\n"
                             "linktimeout=999\npegtmax=nan\negtmax=inf\nmaxrpm=1e400\n";
    boot(); runMs(100);
    cmd("set egtmax 790"); cmd("set pumpset 1300"); cmd("set ppr 2"); cmd("set pegtmax 700"); runMs(1200);
    size_t m = lines.size(); cmd("loadcfg");
    CHECK(pegtLimit == 740.0f && egtMaxLimit == 800.0f && maxRpmLimit == 160000.0f && pulsesPerRev == 1 && rpmMinPulseUs == 40 && rpmEdgeMode == RISING &&
          startSetUs == 1200 && pumpSetUs == 1200 && startStepUs == 10 && pumpStepUs == 7 && linkTimeoutMs == 3000, "invalid values -> defaults, valid pumpstep=7 applied");
    for (const char* n : {"CFG(SD): pegtmax invalid -> default 740", "CFG(SD): egtmax invalid -> default 800", "CFG(SD): maxrpm invalid -> default 160000",
                          "CFG(SD): ppr invalid -> default 1", "CFG(SD): rpmfilter invalid -> default 40", "CFG(SD): rpmedge invalid -> default RISING",
                          "CFG(SD): startset invalid -> default 1200", "CFG(SD): pumpset invalid -> default 1200", "CFG(SD): startstep invalid -> default 10",
                          "CFG(SD): linktimeout invalid -> default 3000"})
      CHECK(hasLine(m, n), "notice '%s'", n);
    CHECK(hasLine(m, "LOADCFG: applied 11 keys.") && hasLine(m, "Config reloaded.") && countSince(m, "CONFIG_DATA|") == 1, "import reply");
    CHECK(nvsGet<float>("egtMaxLimit", 0) == 800.0f && nvsGet<uint8_t>("pumpstep", 0) == 7 && nvsGet<uint8_t>("ppr", 0) == 1, "imported values written to NVS");
  });
}

// ---- /ECUCFG.TXT never sets an output; boot never imports it ----
static void sc_cmd_sd_config() {
  subCase("loadcfg ignores pump=/start=", [] {
    sdFiles["/ECUCFG.TXT"] = "pump=1800\nstart=1700\nPUMP=1900\nStart = 1600\nEGTMAX=790\nppr=1\n";
    boot(); waitEgtOk(); runMs(100);
    size_t ev0 = simEvt.size(), m = lines.size();
    cmd("loadcfg"); runMs(2000);
    CHECK(hasLine(m, "LOADCFG: 'pump=' ignored (a config file never sets an output).") && hasLine(m, "LOADCFG: 'start=' ignored (a config file never sets an output).") &&
          countSince(m, "LOADCFG: '") == 4, "pump=/start= (any case) ignored with a notice");
    CHECK(egtMaxLimit == 790.0f && hasLine(m, "Config reloaded."), "the other keys are imported (EGTMAX upper case)");
    bool moved = false;
    for (size_t i = ev0; i < simEvt.size(); i++) {
      const SimEvt& e = simEvt[i]; std::string k = e.kind;
      if (k == "pwm" && (e.pin == PIN_ESC_PUMP || e.pin == PIN_ESC_START) && !near(e.value, 1000)) moved = true;
      if (k == "gpio" && e.value != 0 && (e.pin == PIN_VALVE_1 || e.pin == PIN_VALVE_2 || e.pin == PIN_IGN)) moved = true;
    }
    CHECK(!moved && pumpTargetUs == 1000 && startTargetUs == 1000 && escBoth(1000) && fuelPadsOff(), "no output moved");
  });
  subCase("boot ignores /ECUCFG.TXT (NVS present)", [] {
    nvsPut<float>("pegtLimit", 740.0f); nvsPut<float>("egtMaxLimit", 790.0f);
    sdFiles["/ECUCFG.TXT"] = "egtmax=700\nppr=2\npump=1800\nstart=1700\n";
    boot(); runMs(2000);
    CHECK(egtMaxLimit == 790.0f && pulsesPerRev == 1 && !outHas("LOADCFG") && escBoth(1000) && pumpTargetUs == 1000 && startTargetUs == 1000,
          "NVS values kept, SD file not read, outputs 1000 us");
  });
  subCase("boot ignores /ECUCFG.TXT (NVS empty)", [] {
    sdFiles["/ECUCFG.TXT"] = "egtmax=700\nppr=2\n";
    boot();
    CHECK(egtMaxLimit == 800.0f && pulsesPerRev == 1 && hasLine(0, "NVS: No saved config found in flash NVS.") && !outHas("LOADCFG"), "defaults, SD file not read");
  });
}

// ---- the WiFi password never appears in an echo, a log or the SD export ----
static void sc_cmd_wifi_secret() {
  boot(); runMs(100);
  const std::string pw1 = "Secr3t!Pass", pw2 = "Pa ss  W0rd", pw3 = "CrcPa55", pw4 = "DropPa55", pw5 = "StalePa55", pw6 = "BadPa55";
  size_t m = lines.size(); cmd("set wifi MyNet " + pw1);
  CHECK(hasLine(m, "-> [RX Received]: set wifi MyNet ****") && WiFi.lastSsid == "MyNet" && WiFi.lastPass == pw1, "plain: password echoed as ****");
  m = lines.size(); cmd("set wifi \"My Home Net\"   " + pw2);
  CHECK(hasLine(m, "-> [RX Received]: set wifi \"My Home Net\" ****") && WiFi.lastSsid == "My Home Net" && WiFi.lastPass == pw2,
        "quoted SSID with spaces; password = rest of the line verbatim ('%s')", WiFi.lastPass.c_str());
  m = lines.size(); sendCrc("set wifi CrcNet " + pw3); runMs(5);
  CHECK(hasLine(m, "-> [RX OK]: set wifi CrcNet ****") && WiFi.lastPass == pw3, "CRC line: masked");
  m = lines.size(); cmd("set wifi DropNet " + pw4);
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: set wifi DropNet ****") && WiFi.lastSsid == "CrcNet", "dropped plain line (checksum mode): masked");
  m = lines.size(); sendRaw(withBadCrc("set wifi BadNet " + pw6)); runMs(5);
  CHECK(hasLine(m, "-> [RX NOISE DROPPED]: set wifi BadNet ****"), "wrong-CRC line: masked (CRC suffix too)");
  runMs(5100);
  m = lines.size(); sendRaw("set wifi StaleNet " + pw5); stallMs(400); runMs(5);
  CHECK(hasLine(m, "-> [RX STALE DROPPED]: set wifi StaleNet ****") && WiFi.lastSsid == "CrcNet", "stale line: masked");
  m = lines.size(); cmd("set wifi \"Open Net Hidd3nPw");
  CHECK(hasLine(m, "-> [RX Received]: set wifi \" ****") && hasLine(m, "ERR:REFUSED|RANGE|set wifi"), "unterminated quote: refused, everything after the quote masked");
  m = lines.size(); cmd("SET WIFI UpNet UpPa55");
  CHECK(hasLine(m, "-> [RX Received]: SET WIFI UpNet ****") && WiFi.lastPass == "UpPa55", "upper-case keyword: masked");
  m = lines.size(); cmd("set wifi OpenNet");
  CHECK(hasLine(m, "-> [RX Received]: set wifi OpenNet") && WiFi.lastSsid == "OpenNet" && WiFi.lastPass == "", "SSID only (open network)");
  std::string s32(32, 'S'), p63(63, 'q');
  cmd("set wifi " + s32 + " " + p63);
  CHECK(std::string(wifiSsid) == s32 && std::string(wifiPass) == p63, "32-char SSID + 63-char password accepted");
  cmd("set wifi \"My Home Net\" " + pw2);
  runMs(1200);
  m = lines.size(); cmd("savecfg");
  std::string f = sdFiles["/ECUCFG.TXT"];
  CHECK(hasLine(m, "SAVECFG: OK -> /ECUCFG.TXT") && f.find("wifissid=My Home Net") != std::string::npos && f.find("wifipass") == std::string::npos &&
        f.find(pw2) == std::string::npos && f.find("pump=") == std::string::npos && f.find("start=") == std::string::npos, "SD export: SSID, no password, no outputs");
  CHECK(nvsStore["wifipass"] == pw2, "NVS keeps the password");
  m = lines.size(); cmd("getcfg");
  auto c = since(m, "CONFIG_DATA|");
  CHECK(c.size() == 1 && c[0].s.find(" | WIFI_SSID=My Home Net | ") != std::string::npos && c[0].s.find(pw2) == std::string::npos, "CONFIG_DATA: SSID only");
  for (const std::string& p : std::vector<std::string>{pw1, pw2, pw3, pw4, pw5, pw6, "Hidd3nPw", "UpPa55", p63})
    CHECK(!outHas(p) && !sdHas(p), "'%s' never printed or logged", p.c_str());
}

// ---- mixed-case SSID / password / URL survive ----
static void sc_cmd_case() {
  boot(); runMs(100);
  cmd("set wifi MiXeD_Net PaSsWoRd_X");
  CHECK(std::string(wifiSsid) == "MiXeD_Net" && std::string(wifiPass) == "PaSsWoRd_X" && WiFi.lastSsid == "MiXeD_Net" && WiFi.lastPass == "PaSsWoRd_X", "WiFi args keep their case");
  const std::string url = "https://Example.COM/Fw/ECU_Build.BIN";
  size_t m = lines.size(); cmd("SET OTA URL " + url);
  auto c = since(m, "CONFIG_DATA|");
  CHECK(std::string(otaUrl) == url && hasLine(m, "HTTP OTA: Host URL set to -> " + url) && c.size() == 1 &&
        c[0].s.find(" | OTA_URL=" + url + " | ") != std::string::npos && c[0].s.find(" | WIFI_SSID=MiXeD_Net | ") != std::string::npos,
        "OTA URL keeps its case (upper-case keyword); CONFIG_DATA too");
  const std::string url2 = "HTTPS://Example.ORG/A/b.Bin";
  cmd("Set Ota Host " + url2);
  CHECK(std::string(otaUrl) == url2, "'set ota host' keeps the case ('%s')", otaUrl);
  runMs(1200);
  CHECK(nvsStore["otaurl"] == url2 && nvsStore["wifissid"] == "MiXeD_Net" && nvsStore["wifipass"] == "PaSsWoRd_X", "NVS keeps the case");
  cmd("savecfg");
  std::string f = sdFiles["/ECUCFG.TXT"];
  CHECK(f.find("otaurl=" + url2) != std::string::npos && f.find("wifissid=MiXeD_Net") != std::string::npos, "SD export keeps the case");
  sdFiles["/ECUCFG.TXT"] = "WifiSsid=Other_NET\nOTAURL=https://Example.NET/B.Bin\nwifipass=Pw_From_File\n";
  m = lines.size(); cmd("loadcfg");
  CHECK(std::string(wifiSsid) == "Other_NET" && std::string(otaUrl) == "https://Example.NET/B.Bin" && std::string(wifiPass) == "Pw_From_File" &&
        hasLine(m, "Config reloaded."), "SD import keeps the case of the values");
  CHECK(!outHas("Pw_From_File"), "imported password not printed");
  cmd("set wifi a|b pw1x");
  m = lines.size(); cmd("getcfg");
  c = since(m, "CONFIG_DATA|");
  CHECK(c.size() == 1 && c[0].s.find(" | WIFI_SSID=a?b | ") != std::string::npos, "'|' in the SSID printed as '?' in CONFIG_DATA");
}

// ---- ESC calibration ----
static void sc_cmd_esccal() {
  boot(); waitEgtOk(); runMs(100);
  subCase("holds 2000 us for 5 s, then 1000 us", [] {
    size_t m = lines.size();
    cmd("esccal start");
    CHECK(escCalActive && hasLine(m, ESCCAL_WARN) && hasLine(m, "ESC CAL: MAX 2000us. Auto-drop to MIN after 5s.") && sdEventsContaining("ESCCAL START") == 1,
          "start: warning + MAX line + SD event");
    uint32_t t0 = escCalStartMs; bool held = true, safe = true;
    while (millis() - t0 < 4995) { runMs(5); held = held && escBoth(2000); safe = safe && valvesIgnLow(); }
    std::string w = lastWebData();
    CHECK(held && safe && escCalActive, "both ESC pads 2000 us, valves + igniter off for 4.995 s");
    CHECK(webField(w, "LIVE") == "1" && webField(w, "PUMP") == "2000us" && webField(w, "START") == "2000us", "telemetry: LIVE=1 PUMP/START 2000us");
    while (escCalActive && millis() - t0 < 7000) runMs(1);
    uint32_t dt = millis() - t0;
    CHECK(countSince(m, "ESC CAL: dropped to MIN 1000us (done).") == 1 && dt >= 5000 && dt <= 5001 && escBoth(1000), "drop to 1000 us after %u ms", dt);
    size_t ev0 = simEvt.size();
    runMs(3000);
    bool rewrote = false;
    for (size_t i = ev0; i < simEvt.size(); i++) if (std::string(simEvt[i].kind) == "pwm" && !near(simEvt[i].value, 1000)) rewrote = true;
    CHECK(!rewrote && escBoth(1000) && pumpTargetUs == 1000 && startTargetUs == 1000 && !engineLive(), "stays at 1000 us, not live");
  });
  subCase("other output commands refused while active", [] {
    cmd("esccal start"); runMs(200);
    struct { const char* c; const char* r; } t[] = {
      {"pump 1300", "ERR:REFUSED|ENGINE_LIVE|pump"}, {"pump 1000", "ERR:REFUSED|ENGINE_LIVE|pump"}, {"starter 1500", "ERR:REFUSED|ENGINE_LIVE|starter"},
      {"valve1 on", "ERR:REFUSED|ENGINE_LIVE|valve1 on"}, {"valve2 on", "ERR:REFUSED|ENGINE_LIVE|valve2 on"}, {"ign on", "ERR:REFUSED|ENGINE_LIVE|ign on"},
      {"set pumpramp off", "ERR:REFUSED|ENGINE_LIVE|set pumpramp off"}, {"set starterramp off", "ERR:REFUSED|ENGINE_LIVE|set starterramp off"},
      {"esccal start", "ERR:REFUSED|ENGINE_LIVE|esccal start"}, {"loadcfg", "ERR:REFUSED|ENGINE_LIVE|loadcfg"}};
    for (auto& x : t) { size_t m = lines.size(); cmd(x.c); CHECK(hasLine(m, x.r), "'%s' -> %s", x.c, x.r); }
    CHECK(escCalActive && escBoth(2000) && valvesIgnLow() && pumpRampEnabled && starterRampEnabled, "calibration unchanged");
    size_t m = lines.size(); cmd("getcfg");
    CHECK(countSince(m, "CONFIG_DATA|") == 1, "read-only commands still answered");
  });
  for (const char* s : SIM_STOP_CMDS) {
    subCase(std::string("cancelled by '") + s + "'", [s] {
      cmd("esccal start"); runMs(500);
      bool on = escBoth(2000);
      size_t m = lines.size(); cmd(s);
      CHECK(on && !escCalActive && escBoth(1000) && hasLine(m, "ESC CAL cancelled.") && countSince(m, "ESC CAL: not active.") == 0, "'%s' cancels: both ESCs 1000 us at once", s);
      runMs(6000);
      CHECK(escBoth(1000) && countSince(m, "ESC CAL: dropped") == 0 && fuelPadsOff(), "stays cancelled");
    });
  }
  subCase("cancelled by a STOP with a wrong CRC / upper case", [] {
    sendCrc("esccal start"); runMs(300);   // checksum mode on
    size_t m = lines.size(); sendRaw(withBadCrc("esccal cancel")); runMs(5);
    CHECK(!escCalActive && escBoth(1000) && hasLine(m, "ESC CAL cancelled."), "'esccal cancel' + wrong CRC cancels (checksum mode)");
    sendCrc("esccal start"); runMs(300);
    m = lines.size(); cmd("ESCCAL  OFF");
    CHECK(!escCalActive && escBoth(1000) && hasLine(m, "ESC CAL cancelled."), "'ESCCAL  OFF' cancels");
  });
  subCase("refused when live, latched or in the estop hold", [] {
    cmd("starter 1300"); runMs(1200);
    size_t m = lines.size(); cmd("esccal start");
    CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|esccal start") && !escCalActive && countSince(m, "WARNING: ESC CAL") == 0, "starter running -> ENGINE_LIVE");
    cmd("starter off"); runMs(1500);
    cmd("valve1 on");
    m = lines.size(); cmd("esccal start");
    CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|esccal start") && !escCalActive, "valve open -> ENGINE_LIVE");
    sendRaw("hb"); runMs(5);
    for (int i = 0; i < 5000 && tripCode == 0; i++) runMs(1);
    runMs(1600);
    m = lines.size(); cmd("esccal start");
    CHECK(tripCode == 4 && hasLine(m, "ERR:REFUSED|TRIP_LATCHED|esccal start") && !escCalActive, "latched -> TRIP_LATCHED");
    cmd("ack"); cmd("estop");
    m = lines.size(); cmd("esccal start");
    CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|esccal start") && !escCalActive, "estop hold -> ESTOP_HOLD");
    runMs(1600);
    m = lines.size(); cmd("esccal start");
    CHECK(escCalActive && hasLine(m, ESCCAL_WARN), "accepted after ack + hold");
    cmd("esccal cancel");
  });
}

// ---- lines buffered during a blocking operation > 300 ms are stale (STOP commands still run) ----
static void sc_cmd_stale_rx() {
  subCase("lines sent during boot", [] {
    sendRaw("set pumpstep 40"); sendRaw("estop");
    boot(); size_t m = lines.size(); runMs(5);
    CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 40") && pumpStepUs == 10 && hasLine(m, "-> [RX Received]: estop") && countSince(m, "EV:A0") == 1 &&
          hasLine(m, "EV:A04"), "boot: non-STOP stale, STOP runs (EGT already valid from the reads during setup() -> cold, EV:A04)");
  });
  boot(); waitEgtOk(); runMs(100);
  subCase("blocking automatic OTA check (2 s) in loop()", [] {
    strcpy(otaUrl, "https://ecu.example/fw/ECU_ManualV1.bin");
    settleEgt(120); settleEgt(25);   // a valid EGT >= 80 C seen since boot: with the EGT invalid the engine may be hot
    simHttpGetHook = [] { sendRaw("set pumpstep 33"); sendRaw("estop"); sendRaw("hb"); sendRaw("status"); sendRaw("ign off"); sim_advance_us(2000000); };
    WiFi.st = WL_CONNECTED; wifiConnecting = true;
    size_t m = lines.size(); runMs(50);   // the iteration with the 2 s call ends this runMs
    runMs(5);                              // next iteration reads what arrived meanwhile
    CHECK(simHttpGets == 1, "the check ran");
    CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 33") && pumpStepUs == 10, "non-STOP stale -> dropped");
    // the last EGT frame is 2 s old when the estop runs (before updateEgt) -> EGT invalid, hot seen before -> purge
    CHECK(hasLine(m, "-> [RX Received]: estop") && hasLine(m, "EV:A03|EGT=ERR") && countSince(m, "EV:A0") == 1, "estop still runs");
    CHECK(hasLine(m, "EV:LINK|ARMED"), "hb still counts as link evidence");
    CHECK(hasLine(m, "-> [RX STALE DROPPED]: status") && hasLine(m, "-> [RX Received]: ign off") && hasLine(m, "IGN OFF"), "status dropped, ign off runs");
    m = lines.size(); cmd("set pumpstep 34");
    CHECK(hasLine(m, "-> [RX Received]: set pumpstep 34") && pumpStepUs == 34, "a fresh line afterwards is accepted");
    runMs(5600);
    CHECK(!purgeActive && hasLine(m, "EV:A06|COOL_DONE|EGT=25.0"), "cold engine: the fail-closed purge ends 5 s after the EGT is valid again");
  });
  subCase("blocking command ('ota check', 1 s)", [] {
    strcpy(otaUrl, "https://ecu.example/fw/ECU_ManualV1.bin");
    WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);   // the automatic check (no hook)
    simHttpGetHook = [] { sendRaw("set pumpstep 36"); sendRaw("alloff"); sim_advance_us(1000000); };
    size_t m = lines.size(); sendRaw("ota check"); sendRaw("set pumpstep 35"); runMs(5);
    CHECK(hasLine(m, "HTTP OTA: Manual check requested by user...") && simHttpGets == 2, "manual check ran");
    CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 35") && hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 36") && pumpStepUs == 10,
          "lines queued before and during the call are stale");
    CHECK(hasLine(m, "-> [RX Received]: alloff") && hasLine(m, "EV:A05"), "alloff still runs");
    m = lines.size(); cmd("set pumpstep 37");
    CHECK(pumpStepUs == 37, "fresh line accepted");
  });
  subCase("loop stalls", [] {
    size_t m = lines.size(); sendRaw("set pumpstep 38"); stallMs(400); runMs(5);
    CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 38") && pumpStepUs == 10, "400 ms stall -> stale");
    m = lines.size(); sendRaw("set pumpstep 39"); stallMs(200); runMs(5);
    CHECK(hasLine(m, "-> [RX Received]: set pumpstep 39") && pumpStepUs == 39, "200 ms stall -> not stale");
    m = lines.size(); pushBytes("set pumps"); runMs(1); stallMs(400); pushBytes("tep 41\n"); runMs(5);
    CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 41") && pumpStepUs == 39, "line split across a stall -> stale as a whole");
    m = lines.size(); sendRaw("estop"); stallMs(400); runMs(5);
    CHECK(hasLine(m, "-> [RX Received]: estop") && hasLine(m, "EV:A04"), "STOP across a stall still runs");
  });
}

// ---- CONFIG_DATA line, getcfg, boot-time UART/WiFi settings ----
static void sc_cmd_getcfg_boot() {
  nvsPut<float>("pegtLimit", 740.0f); nvsStore["wifissid"] = "BootNet"; nvsStore["wifipass"] = "BootPw";
  boot(); runMs(100);
  CHECK(Serial.rxBufSize == 1024 && Serial.rxSizeSetBeforeBegin, "Serial.setRxBufferSize(1024) before Serial.begin");
  CHECK(!WiFi.persistentFlag && WiFi.persistentSetBeforeMode && WiFi.beginCalls == 1 && WiFi.lastSsid == "BootNet", "WiFi.persistent(false) before the first WiFi.mode/begin");
  size_t m = lines.size(), ev0 = simEvt.size(); cmd("getcfg");
  auto c = since(m, "CONFIG_DATA|");
  // NVS holds no "startset" key here: the old fallback value 1300 applies
  std::string want = "CONFIG_DATA|START_SET=1300 | PUMP_SET=1200 | START_STEP=10 | PUMP_STEP=10 | PEGT_MAX=740.0 | EGT_MAX=800.0 | MAX_RPM=160000"
                     " | WIFI_SSID=BootNet | OTA_URL=" + std::string(otaUrl) + " | PPR=1 | RPM_FILTER=40 | RPM_EDGE=RISING | LINK_TO=3000 | PROTO=2"
                     " | BUILD=01234567";
  CHECK(c.size() == 1 && c[0].s == want, "getcfg -> '%s'", c.empty() ? "" : c[0].s.c_str());
  bool oneWrite = false;
  for (size_t i = ev0; i < simEvt.size(); i++) if (std::string(simEvt[i].kind) == "serial" && simEvt[i].value == (long)want.size() + 2) oneWrite = true;
  CHECK(oneWrite, "CONFIG_DATA written with one Serial call (CR LF included)");
  CHECK(nonTelemetry(m).size() == 2, "echo + CONFIG_DATA only");
  cmd("starter 1300"); runMs(1200);
  m = lines.size(); cmd("getcfg");
  CHECK(countSince(m, "CONFIG_DATA|") == 1 && startTargetUs == 1300, "read-only, allowed while live");
}

// ---- millis() wrap: checksum mode, link watchdog, esccal hold, NVS save gap ----
static void bootNearWrap(uint32_t msBeforeWrap) {
  sim_us = ((1ULL << 32) - 20000ULL) * 1000ULL;
  boot(); waitEgtOk();
  while ((uint32_t)(0u - millis()) > msBeforeWrap) runMs(10);
}
static void sc_cmd_wrap() {
  subCase("checksum mode across the wrap", [] {
    bootNearWrap(2000);
    sendCrc("set pumpstep 21"); runMs(5); uint32_t t0 = csLastMs;
    while (millis() - t0 < 4900) runMs(10);
    size_t m = lines.size(); cmd("set pumpstep 22");
    CHECK(millis() < t0 && hasLine(m, "-> [RX NOISE DROPPED]: set pumpstep 22"), "dropped 4.9 s later (millis wrapped: %u < %u)", millis(), t0);
    while (millis() - t0 < 5000) runMs(1);
    m = lines.size(); cmd("set pumpstep 23");
    CHECK(pumpStepUs == 23, "accepted at 5.0 s");
  });
  subCase("link watchdog across the wrap", [] {
    bootNearWrap(1500);
    cmd("valve1 on"); sendRaw("hb"); runMs(5); uint32_t t0 = linkLastMs;
    while (tripCode == 0 && millis() - t0 < 6000) runMs(1);
    uint32_t dt = millis() - t0;
    CHECK(tripCode == 4 && millis() < t0 && dt >= 3000 && dt <= 3001, "E04 %u ms after the last hb", dt);
  });
  subCase("esccal hold across the wrap", [] {
    bootNearWrap(2500);
    cmd("esccal start"); uint32_t t0 = escCalStartMs; bool held = true;
    while (escCalActive && millis() - t0 < 7000) { runMs(1); if (escCalActive) held = held && escBoth(2000); }
    uint32_t dt = millis() - t0;
    CHECK(held && millis() < t0 && dt >= 5000 && dt <= 5001 && escBoth(1000), "held 2000 us, dropped after %u ms", dt);
  });
  subCase("NVS save gap across the wrap", [] {
    bootNearWrap(500);
    size_t m = lines.size();
    cmd("set egtmax 790"); runMs(50); cmd("set egtmax 780"); runMs(2000);
    auto sv = since(m, "NVS: Saved");   // >= 999 ms: millis() truncation
    CHECK(sv.size() == 2 && sv[1].t_us - sv[0].t_us >= 999000 && sv[1].t_us - sv[0].t_us < 1010000 && nvsGet<float>("egtMaxLimit", 0) == 780.0f,
          "second save 1 s after the first, across the wrap (gap %.3f ms)", sv.size() == 2 ? (sv[1].t_us - sv[0].t_us) / 1e3 : -1.0);
  });
}

// ---- a control byte inside a line: the STOP command after the last control byte runs whatever came before it ----
static void sc_cmd_rx_rescue() {
  loopStepUs = 1000;
  auto hotRun = [] { boot(); waitEgtOk(); settleEgt(300); startFuel(1300); };
  subCase("pump 1500 <ctl> estop", [&] {
    hotRun(); size_t m = lines.size(); long maxPump = 0;
    sendRaw(std::string("pump 1500\x01") + "estop");
    for (int i = 0; i < 20; i++) { runMs(1); maxPump = std::max(maxPump, padOut(PIN_ESC_PUMP)); }
    CHECK(hasLine(m, "EV:A03|EGT=300.0") && countSince(m, "EV:A0") == 1 && fuelPadsOff() && purgeActive && maxPump <= 1302,
          "estop runs (one EV line, fuel off, purge), pump never above 1300 us (%ld)", maxPump);
  });
  subCase("status <ctl> estop", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("status\x01") + "estop"); runMs(5);
    CHECK(hasLine(m, "EV:A03|EGT=300.0") && countSince(m, "EV:A0") == 1 && fuelPadsOff(), "estop runs, one EV line");
  });
  subCase("estop <ctl> estop", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("estop\x01") + "estop"); runMs(5);
    CHECK(countSince(m, "EV:A0") == 1 && fuelPadsOff() && purgeActive, "one EV line, fuel off, purge");
  });
  subCase("e <ctl> stop: the whole line is estop", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("e\x01") + "stop"); runMs(5);
    CHECK(hasLine(m, "EV:A03|EGT=300.0") && countSince(m, "EV:A0") == 1 && purgeActive && startTargetUs == 1300,
          "estop with its purge; no alloff after it (no EV:A05: %d)", countSince(m, "EV:A05"));
  });
  subCase("estop <ctl> status: the STOP before the control byte runs", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("estop\x01") + "status"); runMs(5);
    CHECK(hasLine(m, "EV:A03|EGT=300.0") && countSince(m, "EV:A0") == 1 && fuelPadsOff() && purgeActive, "estop runs once (one EV line, fuel off, purge)");
    int st = 0; for (auto& l : nonTelemetry(m)) if (l.s.find(" | LIVE=") != std::string::npos) st++;
    CHECK(countSince(m, "-> [RX Received]: status") == 0 && st == 0, "status not executed (%d status lines)", st);
  });
  subCase("pump off <ctl> garbage", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("pump off\x01") + "garbage"); runMs(5);
    CHECK(pumpTargetUs == ESC_SAFE_US && !valve1Cmd && pinState[PIN_VALVE_1] == 0 && padOut(PIN_ESC_PUMP) <= ESC_SAFE_US + 2 && countSince(m, "EV:A01") == 1,
          "pump off runs once (valves closed, pump at 1000 us, EV:A01)");
  });
  subCase("estop <ctl> alloff: the STOP after the control byte wins", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("estop\x01") + "alloff"); runMs(5);
    CHECK(countSince(m, "EV:A05") == 1 && countSince(m, "EV:A03") == 0 && countSince(m, "EV:A0") == 1 && fuelPadsOff(), "alloff only (one EV line)");
  });
  subCase("estop <ctl> x <ctl> alloff: middle text ignored, one STOP", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("estop\x01") + "pump 1500\x02" + "alloff"); runMs(5);
    CHECK(countSince(m, "EV:A05") == 1 && countSince(m, "EV:A0") == 1 && fuelPadsOff(), "alloff only");
  });
  subCase("estop #a1 <ctl> x#b2: '#' handled as on a STOP line", [&] {
    hotRun(); size_t m = lines.size();
    sendRaw(std::string("estop #a1\x01") + "x#b2"); runMs(5);
    CHECK(hasLine(m, "EV:A03|EGT=300.0") && countSince(m, "EV:A0") == 1 && fuelPadsOff(), "estop runs once");
  });
  subCase("CRC-valid line with a leading glitch byte", [] {
    boot(); waitEgtOk(); runMs(100);
    size_t m = lines.size();
    sendRaw("\x01" + withCrc("getcfg")); runMs(5);
    CHECK(countSince(m, "CONFIG_DATA|") == 1 && hasLine(m, "-> [RX OK]: getcfg"), "first getcfg#HH after port open runs");
    m = lines.size();
    sendRaw("\x02" + withCrc("set pumpstep 37")); runMs(5);
    CHECK(pumpStepUs == 37 && countSince(m, "EV:A0") == 0, "CRC-valid setter with a glitch byte runs, nothing else");
  });
}
