// =============================== Telemetry lines, SD logging, build id, WiFi time-out ===============================
// Included by harness.cpp after the other scenario files (uses their helpers).

// telemetry tail in several states
static void sc_telemetry_tail() {
  boot();
  std::regex tail(".* \\| VER=" + FW_VER_RE + " \\| PROTO=2 \\| TRIP=(NONE|E0[2-7]) \\| LINK=(OFF|IDLE|ARMED) \\| PURGE=[01] \\| LIVE=[01] \\| RQ=(100|[1-9]?[0-9]) \\| REDGE=[0-9]+ \\| LOOP=[0-9]+$");
  runMs(600);
  std::string w = lastWebData();
  CHECK(std::regex_match(w, tail) && webField(w, "LIVE") == "0", "idle: %s", w.c_str());
  cmd("starter 1200"); runMs(600); w = lastWebData();
  CHECK(std::regex_match(w, tail) && webField(w, "LIVE") == "1" && webField(w, "PURGE") == "0", "starter: LIVE=1");
  cmd("starter off"); runMs(1500); w = lastWebData();
  CHECK(webField(w, "LIVE") == "0", "starter ramped down: LIVE=0 (%s)", webField(w, "LIVE").c_str());
  settleEgt(300); startFuel(1300);
  for (int i = 0; i < 300 && tripCode == 0; i++) { simEgtC += 3.0; runMs(120); }
  runMs(600); w = lastWebData();
  CHECK(std::regex_match(w, tail) && webField(w, "TRIP") == "E02" && webField(w, "PURGE") == "1" && webField(w, "LIVE") == "1", "tripped: %s", w.substr(w.find(" | VER")).c_str());
  long maxLoop = 0;
  for (auto& l : lines) if (starts(l.s, "WEB_DATA|")) maxLoop = std::max(maxLoop, atol(webField(l.s, "LOOP").c_str()));
  CHECK(maxLoop <= 5, "LOOP= stays small in normal running (max %ld ms)", maxLoop);
}

// ---- strict line grammars (protocol v2). Every UART write is recorded (simTxChunks) to prove one line = one write. ----
static const std::regex WEB_RE(
    "WEB_DATA\\|EGT=(-?[0-9]+\\.[0-9]C|ERR\\([A-Z_/ ]+\\)) \\| dEGT=-?[0-9]+\\.[0-9] \\| PEGT=(-?[0-9]+\\.[0-9]|-)"
    " \\| RPM=[0-9]+ \\| FRPM=[0-9]+ \\| RRPM=[0-9]+ \\| SIG=(OK|STALE|LOST|NONE) \\| RNOISE=(CLEAN|WARN|NOISY|NO_SIGNAL|AMBIG|UNTRUSTED)"
    " \\| PUMP=[12][0-9]{3}us \\| START=[12][0-9]{3}us \\| IGN=[01] \\| V1=[01] \\| V2=[01] \\| SD=(OK|-|OFF) \\| ALEARN=0/0"
    " \\| PRAMP=[01] \\| SRAMP=[01] \\| OTA=(OFF|READY|BUSY|PENDING_[0-9]+S)"
    " \\| WIFI=(OFF|CONNECTING|[0-9]{1,3}\\.[0-9]{1,3}\\.[0-9]{1,3}\\.[0-9]{1,3}) \\| VER=" + FW_VER_RE + " \\| PROTO=2 \\| TRIP=(NONE|E0[2-7])"
    " \\| LINK=(OFF|IDLE|ARMED) \\| PURGE=[01] \\| LIVE=[01] \\| RQ=(100|[1-9]?[0-9]) \\| REDGE=[0-9]+ \\| LOOP=[0-9]+\r\n");
static const std::regex CONFIG_RE(
    "CONFIG_DATA\\|START_SET=[0-9]+ \\| PUMP_SET=[0-9]+ \\| START_STEP=[0-9]+ \\| PUMP_STEP=[0-9]+ \\| PEGT_MAX=[0-9]+\\.[0-9]"
    " \\| EGT_MAX=[0-9]+\\.[0-9] \\| MAX_RPM=[0-9]+ \\| WIFI_SSID=[ -{}~]* \\| OTA_URL=[ -{}~]* \\| PPR=[12] \\| RPM_FILTER=[0-9]+"
    " \\| RPM_EDGE=(RISING|FALLING) \\| LINK_TO=[0-9]+ \\| PROTO=2 \\| BUILD=[0-9a-f]{8}\r\n");
static const std::regex STATUS_RE(
    "EGT=(-?[0-9]+\\.[0-9]C|ERR\\([A-Z_/ ]+\\)) \\| dEGT=-?[0-9]+\\.[0-9] \\| RPM=[0-9]+ \\| FRPM=[0-9]+ \\| RRPM=[0-9]+"
    " \\| SIG=(OK|STALE|LOST|NONE) \\| RNOISE=[A-Z_]+ \\| PUMP=[12][0-9]{3}us \\| START=[12][0-9]{3}us \\| IGN=[01] \\| V1=[01] \\| V2=[01]"
    " \\| SD=(OK|-|OFF) \\| TRIP=(NONE|E0[2-7]) \\| LINK=(OFF|IDLE|ARMED) \\| PURGE=[01] \\| LIVE=[01]"
    " \\| WIFI=(OFF|CONNECTING|[0-9.]+) \\| BUILD=[0-9a-f]{8} \\| txmin=[0-9]+ \\| rxdrop=[0-9]+\r\n");
static const char* const CSV_HEADER = "ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event,sig,trip";
static const char* const CSV_SEPARATOR = "# ---- next log (all 1000 log names used) ----";

// UART writes since index `from` that contain `key`: n = how many, bad = first one that is not exactly one line matching re
static int chunksMatching(size_t from, const char* key, const std::regex& re, std::string& bad) {
  int n = 0;
  for (size_t i = from; i < simTxChunks.size(); i++) {
    const std::string& c = simTxChunks[i];
    if (c.find(key) == std::string::npos) continue;
    n++;
    if (bad.empty() && (!starts(c, key) || !std::regex_match(c, re))) bad = c;
  }
  return n;
}
// lines of a file on the simulated card (CR LF stripped)
static std::vector<std::string> fileLines(const std::string& path) {
  std::vector<std::string> r; const std::string& f = sdFiles[path]; size_t p = 0;
  while (p < f.size()) { size_t e = f.find('\n', p); if (e == std::string::npos) e = f.size(); std::string l = f.substr(p, e - p); if (!l.empty() && l.back() == '\r') l.pop_back(); r.push_back(l); p = e + 1; }
  return r;
}
static int fileRowsWith(const std::string& path, const std::string& needle) { int n = 0; for (auto& l : fileLines(path)) if (l.find(needle) != std::string::npos) n++; return n; }
static std::string logName(int i) { char b[16]; snprintf(b, sizeof(b), "/ECU%03d.CSV", i); return b; }
static int egtTripE02() { for (int i = 0; i < 300 && tripCode == 0; i++) { simEgtC += 3.0; runMs(120); } return tripCode; }

// A reboot that keeps NVS and the SD card: fn() runs in a forked child (fresh firmware state); the child's NVS and card
// contents are copied back into this process for the next "boot".
static void rebootKeep(const std::string& what, const std::function<void()>& fn) {
  int pfd[2];
  if (pipe(pfd) != 0) { CHECK(false, "pipe"); return; }
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    close(pfd[0]); failures = 0; fn(); fflush(stdout);
    auto put = [&](const std::map<std::string, std::string>& m) {
      uint64_t n = m.size(); bool ok = write(pfd[1], &n, 8) == 8;
      for (auto& kv : m) for (const std::string* x : {&kv.first, &kv.second}) {
        uint64_t l = x->size(); ok = ok && write(pfd[1], &l, 8) == 8 && (l == 0 || write(pfd[1], x->data(), l) == (ssize_t)l);
      }
      return ok;
    };
    bool ok = put(nvsStore) && put(sdFiles);
    close(pfd[1]);
    _exit(failures || !ok ? 1 : 0);
  }
  close(pfd[1]);
  auto rd = [&](void* b, size_t n) { size_t k = 0; while (k < n) { ssize_t r = read(pfd[0], (char*)b + k, n - k); if (r <= 0) return false; k += (size_t)r; } return true; };
  auto get = [&](std::map<std::string, std::string>& m) {
    uint64_t n; if (!rd(&n, 8)) return false;
    m.clear();
    for (uint64_t i = 0; i < n; i++) {
      std::string kv[2];
      for (auto& x : kv) { uint64_t l; if (!rd(&l, 8)) return false; x.resize(l); if (l && !rd(&x[0], l)) return false; }
      m[kv[0]] = kv[1];
    }
    return true;
  };
  bool ok = get(nvsStore) && get(sdFiles);
  close(pfd[0]);
  int stt = 0; waitpid(pid, &stt, 0);
  CHECK(ok && WIFEXITED(stt) && WEXITSTATUS(stt) == 0, "reboot: %s", what.c_str());
}

// ---- A2: every WEB_DATA line is one UART write of one whole line matching the grammar, in every state ----
static void sc_tel_single_write() {
  simTxChunkLog = true;
  boot(); runMs(600);
  std::string w = lastWebData();
  CHECK(webField(w, "EGT") == "25.0C" && webField(w, "SD") == "OK" && webField(w, "WIFI") == "OFF" && webField(w, "TRIP") == "NONE", "boot: %s", w.c_str());
  strcpy(otaUrl, SIM_OTA_URL);
  cmd("set wifi TestNet pw12345678"); runMs(600); w = lastWebData();
  CHECK(webField(w, "WIFI") == "CONNECTING", "connecting: WIFI=%s", webField(w, "WIFI").c_str());
  answer(304); WiFi.st = WL_CONNECTED; runMs(600); w = lastWebData();
  CHECK(webField(w, "WIFI") == "192.168.1.77", "connected: WIFI=%s", webField(w, "WIFI").c_str());
  otaPendingNow(); runMs(600); w = lastWebData();
  CHECK(webField(w, "OTA") == "PENDING_29S" || webField(w, "OTA") == "PENDING_30S", "OTA pending: OTA=%s", webField(w, "OTA").c_str());
  cmd("ota cancel");
  settleEgt(300); startFuel(1300); w = lastWebData();
  CHECK(webField(w, "LIVE") == "1" && webField(w, "PUMP") == "1300us" && webField(w, "V1") == "1" && webField(w, "IGN") == "1", "running: %s", w.c_str());
  CHECK(egtTripE02() == 2, "E02 latched");
  runMs(600); w = lastWebData();
  CHECK(webField(w, "TRIP") == "E02" && webField(w, "PURGE") == "1", "trip latched: TRIP=%s PURGE=%s", webField(w, "TRIP").c_str(), webField(w, "PURGE").c_str());
  simEgtC = NAN; runMs(1500); w = lastWebData();
  CHECK(webField(w, "EGT") == "ERR(OPEN)" && webField(w, "PEGT") == "-" && webField(w, "dEGT") == "0.0", "EGT invalid: %s", w.c_str());
  WiFi.st = WL_DISCONNECTED; cmd("set wifi off"); simEgtC = 25; runMs(130000);   // purge ends, nothing live
  cmd("set wifi FarAway pw12345678"); runMs(21000); w = lastWebData();
  CHECK(webField(w, "WIFI") == "OFF" && countSince(0, "WIFI: connect timeout") == 1, "WiFi time-out: WIFI=%s", webField(w, "WIFI").c_str());
  std::string bad;
  const int n = chunksMatching(0, "WEB_DATA|", WEB_RE, bad);
  CHECK(n > 300 && bad.empty(), "%d WEB_DATA writes, each exactly one line matching the grammar (first bad: '%s')", n, bad.c_str());
  int webLines = countSince(0, "WEB_DATA|");
  CHECK(webLines == n, "every WEB_DATA line came from its own single write (%d lines, %d writes)", webLines, n);
  size_t c0 = simTxChunks.size(); cmd("status"); bad.clear();
  CHECK(chunksMatching(c0, "EGT=", STATUS_RE, bad) == 1 && bad.empty(), "status: one write, grammar ('%s')", bad.c_str());
}

// ---- A4: CONFIG_DATA (one write, BUILD), EV:BOOT BUILD, MD5 read once at boot with the outputs safe; unknown build ----
static void sc_tel_config_build() {
  subCase("known build", [] {
    nvsPut<float>("pegtLimit", 740.0f); nvsStore["wifissid"] = "My|Net"; nvsStore["wifipass"] = "pw12345678";
    simTxChunkLog = true;
    boot();
    CHECK(simSketchMd5Calls == 1 && simSketchMd5Unsafe == 0, "MD5 read once during setup, every output safe at that moment (%d calls, %d unsafe)", simSketchMd5Calls, simSketchMd5Unsafe);
    std::regex bootRe("EV:BOOT\\|RST=[A-Z_]+\\|VER=" + FW_VER_RE + "\\|PROTO=2\\|BUILD=01234567");
    int boots = 0; for (auto& l : lines) if (std::regex_match(l.s, bootRe)) boots++;
    CHECK(boots == 1 && sdEventsContaining("|PROTO=2|BUILD=01234567") == 1, "EV:BOOT|..|PROTO=2|BUILD=01234567 printed once and logged");
    runMs(100);
    size_t c0 = simTxChunks.size(), m = lines.size(); cmd("getcfg");
    std::string bad;
    CHECK(chunksMatching(c0, "CONFIG_DATA|", CONFIG_RE, bad) == 1 && bad.empty(), "getcfg: one write, grammar ('%s')", bad.c_str());
    auto c = since(m, "CONFIG_DATA|");
    CHECK(c.size() == 1 && c[0].s.find(" | WIFI_SSID=My?Net | ") != std::string::npos && c[0].s.find(" | LINK_TO=3000 | PROTO=2 | BUILD=01234567") != std::string::npos,
          "'|' in the SSID printed as '?', BUILD last (%s)", c.empty() ? "" : c[0].s.c_str());
    m = lines.size(); cmd("showcfg");
    bool sc = false; for (auto& l : since(m)) if (l.s.find("BUILD=01234567") != std::string::npos) sc = true;
    CHECK(sc, "showcfg shows BUILD");
    strcpy(otaUrl, SIM_OTA_URL); answer(304); WiFi.st = WL_CONNECTED; runMs(100);
    CHECK(simHttpGets == 1 && simSketchMd5Calls == 2, "the OTA check asks the core for the MD5 again (cached there), BUILD unchanged");
  });
  subCase("unknown build (no MD5)", [] {
    simSketchMd5 = "";
    boot(); runMs(100);
    size_t m = lines.size(); cmd("getcfg");
    auto c = since(m, "CONFIG_DATA|");
    CHECK(countSince(0, "EV:BOOT|") == 1 && since(0, "EV:BOOT|")[0].s.find("|PROTO=2|BUILD=00000000") != std::string::npos &&
          c.size() == 1 && c[0].s.find(" | PROTO=2 | BUILD=00000000") != std::string::npos, "BUILD=00000000 (unknown) in EV:BOOT and CONFIG_DATA");
  });
}

// ---- A3: EVENT rows have priority; DATA rows only with >= 8 free slots; dropped rows counted; SD=- while dropping ----
static void sc_tel_sd_priority() {
  boot(); runMs(1000);
  CHECK(std::string(sdLogPath) == "/ECU000.CSV" && webField(lastWebData(), "SD") == "OK" && sdDroppedRows == 0, "logging to /ECU000.CSV, SD=OK");
  simSdTaskOff = true;                                   // the writer task gets no row out (card busy for a long time)
  runMs(20000);
  const unsigned freeNow = uxQueueSpacesAvailable(sdQueue);
  CHECK(freeNow == SD_DATA_MIN_FREE - 1, "DATA rows stop when fewer than 8 slots are free (free %u)", freeNow);
  const uint32_t dropData = sdDroppedRows;
  CHECK(dropData >= 15, "DATA rows dropped and counted (%u)", (unsigned)dropData);
  CHECK(webField(lastWebData(), "SD") == "-", "SD=- while rows are dropped");
  size_t m = lines.size();
  for (int i = 0; i < 10; i++) cmd("sdtest");
  const int marks = (int)freeNow - SD_PRIO_SLOTS;
  CHECK(countSince(m, "SD test mark logged.") == marks && countSince(m, "SD test: not logged (SD log off, not running or queue full).") == 10 - marks &&
        uxQueueSpacesAvailable(sdQueue) == SD_PRIO_SLOTS, "EVENT rows use the slots above the last %u (%d queued), then are dropped", (unsigned)SD_PRIO_SLOTS, marks);
  CHECK(sdDroppedRows >= dropData + 10 - marks, "dropped events counted (%u)", (unsigned)sdDroppedRows);
  cmd("estop"); runMs(100);
  CHECK(uxQueueSpacesAvailable(sdQueue) == SD_PRIO_SLOTS - 1 && sdEventsContaining("EV:A04|CAUSE=CMD") == 1, "the last slots take the E-STOP row");
  runMs(2000); cmd("ack");
  for (int i = 0; i < 5; i++) cmd("sdtest");
  CHECK(sdEventsContaining("EV:ACK|NONE") == 1 && uxQueueSpacesAvailable(sdQueue) == SD_PRIO_SLOTS - 2, "... and the ACK row, never other events");
  simSdTaskOff = false; runMs(3000);
  CHECK(fileRowsWith("/ECU000.CSV", "SD_TEST_MARK") == marks && fileRowsWith("/ECU000.CSV", "EV:A04|CAUSE=CMD") == 1 &&
        uxQueueSpacesAvailable(sdQueue) == SD_QUEUE_SIZE, "queued rows reach the card when the task runs again");
  const int data0 = fileRowsWith("/ECU000.CSV", ",DATA,");
  runMs(5000);
  CHECK(fileRowsWith("/ECU000.CSV", ",DATA,") >= data0 + 9 && webField(lastWebData(), "SD") == "OK", "DATA rows continue, SD=OK again");
  m = lines.size(); cmd("sdstatus");
  std::regex st("writeFails=0 \\| remounts=0 \\| dropped=" + std::to_string(sdDroppedRows) + " \\| queueFree=[0-9]+/32");
  bool ok = false; for (auto& l : since(m)) if (std::regex_match(l.s, st)) ok = true;
  CHECK(ok && hasLine(m, "state=OK | logging=ON | file=/ECU000.CSV | SD=OK"), "sdstatus prints state, file and the dropped count");
}

// ---- refusal rows: first per reason + keyword per second, then one count row; the E-STOP row is never pushed out ----
static void sc_tel_refuse_flood() {
  for (int n : {10, 40, 80})
    subCase("latched, starter on, " + std::to_string(n) + " x pump 1300 then estop in one paste", [n] {
      simTxUsPerByte = 1e6 / 11520.0;
      boot(); waitEgtOk(); runMs(300);
      cmd("starter 1300"); runMs(1500);
      tripCode = 4; runMs(100);                                             // latch set directly: only the refusal path matters here
      std::string b; for (int i = 0; i < n; i++) b += "pump 1300\n"; b += "estop\n";
      const size_t q0 = sdQueueLines.size(); size_t m = lines.size();
      for (char c : b) Serial.rx.push_back(c);
      runMs(3000);
      const int printed = countSince(m, "ERR:REFUSED|TRIP_LATCHED|pump");
      int first = 0, count = 0, estopRows = 0; std::string countRow;
      for (size_t i = q0; i < sdQueueLines.size(); i++) {
        const std::string& l = sdQueueLines[i];
        if (l.find("\"REFUSED TRIP_LATCHED pump\"") != std::string::npos) first++;
        if (l.find("\"REFUSED TRIP_LATCHED pump REPEAT=") != std::string::npos) { count++; countRow = l; }
        if (l.find("CAUSE=CMD") != std::string::npos) estopRows++;
      }
      const std::string rep = "REPEAT=" + std::to_string(printed - 1) + "\"";
      printf("      n=%d: refusals printed %d, SD rows: first %d, count %d (%s), estop %d\n", n, printed, first, count,
             countRow.empty() ? "-" : countRow.substr(countRow.find("REFUSED")).c_str(), estopRows);
      CHECK(printed >= 1 && first == 1, "one refusal row for the first second (%d printed)", printed);
      CHECK(printed < 2 || (count == 1 && countRow.find(rep) != std::string::npos), "one count row with the folded refusals (%s)", rep.c_str());
      CHECK(estopRows == 1 && fileRowsWith(sdLogPath, "CAUSE=CMD") == 1 && fileRowsWith(sdLogPath, "REFUSED TRIP_LATCHED pump") == 1 + (printed > 1),
            "the estop row reaches the card");
      CHECK(!fuelOn() && countSince(m, "EV:A0") == 1, "estop executed");
    });
  subCase("fuel-command refusals: first row per second, repeats counted, other keys their own row", [] {
    boot(); waitEgtOk(); runMs(300);
    cmd("valve1 on"); cmd("pump 1300"); cmd("ign on"); cmd("ign on"); cmd("ota check");
    runMs(1100); cmd("ign on"); runMs(1500);
    CHECK(sdEventsContaining("\"REFUSED NO_ROTATION ign on\"") == 2 && sdEventsContaining("\"REFUSED NO_ROTATION ign on REPEAT=1\"") == 1 &&
          sdEventsContaining("\"REFUSED ENGINE_LIVE ota check\"") == 1, "2 rows + 1 count row for ign on, 1 row for ota check");
  });
}

// ---- A3: write failures -> unmount -> re-mount every 10 s -> logging resumes (same / other card); SD=- meanwhile ----
static void sdPullAndBack(bool otherCard, bool corrupt) {
  boot(); runMs(1500);
  const std::string path = sdLogPath;
  if (corrupt) simSdWriteFail = true; else sdCardPresent = false;
  size_t m = lines.size(); const int b0 = simSdBeginCalls;
  runMs(1500);
  CHECK(countSince(m, "SD LOG: card write failed - logging paused, re-mount tried every 10 s.") == 1 && sdLogState == SDL_FAIL && !sdMounted && simSdEndCalls >= 1,
        "5 failed writes: one line, card unmounted");
  CHECK(webField(lastWebData(), "SD") == "-", "SD=- while failed");
  const uint32_t drop0 = sdDroppedRows;
  runMs(25000);
  const int tries = (simSdBeginCalls - b0) / (corrupt ? 1 : 2);   // a missing card: begin() at 4 MHz and at 1 MHz
  CHECK(tries == 2, "re-mount tried every 10 s (%d tries in 26.5 s)", tries);
  CHECK(countSince(m, "SD LOG: ") == 1, "no further SD LOG line while the card stays bad");
  CHECK(sdDroppedRows >= drop0 + 45 && webField(lastWebData(), "SD") == "-", "DATA rows counted as dropped while failed (%u)", (unsigned)(sdDroppedRows - drop0));
  if (otherCard) sdFiles.clear();
  if (corrupt) simSdWriteFail = false; else sdCardPresent = true;
  m = lines.size();
  runMs(11000);
  const std::string back = "SD LOG: card back - logging resumed in " + path + " (dropped rows: ";
  int backLines = 0; for (auto& l : since(m)) if (starts(l.s, back)) backLines++;
  CHECK(backLines == 1 && sdLogState == SDL_OK && webField(lastWebData(), "SD") == "OK", "resumed within 10 s, one line, SD=OK");
  auto fl = fileLines(path);
  CHECK(!fl.empty() && (!otherCard || fl[0] == CSV_HEADER), "%s: header first on the new card", otherCard ? "other card" : "same card");
  CHECK(fileRowsWith(path, "SD_LOG_FAIL|FAILS=") == 1 && fileRowsWith(path, "SD_LOG_RESUMED|DROPPED=") == 1, "SD_LOG_FAIL / SD_LOG_RESUMED rows on the card");
  const int d0 = fileRowsWith(path, ",DATA,"); runMs(3000);
  CHECK(fileRowsWith(path, ",DATA,") >= d0 + 5, "DATA rows written again");
  CHECK(simSdTaskPrints == 0, "the SD task never printed (%d writes)", simSdTaskPrints);
  m = lines.size(); cmd("sdstatus");
  // a card that mounts but refuses writes fails 5 more writes per re-mount try (two failed tries, the third succeeds)
  const std::string fails = corrupt ? "writeFails=15 | remounts=1 | dropped=" : "writeFails=5 | remounts=1 | dropped=";
  bool st = false; for (auto& l : since(m)) if (starts(l.s, fails)) st = true;
  CHECK(st, "sdstatus: '%s..'", fails.c_str());
}
static void sc_tel_sd_remount() {
  subCase("card pulled, same card back", [] { sdPullAndBack(false, false); });
  subCase("card pulled, another card", [] { sdPullAndBack(true, false); });
  subCase("card stops accepting writes, then recovers", [] { sdPullAndBack(false, true); });
  subCase("card refuses writes at boot, then recovers", [] {
    simSdWriteFail = true;
    boot(); runMs(1000);
    CHECK(hasLine(0, "SD LOG: cannot write /ECU000.CSV - re-mount tried every 10 s.") && sdLogState == SDL_FAIL &&
          webField(lastWebData(), "SD") == "-" && countSince(0, "SD LOG: card write failed") == 0, "boot: cannot write, SD=-");
    simSdWriteFail = false; runMs(13000);   // re-mount tried 10 s after the first loop pass; SD=- for 2 s after the last drop
    auto fl = fileLines("/ECU000.CSV");
    CHECK(countSince(0, "SD LOG: card back - logging resumed in /ECU000.CSV") == 1 && webField(lastWebData(), "SD") == "OK" &&
          !fl.empty() && fl[0] == CSV_HEADER && fileRowsWith("/ECU000.CSV", "BOOT SD_LOG_READY") == 1 && fileRowsWith("/ECU000.CSV", "EV:BOOT|") == 1,
          "re-mounted: header, the boot rows kept in the queue are written, SD=OK (%d lines: %s / %s)", (int)fl.size(), fl.empty() ? "" : fl[0].c_str(), fl.size() > 1 ? fl[1].c_str() : "");
  });
  subCase("no card at boot, 'set sdlog on' after inserting one", [] {
    sdCardPresent = false;
    boot(); runMs(1000);
    CHECK(hasLine(0, "SD LOG: card not available. ECU continues without SD logging.") && webField(lastWebData(), "SD") == "-" && !nvsStore.count("logidx"),
          "no card: SD=-, no log index written");
    size_t m = lines.size(); cmd("sdstatus");
    CHECK(hasLine(m, "state=NOT_STARTED | logging=ON | file=- | SD=-") &&
          hasLine(m, "Logger not running: insert a card, then send 'set sdlog on' (engine stopped)."), "sdstatus: not started, how to start it");
    sdCardPresent = true; m = lines.size(); cmd("set sdlog on"); runMs(1000);
    CHECK(hasLine(m, "SD log ON") && hasLine(m, "SD LOG: OK (Async Core 0) file=/ECU000.CSV") && webField(lastWebData(), "SD") == "OK", "logger started by 'set sdlog on'");
    cmd("set sdlog off"); runMs(600);
    CHECK(webField(lastWebData(), "SD") == "OFF" && fileRowsWith("/ECU000.CSV", "SD_LOG_OFF") == 1, "set sdlog off: SD=OFF, row written");
  });
}

// ---- re-mount: the logger continues only in this boot's own file; another card gets a new file with its header ----
static void sc_tel_sd_swap() {
  auto pullAndBack = [](const std::function<void()>& swap) {
    boot(); runMs(3000);
    CHECK(std::string(sdLogPath) == "/ECU000.CSV" && fileRowsWith("/ECU000.CSV", ",DATA,") >= 4, "logging to /ECU000.CSV");
    sdCardPresent = false; runMs(15000);
    CHECK(sdLogState == SDL_FAIL, "card pulled: failed");
    swap();
    sdCardPresent = true; runMs(12000);
    CHECK(sdLogState == SDL_OK && webField(lastWebData(), "SD") == "OK", "logging again, SD=OK");
  };
  auto headers = [](const std::string& p) { int n = 0; for (auto& l : fileLines(p)) if (l == CSV_HEADER) n++; return n; };
  subCase("another card with an old file of the same name", [&] {
    const std::string old = "ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event\r\n1,EVENT,,,0,0,0,1000,1000,0,0,0,\"OLD\"\r\n";
    pullAndBack([&] { sdFiles.clear(); sdFiles["/ECU000.CSV"] = old; });
    auto fl = fileLines("/ECU001.CSV");
    CHECK(sdFiles["/ECU000.CSV"] == old, "the old file is not touched");
    CHECK(std::string(sdLogPath) == "/ECU001.CSV" && !fl.empty() && fl[0] == CSV_HEADER && headers("/ECU001.CSV") == 1 &&
          fileRowsWith("/ECU001.CSV", "SD_LOG_RESUMED|DROPPED=") == 1 && fileRowsWith("/ECU001.CSV", ",DATA,") >= 10,
          "new file /ECU001.CSV with its header (%s)", sdLogPath);
    CHECK(countSince(0, "SD LOG: card back - logging resumed in /ECU001.CSV") == 1, "the resume line names the new file");
    CHECK(simSdTaskPrints == 0, "the SD task never printed");
  });
  subCase("the same card back", [&] {
    pullAndBack([] {});
    CHECK(std::string(sdLogPath) == "/ECU000.CSV" && headers("/ECU000.CSV") == 1 && !sdFiles.count("/ECU001.CSV") &&
          fileRowsWith("/ECU000.CSV", "SD_LOG_RESUMED|DROPPED=") == 1 && fileRowsWith("/ECU000.CSV", "BOOT SD_LOG_READY") == 1,
          "appends to its own file, no second header");
  });
  subCase("another card where every log name is used", [&] {
    static std::string pathAtProbe; static int probeNameShown = 0, probes = 0;
    pullAndBack([] {
      sdFiles.clear(); for (int i = 0; i < 1000; i++) sdFiles[logName(i)] = "old\r\n";
      pathAtProbe = sdLogPath;   // the name search must not show up in sdLogPath (sdstatus / resume line)
      simSdExistsHook = [](const char*) { probes++; if (pathAtProbe != sdLogPath) probeNameShown++; };
    });
    simSdExistsHook = nullptr;
    CHECK(probes > 5 && probeNameShown == 0, "sdLogPath unchanged during the name search (%d of %d probes saw another name)", probeNameShown, probes);
    auto fl = fileLines("/ECU999.CSV");
    CHECK(std::string(sdLogPath) == "/ECU999.CSV" && fl.size() > 4 && fl[0] == "old" && fl[1] == CSV_SEPARATOR && fl[2] == CSV_HEADER &&
          fileRowsWith("/ECU999.CSV", "SD_LOG_RESUMED|DROPPED=") == 1 && sdFiles["/ECU000.CSV"] == "old\r\n",
          "separator + header appended to /ECU999.CSV (%zu lines)", fl.size());
  });
}

// ---- log index in NVS (logidx): survives reboots, skips existing files, no 1000-file scan ----
static void sc_tel_logidx() {
  rebootKeep("first boot, empty card", [] {
    boot(); runMs(1000);
    CHECK(std::string(sdLogPath) == "/ECU000.CSV" && nvsGet<uint16_t>("logidx", 0) == 1 && fileLines("/ECU000.CSV").at(0) == CSV_HEADER, "/ECU000.CSV with header, logidx 1");
  });
  rebootKeep("second boot", [] {
    boot(); runMs(1000);
    CHECK(std::string(sdLogPath) == "/ECU001.CSV" && nvsGet<uint16_t>("logidx", 0) == 2 && simSdExistsCalls == 1, "/ECU001.CSV, logidx 2, one exists() call (%d)", simSdExistsCalls);
    CHECK(fileRowsWith("/ECU000.CSV", "BOOT SD_LOG_READY") == 1 && fileRowsWith("/ECU001.CSV", "BOOT SD_LOG_READY") == 1, "the first file is kept");
  });
  sdFiles.clear(); for (int i = 0; i < 150; i++) sdFiles[logName(i)] = "old\r\n";
  rebootKeep("card with ECU000..ECU149 from older firmware", [] {
    static int probeNameShown = 0;
    simSdExistsHook = [](const char*) { if (std::string(sdLogPath) != "/ECU000.CSV") probeNameShown++; };
    boot(); runMs(1000);
    simSdExistsHook = nullptr;
    CHECK(probeNameShown == 0, "sdLogPath keeps its value until the free name is known (%d probes saw another)", probeNameShown);
    CHECK(std::string(sdLogPath) == "/ECU150.CSV" && nvsGet<uint16_t>("logidx", 0) == 151 && simSdExistsCalls <= 20,
          "/ECU150.CSV after %d exists() calls (old scan: 151), logidx 151", simSdExistsCalls);
    CHECK(sdFiles["/ECU149.CSV"] == "old\r\n", "existing file untouched");
  });
  sdFiles.clear(); for (int i : {0, 1, 2, 3, 4, 9}) sdFiles[logName(i)] = "old\r\n";
  nvsStore["logidx"] = std::string("\x03\x00", 2);
  rebootKeep("files with a gap", [] {
    boot(); runMs(500);
    CHECK(std::string(sdLogPath) == "/ECU005.CSV" && nvsGet<uint16_t>("logidx", 0) == 6, "first free slot after the index: /ECU005.CSV");
  });
  sdFiles.clear(); for (int i : {998, 999, 0, 1, 2, 3}) sdFiles[logName(i)] = "old\r\n";
  nvsStore["logidx"] = std::string("\xe6\x03", 2);       // 998
  rebootKeep("index at the end of the range", [] {
    boot(); runMs(500);
    CHECK(std::string(sdLogPath) == "/ECU004.CSV" && nvsGet<uint16_t>("logidx", 0) == 5, "wraps to the first free low slot: /ECU004.CSV (%s)", sdLogPath);
  });
  sdFiles.clear(); for (int i = 0; i < 1000; i++) sdFiles[logName(i)] = "old\r\n";
  rebootKeep("every slot used", [] {
    boot(); runMs(500);
    auto fl = fileLines("/ECU999.CSV");
    CHECK(std::string(sdLogPath) == "/ECU999.CSV" && hasLine(0, "SD LOG: WARNING - all 1000 slots full! Appending to ECU999.CSV.") &&
          nvsGet<uint16_t>("logidx", 0) == 5 && starts(sdFiles["/ECU999.CSV"], "old\r\n") && fl.size() > 3 && fl[1] == CSV_SEPARATOR && fl[2] == CSV_HEADER,
          "slots full: separator + header appended to /ECU999.CSV, index unchanged");
  });
  nvsStore["logidx"] = std::string("\x10\x27", 2);       // 10000: out of range
  sdFiles.clear();
  rebootKeep("index out of range", [] {
    boot(); runMs(500);
    CHECK(std::string(sdLogPath) == "/ECU000.CSV" && nvsGet<uint16_t>("logidx", 0) == 1, "out-of-range index -> slot 0");
  });
}

// ---- the SD row of every E-stop / all-off names the cause and the outputs before the cut; EV row before the ERR row ----
static void sc_tel_estop_rows() {
  boot(); runMs(500);
  cmd("estop"); runMs(100);
  CHECK(sdEventsContaining("\"EV:A04|CAUSE=CMD|PUMP=1000|IGN=0|V1=0|V2=0\"") == 1, "estop cold: EV:A04 row with CAUSE=CMD");
  runMs(1600);
  settleEgt(300); startFuel(1300);
  CHECK(egtTripE02() == 2, "E02");
  int iEv = -1, iErr = -1;
  for (size_t i = 0; i < sdQueueLines.size(); i++) {
    if (iEv < 0 && sdQueueLines[i].find("|CAUSE=E02|PUMP=1300|IGN=1|V1=1|V2=0\"") != std::string::npos && sdQueueLines[i].find("\"EV:A03|EGT=") != std::string::npos) iEv = (int)i;
    if (iErr < 0 && sdQueueLines[i].find("\"ERR:E02|PEGT=") != std::string::npos) iErr = (int)i;
  }
  CHECK(iEv >= 0 && iErr > iEv, "trip: 'EV:A03|EGT=..|CAUSE=E02|PUMP=1300|IGN=1|V1=1|V2=0' row, then the ERR:E02 row (%d, %d)", iEv, iErr);
  cmd("starter off"); cmd("ack"); simEgtC = 25; runMs(1600);
  cmd("starter 1250"); runMs(1200);
  size_t m = lines.size();
  pinInput[PIN_BUTTON] = LOW; runMs(100);
  CHECK(countSince(m, "EV:") == 1 && hasLine(m, "EV:A03|START=1250") && sdEventsContaining("\"EV:A03|START=1250|CAUSE=BUTTON|PUMP=1000|IGN=0|V1=0|V2=0\"") == 1,
        "button: one EV line, row with CAUSE=BUTTON");
  runMs(3100);
  CHECK(hasLine(m, "EV:A05") && sdEventsContaining("\"ALL_OFF|CAUSE=BUTTON|PUMP=1000|START=1250|IGN=0|V1=0|V2=0\"") == 1, "button held 3 s: ALL_OFF row with the outputs before");
  pinInput[PIN_BUTTON] = HIGH; runMs(1700);
  cmd("alloff");
  CHECK(sdEventsContaining("\"ALL_OFF|CAUSE=CMD|PUMP=1000|START=1000|IGN=0|V1=0|V2=0\"") == 1, "alloff command: ALL_OFF row CAUSE=CMD");
  CHECK(sdEventsContaining("EV:A03_ESTOP") == 0 && sdEventsContaining("EV:A05_ALL_OFF") == 0, "old cause-less rows gone");
}

// ---- trips, refused fuel commands, boot reason and ack are SD EVENT rows ----
static void sc_tel_event_rows() {
  boot(); runMs(500);
  CHECK(sdEventsContaining("EV:BOOT|RST=") == 1, "boot reason row");
  simEgtC = NAN; runMs(1000);
  cmd("valve1 on"); cmd("pump 1300");
  CHECK(sdEventsContaining("\"REFUSED EGT_INVALID valve1 on\"") == 1, "EGT_INVALID refusal row");
  simEgtC = 25; runMs(1000);
  sendRaw("hb"); cmd("valve1 on"); runMs(3500);
  CHECK(tripCode == 4 && sdEventsContaining("\"ERR:E04|LINK_LOST|MS=") == 1, "trip row ERR:E04");
  cmd("valve2 on"); cmd("ign on");
  CHECK(sdEventsContaining("\"REFUSED TRIP_LATCHED valve2 on\"") == 1 && sdEventsContaining("\"REFUSED TRIP_LATCHED ign on\"") == 1, "TRIP_LATCHED refusal rows");
  cmd("starter off"); runMs(100); cmd("ack");
  CHECK(sdEventsContaining("\"EV:ACK|E04\"") == 1, "ack row");
  runMs(1600);                                           // estop hold of the E04 trip over
  size_t m = lines.size(); cmd("pump 1300");
  CHECK(hasLine(m, "ERR:E01") && sdEventsContaining("\"ERR:E01|PUMP_NO_VALVE\"") == 1, "pump with every valve closed: ERR:E01 + row");
  cmd("estop"); cmd("valve1 on");
  CHECK(sdEventsContaining("\"REFUSED ESTOP_HOLD valve1 on\"") == 1, "ESTOP_HOLD refusal row");
  // a long event text keeps the 15 columns (quoted, shortened)
  char row[256]; std::string longText(300, 'x'); longText[10] = '"';
  sdCsvRow(row, sizeof(row), true, longText.c_str());
  std::string r(row); int cols = 1; bool q = false;
  for (char c : r) { if (c == '"') q = !q; else if (c == ',' && !q) cols++; }
  CHECK(r.size() < 256 && cols == 15 && r.find("xxxxxxxxxx\"\"x") != std::string::npos &&
        std::regex_match(r, std::regex(".*,\"x{10}\"\"x+\",(OK|STALE|LOST|NONE),(NONE|E0[2-7])")),
        "long event text: shortened to %zu chars, quote doubled, %d columns, sig/trip kept", r.size(), cols);
}

// ---- A2: WIFI=CONNECTING ends after 20 s without association: one line, WIFI=OFF, driver retries stopped ----
static void sc_tel_wifi_timeout() {
  nvsPut<float>("pegtLimit", 740.0f); nvsStore["wifissid"] = "FarAway"; nvsStore["wifipass"] = "pw12345678";
  boot();
  auto c = since(0, "WIFI: Connecting to 'FarAway'...");
  CHECK(c.size() == 1, "connect at boot");
  const uint64_t t0 = c.empty() ? sim_us : c[0].t_us;
  runMs(19000);
  CHECK(webField(lastWebData(), "WIFI") == "CONNECTING" && countSince(0, "WIFI: connect timeout") == 0, "19 s: still CONNECTING");
  runMs(1500);
  auto t = since(0, "WIFI: connect timeout");
  const double dt = t.empty() ? -1 : ((double)t[0].t_us - (double)t0) / 1e6;
  CHECK(t.size() == 1 && dt >= 19.999 && dt <= 20.01, "one 'WIFI: connect timeout' %.4f s after the connect", dt);
  CHECK(WiFi.disconnectCalls == 1 && WiFi.lastDisconnectTimeout == 0 && !WiFi.lastDisconnectWifiOff, "driver retries stopped without waiting (disconnect(false, false, 0))");
  runMs(600);
  CHECK(webField(lastWebData(), "WIFI") == "OFF", "WIFI=OFF");
  runMs(60000);
  CHECK(countSince(0, "WIFI: connect timeout") == 1 && WiFi.disconnectCalls == 1 && webField(lastWebData(), "WIFI") == "OFF", "nothing more in 60 s");
  size_t m = lines.size(); cmd("wifi status");
  CHECK(hasLine(m, "WIFI: DISCONNECTED"), "wifi status: DISCONNECTED");
  strcpy(otaUrl, SIM_OTA_URL); answer(304);
  cmd("set wifi Other pw87654321"); runMs(10000);
  CHECK(webField(lastWebData(), "WIFI") == "CONNECTING", "new 'set wifi': CONNECTING again");
  m = lines.size(); WiFi.st = WL_CONNECTED; runMs(600);
  CHECK(hasLine(m, "WIFI: Connected! Local IP: 192.168.1.77") && webField(lastWebData(), "WIFI") == "192.168.1.77", "associated within 20 s: IP shown");
  runMs(30000);
  CHECK(countSince(0, "WIFI: connect timeout") == 1 && WiFi.disconnectCalls == 1, "no time-out once connected");
}

// ---- no String built in the periodic paths (WEB_DATA, SD rows, trips evaluation) ----
static void sc_tel_no_string() {
  boot(); runMs(1000);
  uint64_t s0 = simStringCtors; runMs(5000);
  CHECK(simStringCtors == s0, "idle: no String in 5 s (%llu)", (unsigned long long)(simStringCtors - s0));
  settleEgt(300); startFuel(1300); runMs(500);
  s0 = simStringCtors; runMs(5000);
  CHECK(simStringCtors == s0 && webField(lastWebData(), "LIVE") == "1", "running: no String in 5 s (%llu)", (unsigned long long)(simStringCtors - s0));
}

// ---- help / showcfg / status describe the real command set; long help never blocks the loop ----
static void sc_tel_help_cfg() {
  boot(); runMs(500);
  size_t m = lines.size(); cmd("help");
  std::string h; for (auto& l : since(m)) if (!starts(l.s, "WEB_DATA|")) h += l.s + "\n";
  for (const char* k : {"starter <1000..2000>|off", "pump <1000..2000>|off", "ign on|off", "valve1 on|off", "valve2 on|off", "estop", "coolstop",
                        "alloff | stop | off | shutdown", "every output off at once incl. starter, NO cooling purge (estop purges)", "ack", "status", "showcfg", "getcfg", "sdstatus", "sdtest", "wifi status", "rpmdetail",
                        "rpmreset", "set ppr 1|2", "set rpmedge rising|falling", "set rpmfilter <20..250>", "set pegtmax|egtmax <300..1200>",
                        "set maxrpm <5000..250000>", "set startset|pumpset <1000..2000>", "set startstep|pumpstep <1..100>",
                        "set linktimeout <0|1000..10000>", "set pumpramp on|off", "set starterramp on|off", "set sdlog on|off", "esccal start",
                        "esccal cancel", "savecfg", "loadcfg", "set wifi <ssid> <password>", "set wifi \"<ssid>\" <password>", "set wifi off",
                        "wifi scan", "ota check [force]", "ota confirm [force]", "ota cancel", "set ota url <url>", "hb ->", "Refused while the engine runs"})
    CHECK(h.find(k) != std::string::npos, "help mentions '%s'", k);
  CHECK((h.find("set ota on|off") != std::string::npos) == (ECU_ENABLE_ARDUINO_OTA != 0), "'set ota on|off' listed only in the ArduinoOTA build");
  m = lines.size(); cmd("showcfg");
  std::string s; for (auto& l : since(m)) if (!starts(l.s, "WEB_DATA|")) s += l.s + "\n";
  for (const char* k : {"pegtmax=740.0 C | egtmax=800.0 C | maxrpm=160000 | linktimeout=3000 ms", "startset=1200 us | pumpset=1200 us",
                        "rpmfilter=40 us (effective 40 us)", "rpmedge=RISING", "wifi ssid=- | ota url=-", "SD=OK | BUILD=01234567 | VER=" ECU_FW_VERSION " | NVS up to date"})
    CHECK(s.find(k) != std::string::npos, "showcfg shows '%s'", k);
  // UART model: a burst of 'help' fills the TX ring -> the next ones are refused or get one short line, never block
  simTxUsPerByte = 1e6 / 11520.0; simTxMaxBlockUs = 0;
  m = lines.size();
  for (int i = 0; i < 5; i++) sendRaw("help");
  runMs(1000);
  const int full = countSince(m, "===== ECU Manual V1 - commands"), busy = countSince(m, "help: serial output busy - send help again.");
  int dropped = 0;
  for (auto& l : since(m, "EV:RX_BUSY|DROPPED=")) dropped += atoi(l.s.c_str() + strlen("EV:RX_BUSY|DROPPED="));
  CHECK(full >= 1 && busy + dropped >= 1 && full + busy + dropped == 5 && simTxMaxBlockUs == 0,
        "5 x help: %d printed, %d busy, %d dropped, no TX wait", full, busy, dropped);
  CHECK(dropped == 0 || countSince(m, "ERR:REFUSED|BUSY|help") == 1, "dropped lines announced by one ERR:REFUSED|BUSY|help");
}

// ---- a config repaired at the NVS load (old URL typo, old rpmfilter default) is written back once; a clean one is not ----
static void sc_tel_cfg_repair() {
  subCase("old repository default URL + old rpmfilter default in NVS", [] {
    nvsPut<float>("pegtLimit", 740.0f); nvsPut<uint32_t>("rpmfilter", 450);
    nvsStore["otaurl"] = "https://raw.githubusercontent.com/someone/Adru_ECU/main/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin";
    boot(); runMs(1500);
    CHECK(nvsStore["otaurl"] == "" && nvsGet<uint32_t>("rpmfilter", 0) == 250 &&
          countSince(0, "NVS: Saved safety & setup config to ESP32 Flash NVS.") == 1, "repaired values written back once");
  });
  subCase("valid config", [] {
    nvsPut<float>("pegtLimit", 740.0f); int w0 = nvsWrites;
    boot(); runMs(1500);
    CHECK(countSince(0, "NVS: Saved") == 0, "not rewritten (%d NVS writes incl. logidx)", nvsWrites - w0);
  });
  // the earlier default OTA URL is cleared once per device; a URL the operator sets is kept across boots
  static const std::string oldUrl = "https://raw.githubusercontent.com/someone/Ardu_ECU/main/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin";
  subCase("new device: set ota url <earlier default>, two reboots: kept", [] {
    nvsStore.clear();
    rebootKeep("boot 1: set ota url", [] {
      boot(); runMs(100); cmd("set ota url " + oldUrl); runMs(1500);
      CHECK(nvsStore["otaurl"] == oldUrl, "saved to NVS");
    });
    for (int b = 2; b <= 3; b++) rebootKeep("boot " + std::to_string(b), [] {
      boot(); runMs(1500);
      CHECK(std::string(otaUrl) == oldUrl && nvsStore["otaurl"] == oldUrl && countSince(0, "CFG(") == 0, "kept, no notice ('%s')", otaUrl);
    });
  });
  subCase("NVS with the earlier default, no migration key: cleared on the first boot only", [] {
    nvsStore.clear(); nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = oldUrl;
    rebootKeep("boot 1", [] {
      boot(); runMs(1500);
      CHECK(otaUrl[0] == '\0' && nvsStore["otaurl"] == "" && countSince(0, "CFG(NVS): otaurl") == 1 && countSince(0, "NVS: Saved") == 1,
            "cleared with one notice, written back once");
      cmd("set ota url " + oldUrl); runMs(1500);
    });
    rebootKeep("boot 2: the URL set again is kept", [] {
      boot(); runMs(1500);
      CHECK(std::string(otaUrl) == oldUrl && countSince(0, "CFG(") == 0, "kept, no notice ('%s')", otaUrl);
    });
  });
}
