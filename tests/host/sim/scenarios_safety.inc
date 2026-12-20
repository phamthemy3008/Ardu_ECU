// =============================== Boot, hard safety, trips, purge, button (A1) ===============================
// Included by harness.cpp (uses its helpers). Every scenario runs in its own forked process.
// S1: outputs forced safe at the very start of setup(), even if a CPU-only reset left them energised
static void sc_boot_safe_first() {
  // state left by a previous run (panic while running): valves/igniter HIGH, both ESC pads on LEDC at 1300/1400 us
  pinState[PIN_VALVE_1] = pinState[PIN_VALVE_2] = pinState[PIN_IGN] = 1;
  pinRoute[PIN_ESC_PUMP] = pinRoute[PIN_ESC_START] = 1;
  ledcDuty[PIN_ESC_PUMP] = (uint32_t)lround(1300.0 * 65535.0 / 20000.0);
  ledcDuty[PIN_ESC_START] = (uint32_t)lround(1400.0 * 65535.0 / 20000.0);
  simResetReason = ESP_RST_PANIC;
  boot();
  size_t firstIo = simEvt.size();
  for (size_t i = 0; i < simEvt.size(); i++) {
    std::string k = simEvt[i].kind;
    if (k == "serial" || k == "sd" || k == "nvs" || k == "wifi") { firstIo = i; break; }
  }
  CHECK(firstIo < simEvt.size() && firstIo > 0, "found first Serial/SD/NVS/WiFi event at index %zu", firstIo);
  // level of each fuel/ign pad at the moment of the first I/O event
  int lvl[64]; long pwmUs[64]; int route[64];
  for (int p = 0; p < 64; p++) lvl[p] = -1, pwmUs[p] = -1, route[p] = -1;
  lvl[PIN_VALVE_1] = lvl[PIN_VALVE_2] = lvl[PIN_IGN] = 1; route[PIN_ESC_PUMP] = route[PIN_ESC_START] = 1;
  pwmUs[PIN_ESC_PUMP] = 1300; pwmUs[PIN_ESC_START] = 1400;
  bool regFirst = false;
  for (size_t i = 0; i < firstIo; i++) {
    const SimEvt& e = simEvt[i]; std::string k = e.kind;
    if (i == 0) regFirst = (k == "reg");
    if (k == "reg" && e.pin == (GPIO_OUT_W1TC_REG & 0xFFFF)) { for (int b = 0; b < 32; b++) if (e.value & (1L << b)) lvl[b] = 0; }
    if (k == "reg" && e.pin == (GPIO_OUT1_W1TC_REG & 0xFFFF)) { for (int b = 0; b < 8; b++) if (e.value & (1L << b)) lvl[32 + b] = 0; }
    if (k == "gpio") lvl[e.pin] = (int)e.value;
    if (k == "route_gpio") route[e.pin] = 0;
    if (k == "route_ledc") { route[e.pin] = 1; pwmUs[e.pin] = e.value; }
    if (k == "pwm") pwmUs[e.pin] = e.value;
  }
  CHECK(regFirst, "very first action of setup() is the register-level safe write");
  CHECK(lvl[PIN_VALVE_1] == 0 && lvl[PIN_VALVE_2] == 0 && lvl[PIN_IGN] == 0, "valves + igniter LOW before any Serial/SD/NVS/WiFi work (V1=%d V2=%d IGN=%d)", lvl[PIN_VALVE_1], lvl[PIN_VALVE_2], lvl[PIN_IGN]);
  CHECK(route[PIN_ESC_PUMP] == 1 && near(pwmUs[PIN_ESC_PUMP], 1000) && route[PIN_ESC_START] == 1 && near(pwmUs[PIN_ESC_START], 1000),
        "both ESC pads re-attached at 1000 us before any I/O (pump route=%d %ld us, start route=%d %ld us)", route[PIN_ESC_PUMP], pwmUs[PIN_ESC_PUMP], route[PIN_ESC_START], pwmUs[PIN_ESC_START]);
  // ESC pad: plain GPIO LOW before LEDC re-attach, and 1000 us written as the very next action on that pad
  for (int pin : {PIN_ESC_PUMP, PIN_ESC_START}) {
    int iGpio = -1, iLedc = -1, iNext = -1;
    for (size_t i = 0; i < firstIo; i++) {
      const SimEvt& e = simEvt[i]; std::string k = e.kind;
      if (e.pin != pin) continue;
      if (k == "route_gpio" && iLedc < 0 && iGpio < 0) iGpio = (int)i;
      if (k == "route_ledc" && iLedc < 0) iLedc = (int)i;
      else if (iLedc >= 0 && iNext < 0 && (k == "pwm" || k == "route_gpio" || k == "gpio")) iNext = (int)i;
    }
    CHECK(iGpio >= 0 && iLedc > iGpio, "pin %d: routed to plain GPIO (idx %d) before the LEDC re-attach (idx %d)", pin, iGpio, iLedc);
    CHECK(iNext == iLedc + 1 && std::string(simEvt[iNext].kind) == "pwm" && near(simEvt[iNext].value, 1000),
          "pin %d: 1000 us written immediately after the LEDC attach (attach idx %d, next idx %d)", pin, iLedc, iNext);
  }
  // nothing energises a fuel/ign pad during the rest of boot
  bool reEnergised = false;
  for (size_t i = 0; i < simEvt.size(); i++) {
    const SimEvt& e = simEvt[i];
    if (std::string(e.kind) == "gpio" && e.value != 0 && (e.pin == PIN_VALVE_1 || e.pin == PIN_VALVE_2 || e.pin == PIN_IGN)) reEnergised = true;
    if (std::string(e.kind) == "pwm" && (e.pin == PIN_ESC_PUMP || e.pin == PIN_ESC_START) && !near(e.value, 1000)) reEnergised = true;
  }
  CHECK(!reEnergised, "no fuel/ign/ESC energising write anywhere during setup()");
  CHECK(fuelPadsOff() && near(us(PIN_ESC_START), 1000) && pinRoute[PIN_ESC_START] == 1, "end of setup: pads safe, ESCs at 1000 us");
}

// S1b: hooks registered, brown-out left enabled, EV:BOOT, task WDT + supervisor configured
static void sc_boot_report() {
  simResetReason = ESP_RST_TASK_WDT;
  boot();
  CHECK(simPanicHandler != nullptr, "panic hook registered (set_arduino_panic_handler)");
  CHECK(simShutdownHandler != nullptr, "shutdown handler registered (esp_register_shutdown_handler)");
  CHECK(simBrownoutRegWrites == 0, "brown-out detector not disabled (ECU_DISABLE_BROWNOUT=0), writes=%d", simBrownoutRegWrites);
  CHECK(countSince(0, "EV:BOOT") == 1, "exactly one EV:BOOT line (%d)", countSince(0, "EV:BOOT"));
  CHECK(hasLine(0, "EV:BOOT|RST=TASK_WDT|VER=" ECU_FW_VERSION "|PROTO=2|BUILD=01234567"), "EV:BOOT|RST=TASK_WDT|VER=" ECU_FW_VERSION "|PROTO=2 printed");
  CHECK(sdEventsContaining("EV:BOOT|RST=TASK_WDT|VER=" ECU_FW_VERSION "|PROTO=2|BUILD=01234567") == 1, "EV:BOOT logged to SD");
  CHECK(lines.back().s == "EV:BOOT|RST=TASK_WDT|VER=" ECU_FW_VERSION "|PROTO=2|BUILD=01234567", "EV:BOOT is the last line of setup() (last='%s')", lines.back().s.c_str());
  CHECK(simTwdtReconfigCalls == 1 && simTwdtCfg.timeout_ms == 8000 && simTwdtCfg.idle_core_mask == 0 && simTwdtCfg.trigger_panic,
        "TWDT reconfigured: %u ms, idle_core_mask=%u, panic=%d", simTwdtCfg.timeout_ms, simTwdtCfg.idle_core_mask, (int)simTwdtCfg.trigger_panic);
  CHECK(simLoopWdtSubscribed, "loop task subscribed to the TWDT");
  bool sup = false; for (auto t : simTimers) if (t->active && t->period_us == 50000) sup = true;
  CHECK(sup, "supervisor esp_timer running every 50 ms");
  runMs(1200);
  std::string w = lastWebData();
  std::regex tail(".* \\| VER=" + FW_VER_RE + " \\| PROTO=2 \\| TRIP=NONE \\| LINK=IDLE \\| PURGE=0 \\| LIVE=0 \\| RQ=[0-9]+ \\| REDGE=[0-9]+ \\| LOOP=[0-9]+$");
  CHECK(std::regex_match(w, tail), "WEB_DATA tail in the final order: '%s'", w.substr(w.find(" | VER") == std::string::npos ? 0 : w.find(" | VER")).c_str());
}

// S1c: reset reason names
static void sc_reset_reasons() {
  struct { esp_reset_reason_t r; const char* n; } t[] = {
    {ESP_RST_POWERON, "POWERON"}, {ESP_RST_EXT, "EXT"}, {ESP_RST_SW, "SW"}, {ESP_RST_PANIC, "PANIC"}, {ESP_RST_INT_WDT, "INT_WDT"},
    {ESP_RST_TASK_WDT, "TASK_WDT"}, {ESP_RST_WDT, "WDT"}, {ESP_RST_DEEPSLEEP, "DEEPSLEEP"}, {ESP_RST_BROWNOUT, "BROWNOUT"},
    {ESP_RST_SDIO, "SDIO"}, {ESP_RST_UNKNOWN, "OTHER"}, {ESP_RST_USB, "OTHER"}, {ESP_RST_JTAG, "OTHER"}, {ESP_RST_EFUSE, "OTHER"},
    {ESP_RST_PWR_GLITCH, "OTHER"}, {ESP_RST_CPU_LOCKUP, "OTHER"}};
  for (auto& e : t) { simResetReason = e.r; CHECK(std::string(resetReasonName()) == e.n, "reason %d -> %s (got %s)", (int)e.r, e.n, resetReasonName()); }
}

// S2: loop stall > 800 ms with fuel on -> supervisor cuts pump/valves/igniter, starter untouched; loop then trips E05
static void sc_supervisor_stall() {
  boot();
  startFuel(1300, 1250);
  CHECK(pinState[PIN_VALVE_1] == 1 && pinState[PIN_IGN] == 1 && near(us(PIN_ESC_PUMP), 1300), "engine running before the stall");
  size_t mark = lines.size();
  uint64_t t0 = sim_us;
  stallMs(750);
  CHECK(pinState[PIN_VALVE_1] == 1 && near(us(PIN_ESC_PUMP), 1300), "no action at 750 ms of stall");
  stallMs(150);   // 900 ms
  CHECK(fuelPadsOff(), "after 900 ms stall: valves/igniter LOW, pump 1000 us (V1=%d IGN=%d pump=%ld)", pinState[PIN_VALVE_1], pinState[PIN_IGN], us(PIN_ESC_PUMP));
  CHECK(near(us(PIN_ESC_START), 1250), "starter untouched by the supervisor (%ld us)", us(PIN_ESC_START));
  CHECK(supTrip, "supTrip flag set");
  // first action pad write time
  uint64_t tCut = 0; for (auto& e : simEvt) if (e.t_us > t0 && std::string(e.kind) == "gpio" && e.pin == PIN_VALVE_1 && e.value == 0) { tCut = e.t_us; break; }
  CHECK(tCut > t0 && (tCut - t0) >= 795000 && (tCut - t0) <= 860000, "cut %.1f ms after the stall began (> 800 ms after the last beat, + up to one 50 ms tick)", (tCut - t0) / 1000.0);
  stallMs(300);   // total stall 1200 ms
  // the loop resumes in the middle of an iteration that reaches applyOutputs() before its top: must not re-energise
  applyOutputs();
  CHECK(fuelPadsOff(), "applyOutputs() while supTrip is pending keeps fuel/igniter off");
  CHECK(countSince(mark, "ERR:E05") == 0, "nothing printed by the timer callback");
  runMs(20);
  auto e5 = since(mark, "ERR:E05|SUPERVISOR|MS=");
  CHECK(e5.size() == 1, "exactly one ERR:E05 line (%zu)", e5.size());
  if (!e5.empty()) { long ms = atol(e5[0].s.c_str() + strlen("ERR:E05|SUPERVISOR|MS=")); CHECK(ms >= 1200 && ms < 1300, "MS=%ld is the stall length", ms); }
  CHECK(tripCode == 5, "trip latched as E05 (%u)", (unsigned)tripCode);
  // No EGT frame was read during the 1.2 s stall (sample stale = EGT invalid) and fuel was on: thermal row, the running
  // starter (1250) is raised to the purge speed and the purge timer runs.
  CHECK(countSince(mark, "EV:A0") == 1 && hasLine(mark, "EV:A03|START=1300"), "one EV line: EV:A03|START=1300 (starter raised to the purge speed)");
  CHECK(purgeActive && startTargetUs == 1300, "purge timer running, starter target 1300 (%d)", startTargetUs);
  CHECK(!supTrip && fuelPadsOff() && !valve1Cmd && !ignCmd && pumpTargetUs == 1000, "state consistent after the trip");
  CHECK(sdEventsContaining("ERR:E05|SUPERVISOR|MS=") == 1, "E05 logged to SD");
  runMs(600);
  std::string w = lastWebData();
  CHECK(webField(w, "TRIP") == "E05", "telemetry TRIP=E05 (%s)", webField(w, "TRIP").c_str());
  long maxLoop = 0;
  for (auto& l : since(mark, "WEB_DATA|")) maxLoop = std::max(maxLoop, atol(webField(l.s, "LOOP").c_str()));
  CHECK(maxLoop >= 1200, "telemetry LOOP=%ld shows the stall", maxLoop);
  size_t m2 = lines.size();
  cmd("valve1 on");
  CHECK(hasLine(m2, "ERR:REFUSED|TRIP_LATCHED|valve1 on") && pinState[PIN_VALVE_1] == 0, "valve1 refused while latched");
  runMs(1000);
  CHECK(!simPanicked, "no task-WDT panic");
}

// S2b: supervisor takes no action when nothing is live, or below 800 ms
static void sc_supervisor_quiet() {
  boot();
  runMs(300);
  size_t ev0 = simEvt.size(), mark = lines.size();
  stallMs(2000);   // idle: nothing live
  bool wrote = false;
  for (size_t i = ev0; i < simEvt.size(); i++) { std::string k = simEvt[i].kind; if (k == "gpio" || k == "pwm") wrote = true; }
  CHECK(!wrote && !supTrip, "idle 2 s stall: no output write, no supTrip");
  runMs(50);
  CHECK(countSince(mark, "ERR:E05") == 0 && tripCode == 0, "idle stall: no E05");
  cmd("starter 1300"); runMs(1500);
  ev0 = simEvt.size();
  stallMs(1500);   // starter only (cooling) is not fuel/igniter
  wrote = false;
  for (size_t i = ev0; i < simEvt.size(); i++) { std::string k = simEvt[i].kind; if (k == "gpio" || k == "pwm") wrote = true; }
  CHECK(!wrote && !supTrip, "starter-only 1.5 s stall: no action");
  runMs(50);
  startFuel(1300);
  stallMs(700);
  CHECK(!supTrip && pinState[PIN_VALVE_1] == 1 && near(us(PIN_ESC_PUMP), 1300), "fuel on, 700 ms stall: no action");
  runMs(100);
  CHECK(tripCode == 0 && countSince(mark, "ERR:E05") == 0, "no E05 after a short stall");
  // igniter alone counts as live for the supervisor
  cmd("pump off"); cmd("ign on"); runMs(100);
  stallMs(900);
  CHECK(supTrip && pinState[PIN_IGN] == 0, "igniter-only 900 ms stall: igniter cut");
  runMs(20);
  CHECK(tripCode == 5, "E05 latched");
}

// S2c: task WDT backstop: loop hang > 8 s -> panic -> panic hook forces every output pad low
static void sc_twdt_panic() {
  boot();
  startFuel(1300, 1250);
  uint64_t t0 = sim_us;
  stallMs(9000);
  CHECK(simPanicked, "task WDT fired");
  CHECK(simPanicAtUs - t0 >= 7990000 && simPanicAtUs - t0 <= 8010000, "after %.3f s (timeout 8 s from the last feed)", (simPanicAtUs - t0) / 1e6);
  CHECK(pinState[PIN_VALVE_1] == 0 && pinState[PIN_VALVE_2] == 0 && pinState[PIN_IGN] == 0, "panic hook: valves/igniter low");
  CHECK(pinRoute[PIN_ESC_PUMP] == 0 && pinState[PIN_ESC_PUMP] == 0 && pinRoute[PIN_ESC_START] == 0 && pinState[PIN_ESC_START] == 0,
        "panic hook: both ESC pads detached from LEDC and low (signal loss)");
}

// S2d: panic / shutdown hooks on an energised output set
static void sc_hooks() {
  boot();
  startFuel(1300, 1300);
  CHECK(pinState[PIN_VALVE_1] == 1 && pinState[PIN_IGN] == 1 && pinRoute[PIN_ESC_PUMP] == 1, "energised");
  simShutdownHandler();
  CHECK(pinState[PIN_VALVE_1] == 0 && pinState[PIN_IGN] == 0 && pinRoute[PIN_ESC_PUMP] == 0 && pinRoute[PIN_ESC_START] == 0 &&
        pinState[PIN_ESC_PUMP] == 0 && pinState[PIN_ESC_START] == 0, "shutdown handler (esp_restart path) forces every pad low");
  pinState[PIN_VALVE_2] = 1; pinState[PIN_IGN] = 1; pinRoute[PIN_ESC_PUMP] = 1;
  arduino_panic_info_t info = {}; simPanicHandler(&info, simPanicArg);
  CHECK(pinState[PIN_VALVE_2] == 0 && pinState[PIN_IGN] == 0 && pinRoute[PIN_ESC_PUMP] == 0, "panic hook forces every pad low");
}

// S2e: blocking OTA check runs with the loop task unsubscribed from the TWDT, re-subscribed afterwards
static void sc_ota_check_wdt() {
  boot(); strcpy(otaUrl, "https://ecu.example/fw/ECU_ManualV1.bin");
  runMs(100);
  WiFi.st = WL_CONNECTED; wifiConnecting = true;
  runMs(100);
  CHECK(simHttpGets == 1, "automatic OTA check ran once (%d)", simHttpGets);
  CHECK(!simHttpGetWdtSubscribed, "HTTP GET ran with the loop task unsubscribed from the TWDT");
  CHECK(simLoopWdtSubscribed, "loop task re-subscribed afterwards");
  size_t m = lines.size();
  cmd("ota check");
  CHECK(simHttpGets == 2 && !simHttpGetWdtSubscribed && simLoopWdtSubscribed, "manual 'ota check' same");
  (void)m;
}

// S3: latched trip refuses pump/valve/ign/esccal until ack; ack refused while fuel on; starter accepted
static void sc_latch_ack() {
  boot();
  // ack with nothing latched and fuel off
  size_t m = lines.size();
  cmd("ack");
  CHECK(hasLine(m, "EV:ACK|NONE"), "ack with nothing latched -> EV:ACK|NONE");
  // ack refused while fuel on (nothing latched)
  cmd("valve1 on"); m = lines.size(); cmd("ack");
  CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|ack") && countSince(m, "EV:ACK") == 0, "ack refused while fuel is on");
  cmd("valve1 off");
  // latch E02
  settleEgt(300); startFuel(1300);
  for (int i = 0; i < 80 && tripCode == 0; i++) { simEgtC += 10; runMs(120); }
  CHECK(tripCode == 2, "E02 latched (%u)", (unsigned)tripCode);
  simEgtC = 120;
  runMs(2000);    // past the estop hold
  struct { const char* c; const char* reply; } refused[] = {
    {"pump 1300", "ERR:REFUSED|TRIP_LATCHED|pump"}, {"valve1 on", "ERR:REFUSED|TRIP_LATCHED|valve1 on"},
    {"valve2 on", "ERR:REFUSED|TRIP_LATCHED|valve2 on"}, {"ign on", "ERR:REFUSED|TRIP_LATCHED|ign on"},
    {"esccal start", "ERR:REFUSED|TRIP_LATCHED|esccal start"}};
  for (auto& r : refused) { m = lines.size(); cmd(r.c); CHECK(hasLine(m, r.reply), "'%s' -> %s", r.c, r.reply); }
  CHECK(!valve1Cmd && !valve2Cmd && !ignCmd && pumpTargetUs == 1000 && !escCalActive && fuelPadsOff(), "nothing energised while latched");
  CHECK(sdEventsContaining("REFUSED TRIP_LATCHED valve1 on") == 1, "refusal logged to SD");
  m = lines.size(); cmd("pump 1000"); CHECK(hasLine(m, "PUMP=1000"), "pump 1000 (not adding fuel) accepted");
  m = lines.size(); cmd("starter 1400");
  CHECK(hasLine(m, "STARTER=1400") && startTargetUs == 1400, "starter accepted while latched");
  m = lines.size(); cmd("starter off");
  CHECK(hasLine(m, "STARTER OFF"), "starter off accepted while latched");
  // ack while fuel forced on (not reachable through commands while latched) -> refused, latch kept
  valve2Cmd = true; m = lines.size(); cmd("ack");
  CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|ack") && tripCode == 2, "ack refused while fuel on, latch kept");
  valve2Cmd = false; runMs(10);
  m = lines.size(); cmd("ack");
  CHECK(hasLine(m, "EV:ACK|E02") && tripCode == 0, "ack -> EV:ACK|E02, latch cleared");
  CHECK(sdEventsContaining("EV:ACK|E02") == 1, "ack logged to SD");
  runMs(600);
  CHECK(webField(lastWebData(), "TRIP") == "NONE", "TRIP=NONE after ack");
  m = lines.size(); cmd("valve1 on");
  CHECK(hasLine(m, "VALVE1 ON") && pinState[PIN_VALVE_1] == 1, "valve1 accepted after ack");
}

// S4: E-stop hold 1500 ms after estop and after alloff (manual)
static void sc_estop_hold() {
  boot();
  runMs(300);
  size_t m = lines.size();
  cmd("estop");
  CHECK(hasLine(m, "EV:A04") && countSince(m, "EV:A0") == 1, "cool estop -> exactly EV:A04");
  uint64_t t0 = sim_us;
  m = lines.size(); cmd("valve1 on"); CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|valve1 on") && !valve1Cmd, "valve1 refused in hold");
  m = lines.size(); cmd("ign on");    CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|ign on") && !ignCmd, "ign refused in hold");
  m = lines.size(); cmd("pump 1300"); CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|pump"), "pump refused in hold");
  m = lines.size(); cmd("esccal start"); CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|esccal start") && !escCalActive, "esccal refused in hold");
  m = lines.size(); cmd("starter 1200"); CHECK(hasLine(m, "STARTER=1200"), "starter accepted in hold");
  runMs((uint32_t)(1400 - (sim_us - t0) / 1000));
  m = lines.size(); cmd("valve2 on"); CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|valve2 on"), "still refused at ~1.4 s");
  runMs(150);
  m = lines.size(); cmd("valve1 on"); CHECK(hasLine(m, "VALVE1 ON") && valve1Cmd, "accepted after 1.5 s (%.3f s)", (sim_us - t0) / 1e6);
  CHECK(tripCode == 0, "manual estop does not latch");
  m = lines.size(); cmd("alloff");
  CHECK(hasLine(m, "EV:A05") && !valve1Cmd && startTargetUs == 1000, "alloff");
  t0 = sim_us;
  m = lines.size(); cmd("valve2 on"); CHECK(hasLine(m, "ERR:REFUSED|ESTOP_HOLD|valve2 on"), "refused after alloff");
  runMs(1520);
  m = lines.size(); cmd("valve2 on"); CHECK(hasLine(m, "VALVE2 ON"), "accepted 1.5 s after alloff");
}

// S5: physical button
static void sc_button() {
  boot();
  startFuel(1300);
  size_t m = lines.size();
  uint64_t t0 = sim_us;
  pinInput[PIN_BUTTON] = LOW;
  uint64_t tCut = 0;
  for (int i = 0; i < 200 && !tCut; i++) { runMs(1); if (fuelPadsOff()) tCut = sim_us; }
  CHECK(tCut && tCut - t0 >= 30000 && tCut - t0 <= 33000, "press cuts fuel after the 30 ms debounce, while still held (%.1f ms)", (tCut - t0) / 1000.0);
  CHECK(countSince(m, "EV:A0") == 1 && countSince(m, "EV:A05") == 0, "estop semantics (one EV:A03/A04), not alloff");
  runMs(2500);
  CHECK(countSince(m, "EV:A05") == 0, "no alloff before 3 s");
  runMs(600);
  CHECK(countSince(m, "EV:A05") == 1, "held >= 3 s -> alloff (EV:A05)");
  pinInput[PIN_BUTTON] = HIGH; runMs(200);
  CHECK(countSince(m, "EV:A0") == 2, "release does nothing more");
  // 10 ms glitch: no action
  runMs(1600); startFuel(1300); m = lines.size();
  pinInput[PIN_BUTTON] = LOW; runMs(10); pinInput[PIN_BUTTON] = HIGH; runMs(100);
  CHECK(countSince(m, "EV:A0") == 0 && pinState[PIN_VALVE_1] == 1, "10 ms glitch ignored");
  // never confirms an OTA
  otaUpdatePending = true; otaNoticeStartMs = millis();
  m = lines.size();
  pinInput[PIN_BUTTON] = LOW; runMs(60); pinInput[PIN_BUTTON] = HIGH; runMs(100);
  CHECK(simHttpUpdates == 0 && countSince(m, "HTTP OTA") == 0, "button with an OTA pending: no OTA flash");
  CHECK(countSince(m, "EV:A0") == 1 && fuelPadsOff(), "button with an OTA pending: estop");
}

// S5b: a button held during boot is not a press
static void sc_button_stuck_at_boot() {
  pinInput[PIN_BUTTON] = LOW; setenv("SIM_KEEP_BUTTON", "1", 1);
  simEgtFault = MAX31855_FAULT_OPEN;     // EGT invalid after a reset other than power-on: a press would start a purge
  simResetReason = ESP_RST_EXT;
  boot();
  size_t m = lines.size();
  runMs(4000);
  CHECK(countSince(m, "EV:A0") == 0 && startTargetUs == 1000 && !purgeActive, "held at boot: no estop/purge, no alloff");
  pinInput[PIN_BUTTON] = HIGH; runMs(100);
  pinInput[PIN_BUTTON] = LOW; runMs(100);
  CHECK(countSince(m, "EV:A03|EGT=ERR") == 1 && purgeActive, "a real press afterwards works (purge with EGT invalid after an EXT reset)");
}

// S6: cooling purge
static void sc_purge() {
  loopStepUs = 1000;
  boot();
  runMs(500);
  // (a) EGT invalid after a valid EGT >= 80 C was seen (the engine may be hot): purge starts, 60 s time-out
  simEgtC = 120; runMs(500); simEgtC = 25; runMs(1500);
  simEgtFault = MAX31855_FAULT_OPEN; runMs(800);   // last valid sample older than 600 ms: EGT invalid
  size_t m = lines.size(); uint64_t t0 = sim_us;
  cmd("estop");
  CHECK(hasLine(m, "EV:A03|EGT=ERR") && countSince(m, "EV:A0") == 1, "estop with EGT invalid -> purge (fail-closed), one EV line");
  CHECK(purgeActive && startTargetUs == 1300, "starter target 1300");
  runMs(1000);
  CHECK(webField(lastWebData(), "PURGE") == "1" && webField(lastWebData(), "LIVE") == "1", "PURGE=1 LIVE=1");
  runMs(57500);
  CHECK(purgeActive && countSince(m, "EV:A06") == 0, "still purging at %.1f s", (sim_us - t0) / 1e6);
  runMs(2000);
  auto a6 = since(m, "EV:A06");
  CHECK(a6.size() == 1 && a6[0].s == "EV:A06|COOL_TIMEOUT", "EV:A06|COOL_TIMEOUT");
  // -1 ms: millis() truncates (EGT reads leave sim time off the millisecond grid)
  if (!a6.empty()) CHECK(a6[0].t_us - t0 >= 59999000 && a6[0].t_us - t0 <= 60010000, "after 60 s with EGT invalid (%.3f s)", (a6[0].t_us - t0) / 1e6);
  CHECK(!purgeActive && startTargetUs == 1000, "starter off");
  CHECK(sdEventsContaining("EV:A06|COOL_TIMEOUT") == 1, "logged to SD");

  // (b) hot then cooling: COOL_DONE 5 s after EGT < 80 C
  simEgtFault = 0; simEgtC = 300; runMs(2000);
  m = lines.size(); t0 = sim_us;
  cmd("estop");
  CHECK(hasLine(m, "EV:A03|EGT=300.0"), "hot estop -> EV:A03|EGT=300.0");
  runMs(10000);
  simEgtC = 85; runMs(3000);
  simEgtC = 75; runMs(3000);
  simEgtC = 81; runMs(500);      // blip above 80 resets the 5 s timer
  simEgtC = 70; uint64_t tCool = sim_us;
  runMs(4800);
  CHECK(purgeActive, "still purging 4.8 s after the last value >= 80");
  runMs(600);
  a6 = since(m, "EV:A06");
  CHECK(a6.size() == 1 && a6[0].s == "EV:A06|COOL_DONE|EGT=70.0", "EV:A06|COOL_DONE|EGT=70.0 (%s)", a6.empty() ? "-" : a6[0].s.c_str());
  if (!a6.empty()) CHECK(a6[0].t_us - tCool >= 5000000 && a6[0].t_us - tCool <= 5250000, "5 s below 80 C (%.3f s)", (a6[0].t_us - tCool) / 1e6);
  CHECK(!purgeActive && startTargetUs == 1000, "starter off after COOL_DONE");

  // (c) hot the whole time -> 120 s time-out
  simEgtC = 200; runMs(500);
  m = lines.size(); t0 = sim_us;
  cmd("estop");
  runMs(119000);
  CHECK(purgeActive, "still purging at 119 s");
  runMs(1500);
  a6 = since(m, "EV:A06");
  CHECK(a6.size() == 1 && a6[0].s == "EV:A06|COOL_TIMEOUT", "hot: COOL_TIMEOUT");
  if (!a6.empty()) CHECK(a6[0].t_us - t0 >= 119999000 && a6[0].t_us - t0 <= 120010000, "after 120 s (%.3f s)", (a6[0].t_us - t0) / 1e6);

  // (d) EGT invalid first, valid (hot) later -> the 120 s limit applies
  simEgtFault = MAX31855_FAULT_OPEN; runMs(500);
  m = lines.size(); t0 = sim_us;
  cmd("estop");
  runMs(30000); simEgtFault = 0; simEgtC = 150;
  runMs(40000);
  CHECK(purgeActive, "EGT became valid at 30 s: still purging at 70 s");
  runMs(51000);
  a6 = since(m, "EV:A06");
  CHECK(a6.size() == 1 && a6[0].s == "EV:A06|COOL_TIMEOUT" && a6[0].t_us - t0 >= 119999000, "then 120 s time-out");
}

// S6b: purge cancelled by the operator (starter command, alloff) and handed over when fuel comes back
static void sc_purge_cancel() {
  loopStepUs = 1000;
  boot();
  simEgtC = 300; runMs(1000);
  size_t m = lines.size();
  cmd("estop");
  CHECK(purgeActive, "purge running");
  runMs(1000);
  cmd("starter 1100");
  CHECK(!purgeActive && startTargetUs == 1100, "operator 'starter 1100' cancels the purge");
  simEgtC = 30; runMs(70000);
  CHECK(startTargetUs == 1100 && countSince(m, "EV:A06") == 0, "operator keeps the starter: no automatic stop");
  cmd("starter off");
  simEgtC = 300; runMs(500);
  cmd("estop"); CHECK(purgeActive, "purge running again");
  runMs(2000);
  cmd("alloff");
  CHECK(!purgeActive && startTargetUs == 1000, "alloff cancels the purge");
  runMs(2000);
  // operator estop with the starter already running and a cool engine: starter kept, EV:A03|START, no purge timer
  // (the operator stops it); an automatic cause with a running starter arms the timer (scenario estop_table)
  simEgtC = 40; cmd("starter 1250"); runMs(1500);
  m = lines.size();
  cmd("estop");
  CHECK(hasLine(m, "EV:A03|START=1250") && countSince(m, "EV:A0") == 1 && !purgeActive && startTargetUs == 1250, "running starter kept: EV:A03|START=1250, no purge timer");
  runMs(5500);
  CHECK(countSince(m, "EV:A06") == 0 && startTargetUs == 1250 && webField(lastWebData(), "PURGE") == "0", "cool, operator estop: starter still 1250, PURGE=0");
  cmd("starter off"); runMs(100);
  // fuel back on during a purge -> handed over, starter untouched
  simEgtC = 300; runMs(500);
  cmd("estop"); runMs(1600);
  m = lines.size();
  cmd("valve1 on"); cmd("pump 1200"); runMs(50);
  CHECK(!purgeActive && startTargetUs == 1300, "fuel on during the purge: purge handed over, starter stays at 1300");
  simEgtC = 30; runMs(10000);
  CHECK(startTargetUs == 1300 && countSince(m, "EV:A06") == 0, "no automatic starter stop while the operator runs fuel");
}

// S7: E02 still trips, cuts fuel at once, latches, logs
static void sc_e02() {
  boot();
  settleEgt(300); startFuel(1300);
  size_t m = lines.size();
  for (int i = 0; i < 300 && tripCode == 0; i++) { simEgtC += 3.0; runMs(120); }   // +25 C/s
  auto e2 = since(m, "ERR:E02|PEGT=");
  CHECK(e2.size() == 1, "exactly one ERR:E02 line (%zu)", e2.size());
  std::regex fmt("ERR:E02\\|PEGT=-?[0-9]+\\.[0-9]\\|EGT=-?[0-9]+\\.[0-9]");
  if (!e2.empty()) CHECK(std::regex_match(e2[0].s, fmt), "format '%s'", e2[0].s.c_str());
  CHECK(tripCode == 2 && fuelPadsOff() && pumpUs == 1000, "latched E02, fuel cut at once (pump %d)", pumpUs);
  CHECK(countSince(m, "EV:A03|EGT=") == 1 && countSince(m, "EV:A0") == 1, "one EV:A03|EGT=.. line (purge)");
  CHECK(purgeActive && startTargetUs == 1300, "cooling purge running");
  CHECK(sdEventsContaining("ERR:E02|PEGT=") == 1, "trip cause logged to SD");
  runMs(3000);
  CHECK(countSince(m, "ERR:E02") == 1, "reported once");
  size_t m2 = lines.size(); cmd("valve1 on");
  CHECK(hasLine(m2, "ERR:REFUSED|TRIP_LATCHED|valve1 on"), "refused until ack");
  m2 = lines.size(); cmd("ack");
  CHECK(hasLine(m2, "EV:ACK|E02"), "ack");
}

// S7b: E06 goes through the common trip function (detection is still the old pipeline)
static void sc_e06() {
  boot();
  cmd("set maxrpm 5000");
  double rpmNow = 0; rpmFn = [&](double) { return rpmNow; };
  startFuel(1200);
  size_t m = lines.size();
  for (int i = 0; i < 100 && tripCode == 0; i++) { rpmNow += 100; runMs(50); }
  auto e6 = since(m, "ERR:E06|");
  CHECK(e6.size() == 1, "one ERR:E06 line (%zu)", e6.size());
  std::regex fmt("ERR:E06\\|RPM=[0-9]+\\|LIMIT=5000");
  if (!e6.empty()) CHECK(std::regex_match(e6[0].s, fmt), "format '%s'", e6[0].s.c_str());
  CHECK(tripCode == 6 && fuelPadsOff(), "latched E06, fuel off");
  runMs(600);
  CHECK(webField(lastWebData(), "TRIP") == "E06", "TRIP=E06");
}

// S8: NaN / inf / garbage rejected by the limit setters
static void sc_limit_setters() {
  boot();
  runMs(100);
  int w0 = nvsWrites;
  const char* bad[] = {"nan", "NaN", "inf", "-inf", "infinity", "1e400", "740abc", "", "0x320", "7 40", "+", ".", "-", "e5", "740.0.1", "299", "1201", "-750"};
  for (const char* kw : {"pegtmax", "egtmax"}) {
    for (const char* b : bad) {
      size_t m = lines.size();
      cmd(std::string("set ") + kw + " " + b);
      std::string want = std::string("ERR:REFUSED|RANGE|set ") + kw;
      CHECK(hasLine(m, want) && since(m).size() == 2, "'set %s %s' -> %s", kw, b, want.c_str());
    }
  }
  const char* badRpm[] = {"nan", "inf", "1e400", "160000x", "", "4999", "250001", "0x30000"};
  for (const char* b : badRpm) { size_t m = lines.size(); cmd(std::string("set maxrpm ") + b); CHECK(hasLine(m, "ERR:REFUSED|RANGE|set maxrpm"), "'set maxrpm %s' refused", b); }
  CHECK(pegtLimit == 740.0f && egtMaxLimit == 800.0f && maxRpmLimit == 160000.0f, "limits unchanged (%.1f %.1f %.0f)", pegtLimit, egtMaxLimit, maxRpmLimit);
  CHECK(nvsWrites == w0, "nothing written to NVS (%d writes)", nvsWrites - w0);
  size_t m = lines.size(); cmd("set egtmax 790");
  CHECK(hasLine(m, "egtMaxLimit=790.0") && countSince(m, "CONFIG_DATA|") == 1 && egtMaxLimit == 790.0f, "valid egtmax accepted, same reply as before");
  m = lines.size(); cmd("set pegtmax 7.5e2");
  CHECK(hasLine(m, "pegtLimit=750.0") && pegtLimit == 750.0f, "valid pegtmax (exponent form) accepted");
  m = lines.size(); cmd("set maxrpm 152000");
  CHECK(hasLine(m, "maxRpmLimit=152000") && maxRpmLimit == 152000.0f, "valid maxrpm accepted");
  m = lines.size(); cmd("SET EGTMAX   780  ");
  CHECK(hasLine(m, "egtMaxLimit=780.0"), "case/space tolerant");
}

// A1: one E-stop = exactly one EV line (one UART write), in the three cases
static void sc_estop_single_ev() {
  boot();
  runMs(500);
  simTxChunks.clear(); simTxChunkLog = true;
  auto oneWrite = [](const std::string& l) { return std::count(simTxChunks.begin(), simTxChunks.end(), l + "\r\n") == 1; };
  size_t m = lines.size(); cmd("estop"); runMs(200);
  CHECK(since(m, "EV:").size() == 1 && hasLine(m, "EV:A04") && oneWrite("EV:A04"), "cool, starter off: EV:A04 only, one write");
  runMs(1600);
  simEgtC = 250; runMs(500);
  m = lines.size(); cmd("coolstop"); runMs(200);
  CHECK(since(m, "EV:").size() == 1 && hasLine(m, "EV:A03|EGT=250.0") && oneWrite("EV:A03|EGT=250.0"), "hot: EV:A03|EGT=250.0 only, one write");
  cmd("starter 1400"); runMs(1500);
  m = lines.size(); cmd("estop"); runMs(200);
  CHECK(since(m, "EV:").size() == 1 && hasLine(m, "EV:A03|START=1400") && oneWrite("EV:A03|START=1400"), "starter running: EV:A03|START=1400 only, one write");
  simTxChunkLog = false;
  int bare = 0; for (auto& l : lines) if (l.s == "EV:A03") bare++;
  CHECK(bare == 0, "no bare EV:A03 line (%d)", bare);
  // estop during ESC calibration (cold); the 2000 us phase is also forced here so the check does not depend on
  // updateEscCal() (cmd_esccal covers the calibration itself).
  cmd("starter off"); simEgtC = 25; runMs(3000);
  cmd("esccal start"); runMs(100);
  CHECK(escCalActive, "esccal start accepted");
  startUs = ESC_MAX_US; pumpUs = ESC_MAX_US; applyOutputs();
  CHECK(us(PIN_ESC_START) >= 1990 && us(PIN_ESC_PUMP) >= 1990, "forced calibration max (%ld/%ld)", us(PIN_ESC_PUMP), us(PIN_ESC_START));
  m = lines.size(); emergencyStop("CMD"); flushOut();
  CHECK(us(PIN_ESC_START) <= 1002 && us(PIN_ESC_PUMP) <= 1002 && !escCalActive, "estop in esccal: both ESC pads 1000 inside emergencyStop() (%ld/%ld)", us(PIN_ESC_PUMP), us(PIN_ESC_START));
  runMs(200);
  CHECK(since(m, "EV:").size() == 1 && hasLine(m, "EV:A04"), "esccal + cold: EV:A04 only");
  runMs(6000);
  CHECK(us(PIN_ESC_START) <= 1002 && !hasLine(m, "ESC CAL: dropped"), "calibration phase does not resume after estop");
}
