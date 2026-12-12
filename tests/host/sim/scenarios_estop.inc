// E-STOP decision table, purge-speed raise, link loss while latched, alloff warning (uses subCase from scenarios_cmd.inc)
// E-STOP decision table. thermal reason = EGT valid > 80 C, or EGT invalid and the engine may be hot (fuel / igniter
// energised since boot, a valid EGT >= 80 C seen since boot, or a reset other than power-on).
//   thermal -> purge (a running starter below the purge speed is raised to it); no thermal + starter off -> EV:A04;
//   no thermal + starter running + operator (estop / button) -> starter left running, no purge timer;
//   no thermal + starter running + automatic cause -> purge timer bounds the starter (COOL_DONE / COOL_TIMEOUT).
static void sc_estop_table() {
  loopStepUs = 1000;
  subCase("TC unplugged at power-on, nothing energised: button press starts nothing", [] {
    simEgtC = NAN; boot(); runMs(500);
    size_t m = lines.size(); long maxPad = 0;
    pinInput[PIN_BUTTON] = LOW; runMs(60); pinInput[PIN_BUTTON] = HIGH;
    for (int i = 0; i < 30; i++) { runMs(100); maxPad = std::max(maxPad, padOut(PIN_ESC_START)); }
    CHECK(hasLine(m, "EV:A04") && countSince(m, "EV:A0") == 1 && !purgeActive && startTargetUs == 1000 && maxPad <= ESC_SAFE_US + 2,
          "EV:A04, the starter never moves (pad max %ld us)", maxPad);
    CHECK(sdEventsContaining("EV:A04|CAUSE=BUTTON") == 1 && webField(lastWebData(), "PURGE") == "0", "SD row EV:A04|CAUSE=BUTTON, PURGE=0");
    CHECK(hasLine(m, "-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot). Hold 3 s = ALL OFF incl. starter, NO purge."),
          "the press line says what a 3 s hold does");
  });
  // ESC calibration drives the ESCs with the valves closed: not "fuel or igniter energised since boot"
  for (int during = 0; during < 2; during++)
    subCase(during ? "TC unplugged at power-on, estop during esccal: EV:A04, starter stays at the safe value"
                   : "TC unplugged at power-on, esccal ran, then estop: EV:A04, starter stays at the safe value", [during] {
      simEgtC = NAN; boot(); runMs(500);
      cmd("esccal start"); runMs(during ? 2000 : 6000);
      size_t m = lines.size(); cmd("estop");
      long maxPad = 0;
      for (int i = 0; i < 300; i++) { runMs(100); maxPad = std::max(maxPad, padOut(PIN_ESC_START)); }
      CHECK(hasLine(m, "EV:A04") && countSince(m, "EV:A0") == 1 && !escCalActive && !purgeActive && startTargetUs == ESC_SAFE_US &&
            maxPad <= ESC_SAFE_US + 2 && !outputsEverOn, "EV:A04, calibration over, starter never above %d us (pad max %ld)", ESC_SAFE_US, maxPad);
    });
  subCase("starter 1600, cold valid EGT: button press leaves the starter running, PURGE=0", [] {
    boot(); waitEgtOk(); runMs(500);
    cmd("starter 1600"); runMs(1000);
    size_t m = lines.size();
    pinInput[PIN_BUTTON] = LOW; runMs(100); pinInput[PIN_BUTTON] = HIGH; runMs(10000);
    CHECK(hasLine(m, "EV:A03|START=1600") && countSince(m, "EV:A0") == 1 && startTargetUs == 1600 && !purgeActive &&
          near(padOut(PIN_ESC_START), 1600) && webField(lastWebData(), "PURGE") == "0", "EV:A03|START=1600, starter kept, PURGE=0 (purge %d)", (int)purgeActive);
  });
  for (int unplugged = 0; unplugged < 2; unplugged++)
    subCase(unplugged ? "starter 1600, TC unplugged at power-on: operator estop leaves the starter running"
                      : "starter 1600, cold valid EGT: operator estop leaves the starter running", [unplugged] {
      if (unplugged) simEgtC = NAN;
      boot(); waitEgtOk(); runMs(500);
      cmd("starter 1600"); runMs(2000);
      size_t m = lines.size(); cmd("estop");
      CHECK(hasLine(m, "EV:A03|START=1600") && countSince(m, "EV:A0") == 1 && fuelPadsOff(), "EV:A03|START=1600, fuel/igniter off");
      runMs(30000);
      CHECK(near(padOut(PIN_ESC_START), 1600) && startTargetUs == 1600 && !purgeActive && countSince(m, "EV:A06") == 0 &&
            webField(lastWebData(), "PURGE") == "0", "30 s later: starter still 1600 us, PURGE=0 (pad %ld)", padOut(PIN_ESC_START));
      size_t m2 = lines.size(); cmd("ign on");
      CHECK(hasLine(m2, "IGN ON") && ignCmd, "ign on accepted afterwards");
      cmd("ign off");
      if (!unplugged) {
        m2 = lines.size(); cmd("valve1 on"); cmd("pump 1200");
        CHECK(hasLine(m2, "VALVE1 ON") && pumpTargetUs == 1200 && countSince(m2, "ERR:REFUSED") == 0, "valve1 + pump accepted afterwards");
        cmd("pump off");
      }
      cmd("starter off");
    });
  subCase("starter 1500 alone, cold valid EGT, link lost: E04 arms the purge timer", [] {
    boot(); waitEgtOk(); runMs(500);
    cmd("starter 1500"); cmd("hb"); runMs(100);
    size_t m = lines.size();
    runMs(3500);
    CHECK(tripCode == 4 && hasLine(m, "EV:A03|START=1500") && countSince(m, "EV:A0") == 1 && purgeActive && startTargetUs == 1500,
          "E04: EV:A03|START=1500, starter kept, purge timer on");
    CHECK(sdEventsContaining("EV:A03|START=1500|CAUSE=E04") == 1, "SD row with CAUSE=E04");
    runMs(1000);
    CHECK(webField(lastWebData(), "PURGE") == "1", "PURGE=1");
    runMs(6000);
    auto a6 = since(m, "EV:A06");
    CHECK(a6.size() == 1 && starts(a6[0].s, "EV:A06|COOL_DONE") && !purgeActive && startTargetUs == 1000,
          "COOL_DONE switches the starter off (%s)", a6.empty() ? "-" : a6[0].s.c_str());
  });
  subCase("thermocouple fails with the engine running: E03, purge", [] {
    boot(); waitEgtOk(); settleEgt(400); startFuel(1300);
    size_t m = lines.size();
    simEgtFault = MAX31855_FAULT_OPEN; runMs(2500);
    CHECK(tripCode == 3 && hasLine(m, "EV:A03|EGT=ERR") && countSince(m, "EV:A0") == 1 && purgeActive && startTargetUs == 1300 && fuelPadsOff(),
          "E03 -> EV:A03|EGT=ERR, purge at 1300 us");
  });
  subCase("TC unplugged after a task-WDT reset: estop purges", [] {
    simResetReason = ESP_RST_TASK_WDT; simEgtC = NAN;
    boot(); runMs(500);
    size_t m = lines.size(); cmd("estop");
    CHECK(hasLine(m, "EV:A03|EGT=ERR") && purgeActive && startTargetUs == 1300, "EV:A03|EGT=ERR, purge at 1300 us");
  });
  subCase("igniter energised earlier, TC unplugged later: estop purges", [] {
    boot(); waitEgtOk(); runMs(200);
    cmd("ign on"); runMs(100); cmd("ign off");
    simEgtC = NAN; runMs(1000);
    size_t m = lines.size(); cmd("estop");
    CHECK(hasLine(m, "EV:A03|EGT=ERR") && purgeActive && startTargetUs == 1300, "EV:A03|EGT=ERR, purge at 1300 us");
  });
  subCase("valid EGT 300 C, starter off: estop purges", [] {
    boot(); waitEgtOk(); settleEgt(300);
    size_t m = lines.size(); cmd("estop");
    CHECK(hasLine(m, "EV:A03|EGT=300.0") && purgeActive && startTargetUs == 1300, "EV:A03|EGT=300.0, purge at 1300 us");
  });
}

// thermal reason with the starter running below the purge speed: raised to the purge speed; at or above it: kept
static void sc_estop_raise() {
  loopStepUs = 1000;
  subCase("hot, starter 1010, estop: raised to 1300", [] {
    boot(); waitEgtOk(); settleEgt(400);
    cmd("starter 1010"); runMs(1000);
    size_t m = lines.size(); cmd("estop"); runMs(1500);
    CHECK(hasLine(m, "EV:A03|START=1300") && countSince(m, "EV:A0") == 1 && purgeActive && startTargetUs == 1300 &&
          near(padOut(PIN_ESC_START), 1300), "EV:A03|START=1300, purge, starter pad %ld us", padOut(PIN_ESC_START));
    CHECK(webField(lastWebData(), "PURGE") == "1" && sdEventsContaining("EV:A03|START=1300|CAUSE=CMD") == 1, "PURGE=1, SD row");
  });
  subCase("hot, starter 1600, estop: kept at 1600", [] {
    boot(); waitEgtOk(); settleEgt(400);
    cmd("starter 1600"); runMs(1000);
    size_t m = lines.size(); cmd("estop"); runMs(1500);
    CHECK(hasLine(m, "EV:A03|START=1600") && purgeActive && startTargetUs == 1600 && near(padOut(PIN_ESC_START), 1600), "EV:A03|START=1600, purge");
  });
  subCase("hot, starter 1010, E02 trip: raised to 1300", [] {
    boot(); waitEgtOk(); cmd("set egtmax 300"); settleEgt(250);
    startFuel(1300, 1010);
    size_t m = lines.size();
    for (int i = 0; i < 100 && tripCode == 0; i++) { simEgtC += 2.0; runMs(120); }
    CHECK(tripCode == 2 && hasLine(m, "EV:A03|START=1300") && countSince(m, "EV:A0") == 1 && purgeActive && startTargetUs == 1300,
          "E02: EV:A03|START=1300, purge (trip %u)", (unsigned)tripCode);
    CHECK(sdEventsContaining("EV:A03|START=1300|CAUSE=E02") == 1, "SD row with CAUSE=E02");
  });
}

// link loss while another trip is latched: one EV:TRIP2|E04 and the purge timer bounds a running starter
static void sc_trip2_e04_purge() {
  loopStepUs = 1000;
  boot(); waitEgtOk(); cmd("set egtmax 300"); settleEgt(250);
  startFuel(1300);
  for (int i = 0; i < 100 && tripCode == 0; i++) { simEgtC += 2.0; runMs(120); }
  CHECK(tripCode == 2 && purgeActive, "E02 latched, purge running");
  cmd("starter 1500");
  CHECK(!purgeActive && startTargetUs == 1500, "operator starter 1500 takes over (no purge timer)");
  settleEgt(25);
  cmd("hb"); runMs(100);
  CHECK(linkArmed, "link armed");
  size_t m = lines.size();
  runMs(3500);
  CHECK(countSince(m, "EV:TRIP2|E04") == 1 && tripCode == 2 && purgeActive && startTargetUs == 1500,
        "one EV:TRIP2|E04, TRIP stays E02, purge timer armed, starter kept");
  CHECK(countSince(m, "EV:A0") == 0 && countSince(m, "ERR:") == 0, "no estop line, no ERR line");
  runMs(6000);
  auto a6 = since(m, "EV:A06");
  CHECK(a6.size() == 1 && starts(a6[0].s, "EV:A06|COOL_DONE") && !purgeActive && startTargetUs == 1000, "COOL_DONE switches the starter off");
  // again in the same latch episode: no second TRIP2 line, the timer is armed again; a starter command takes over
  cmd("starter 1500"); cmd("hb"); runMs(100);
  m = lines.size(); runMs(3500);
  CHECK(countSince(m, "EV:TRIP2") == 0 && purgeActive, "second loss: no TRIP2 line, purge timer armed again");
  cmd("starter 1200");
  CHECK(!purgeActive && startTargetUs == 1200, "starter command takes over");
  runMs(10000);
  CHECK(startTargetUs == 1200 && countSince(m, "EV:A06") == 0, "operator keeps the starter");
  // any other code while latched (direct trip call): one TRIP2 line, no purge timer, the starter is kept
  for (uint8_t code : {3, 5, 6, 7}) {
    m = lines.size();
    tripEngine(code, "TEST"); runMs(5);
    CHECK(countSince(m, "EV:TRIP2|E0" + std::to_string(code)) == 1 && !purgeActive && startTargetUs == 1200 && tripCode == 2,
          "TRIP2 E0%u: no purge timer, starter kept (purge %d, starter %d)", (unsigned)code, (int)purgeActive, startTargetUs);
  }
}

// alloff (and the 3 s button hold) never purges: a hot or possibly hot engine gets one warning line
static void sc_alloff_warning() {
  loopStepUs = 1000;
  const std::string w300 = "-> WARNING: engine may be hot (EGT=300.0) and nothing is cooling it - send estop to start the cooling purge.";
  boot(); waitEgtOk(); runMs(200);
  cmd("starter 1300"); runMs(500);
  size_t m = lines.size(); cmd("alloff");
  CHECK(hasLine(m, "EV:A05") && countSince(m, "-> WARNING") == 0 && startTargetUs == 1000, "cold engine: EV:A05, no warning");
  runMs(1600);
  settleEgt(300);
  m = lines.size(); cmd("alloff");
  CHECK(hasLine(m, "EV:A05") && hasLine(m, w300) && countSince(m, "-> WARNING") == 1 && !purgeActive && startTargetUs == 1000,
        "hot engine: EV:A05 + one warning line, no purge");
  runMs(1600);
  m = lines.size(); pinInput[PIN_BUTTON] = LOW; runMs(3300); pinInput[PIN_BUTTON] = HIGH; runMs(200);
  CHECK(countSince(m, "EV:A05") == 1 && countSince(m, w300) == 1 && !purgeActive && startTargetUs == 1000, "3 s button hold while hot: EV:A05 + warning");
  runMs(1600);
  simEgtC = NAN; runMs(1000);
  m = lines.size(); cmd("alloff");
  CHECK(hasLine(m, "-> WARNING: engine may be hot (EGT=ERR) and nothing is cooling it - send estop to start the cooling purge."),
        "EGT invalid after a hot sample: warning with EGT=ERR");
}
