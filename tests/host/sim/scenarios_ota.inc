// =============================== HTTP(S) OTA check / confirm, ArduinoOTA build switch ===============================
// Included by harness.cpp after scenarios_cmd.inc (uses its helpers). The HTTP shim answers every GET with simHttpAnswer
// and records each request in simHttpReqs. Test host only (ecu.example); nothing leaves the process.
typedef std::vector<std::pair<std::string, std::string>> Hdrs;
static const char* const SIM_OTA_URL = "https://ecu.example/fw/ECU_ManualV1.bin";
static const std::string SIM_MD5_OWN = "0123456789abcdef0123456789abcdef";     // simSketchMd5 (running firmware)
static const std::string SIM_MD5_OWN_UC = "0123456789ABCDEF0123456789ABCDEF";
static const std::string SIM_MD5_OTHER = "fedcba9876543210fedcba9876543210";
static const Hdrs SIM_OTA_BIN = {{"Content-Type", "application/octet-stream"}, {"x-MD5", SIM_MD5_OTHER}};
static const char* const F5_LOGIN_302 =
    "HTTP OTA: server answered HTTP 302 (redirect, not followed) - login page in front of the URL? The firmware URL must be reachable without login.";

static void answer(int code, const Hdrs& h = {}, int size = -1, uint8_t first = 0xE9, bool md5Bad = false) {
  simHttpAnswer = SimHttpAnswer();
  simHttpAnswer.code = code; simHttpAnswer.headers = h; simHttpAnswer.size = size; simHttpAnswer.firstByte = first; simHttpAnswer.flashMd5Mismatch = md5Bad;
}
// booted, EGT valid, URL on the test host, WiFi connected; the automatic check got a 304
static void otaReady() {
  boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk(); runMs(100);
  answer(304); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
}
// one manual 'ota check' against the scripted answer; returns the output index before it
static size_t otaCheckAnswer(int code, const Hdrs& h = {}, int size = -1) { answer(code, h, size); size_t m = lines.size(); cmd("ota check"); return m; }
static std::vector<std::string> otaEvs(size_t from) { std::vector<std::string> r; for (auto& l : since(from, "EV:OTA")) r.push_back(l.s); return r; }
static bool oneEv(size_t from, const std::string& ev) { auto e = otaEvs(from); return e.size() == 1 && e[0] == ev; }
static std::string firstEv(size_t from) { auto e = otaEvs(from); return e.empty() ? std::string("<none>") : e[0]; }
// the WEB_DATA line printed since `from` (last one), "" if none
static std::string webSince(size_t from) { std::string w; for (auto& l : since(from, "WEB_DATA|")) w = l.s; return w; }
static void otaPendingNow() {
  size_t m = otaCheckAnswer(200, SIM_OTA_BIN, 1000000);
  CHECK(oneEv(m, "EV:OTA_NEW_VER") && otaUpdatePending, "check found new firmware (%s)", firstEv(m).c_str());
}

// ---- every server answer of the check: only a 200 firmware answer with another MD5 (or none) is new firmware ----
static void sc_ota_check_answers() {
  otaReady();
  CHECK(simHttpGets == 1 && hasLine(0, "HTTP OTA: automatic check after WiFi connect...") && hasLine(0, "HTTP OTA: checking " + std::string(SIM_OTA_URL)) &&
        hasLine(0, "HTTP OTA: server has the running firmware (HTTP 304) - no update.") && oneEv(0, "EV:OTA_NO_NEW_VER") && !otaUpdatePending,
        "automatic check once after WiFi connect: 304 -> EV:OTA_NO_NEW_VER");
  struct Case { const char* what; int code; Hdrs h; int size; const char* ev; bool pending; std::string line; };
  std::vector<Case> cases = {
    {"304", 304, {}, -1, "EV:OTA_NO_NEW_VER", false, "HTTP OTA: server has the running firmware (HTTP 304) - no update."},
    {"204", 204, {}, -1, "EV:OTA_NO_NEW_VER", false, ""},
    {"200 + equal x-MD5 (other letter case)", 200, {{"Content-Type", "application/octet-stream"}, {"x-MD5", SIM_MD5_OWN_UC}}, 1000000,
     "EV:OTA_NO_NEW_VER", false, "HTTP OTA: server firmware MD5 equals the running firmware - no update."},
    {"200 + equal x-MD5, header name in other case", 200, {{"X-Md5", SIM_MD5_OWN}}, 1000000, "EV:OTA_NO_NEW_VER", false, ""},
    {"200 + different x-MD5", 200, SIM_OTA_BIN, 1000000, "EV:OTA_NEW_VER", true,
     "HTTP OTA: NEW firmware on the server (1000000 bytes, MD5 " + SIM_MD5_OTHER + "). Send 'ota confirm' within 30 s (engine stopped, EGT valid and <= 100 C)."},
    {"200 without x-MD5", 200, {{"Content-Type", "application/octet-stream"}}, 1000000, "EV:OTA_NEW_VER|UNVERIFIED", true,
     "HTTP OTA: NEW firmware on the server (1000000 bytes) - UNVERIFIED: no x-MD5 from the server. Send 'ota confirm' within 30 s (engine stopped, EGT valid and <= 100 C)."},
    {"200 without x-MD5 and Content-Type", 200, {}, 900000, "EV:OTA_NEW_VER|UNVERIFIED", true, ""},
    {"301", 301, {{"Location", "https://ecu.example/fw/other.bin"}}, 0, "EV:OTA_ERR|REDIRECT", false, ""},
    {"302 to a login page", 302, {{"Location", "https://ecu.example/login?next=/fw/ECU_ManualV1.bin"}, {"Content-Type", "text/html"}}, 120,
     "EV:OTA_ERR|REDIRECT", false, F5_LOGIN_302},
    {"307", 307, {{"Location", "https://ecu.example/x"}}, 0, "EV:OTA_ERR|REDIRECT", false, ""},
    {"200 text/html (login page served directly)", 200, {{"Content-Type", "text/html; charset=utf-8"}}, 5120, "EV:OTA_ERR|NOT_FIRMWARE", false,
     "HTTP OTA: server answered a web page (text/html; charset=utf-8), not a firmware file - no update."},
    {"200 text/plain even with an x-MD5", 200, {{"content-type", "TEXT/plain"}, {"x-MD5", SIM_MD5_OTHER}}, 5120, "EV:OTA_ERR|NOT_FIRMWARE", false, ""},
    {"200 invalid x-MD5", 200, {{"x-MD5", "not-an-md5"}}, 1000000, "EV:OTA_ERR|BAD_MD5", false, "HTTP OTA: server sent an invalid x-MD5 header - no update."},
    {"200 without size", 200, SIM_OTA_BIN, -1, "EV:OTA_ERR|NO_SIZE", false, "HTTP OTA: server did not send the file size - no update."},
    {"200 bigger than the OTA slot", 200, SIM_OTA_BIN, 1310721, "EV:OTA_ERR|TOO_BIG", false, "HTTP OTA: file of 1310721 bytes does not fit the OTA slot - no update."},
    {"404", 404, {{"Content-Type", "text/html"}}, 9, "EV:OTA_ERR|HTTP_404", false, "HTTP OTA: server answered HTTP 404 - no update."},
    {"500", 500, {}, -1, "EV:OTA_ERR|HTTP_500", false, ""},
    {"-1 (no connection)", -1, {}, -1, "EV:OTA_ERR|NETWORK", false, "HTTP OTA: no answer from the server (-1 connection refused) - no update."},
    {"-11 (read time-out)", -11, {}, -1, "EV:OTA_ERR|NETWORK", false, "HTTP OTA: no answer from the server (-11 read Timeout) - no update."},
  };
  for (auto& c : cases) {
    subCase(c.what, [&c] {
      int g0 = simHttpGets; int sd0 = (int)sdQueueLines.size();
      size_t m = otaCheckAnswer(c.code, c.h, c.size);
      CHECK(simHttpGets == g0 + 1 && hasLine(m, "HTTP OTA: checking " + std::string(SIM_OTA_URL)), "%s: one GET", c.what);
      CHECK(oneEv(m, c.ev), "%s -> %s (got %s)", c.what, c.ev, firstEv(m).c_str());
      CHECK(otaUpdatePending == c.pending, "%s: pending=%d", c.what, (int)otaUpdatePending);
      if (!c.line.empty()) CHECK(hasLine(m, c.line), "%s: readable line '%s'", c.what, c.line.c_str());
      CHECK(!HTTPClient::simFollowedRedirect && simHttpReqs.back().follow == HTTPC_DISABLE_FOLLOW_REDIRECTS, "%s: redirects never followed", c.what);
      CHECK(simHttpUpdates == 0, "%s: a check never flashes", c.what);
      bool logged = false; for (size_t i = sd0; i < sdQueueLines.size(); i++) if (sdQueueLines[i].find(c.ev) != std::string::npos) logged = true;
      CHECK(logged, "%s: EV logged to SD", c.what);
      std::string w = webSince(m);
      if (c.pending) CHECK(webField(w, "OTA") == "PENDING_30S", "%s: telemetry OTA=PENDING_30S right away ('%s')", c.what, webField(w, "OTA").c_str());
      runMs(1100);
      size_t k = lines.size(); sendWebStatus(); flushOut();
      std::string ota = webField(webSince(k), "OTA");
      CHECK(ota == (c.pending ? "PENDING_29S" : "OFF"), "%s: telemetry 1.1 s later OTA=%s", c.what, ota.c_str());
    });
  }
  subCase("-1 with a TLS error text", [] {
    simTlsLastErr = -0x2700; simTlsLastErrText = "X509 - Certificate verification failed";
    size_t m = otaCheckAnswer(-1);
    CHECK(oneEv(m, "EV:OTA_ERR|NETWORK") &&
          hasLine(m, "HTTP OTA: no answer from the server (-1 connection refused, TLS: X509 - Certificate verification failed) - no update."),
          "TLS failure reason printed");
  });
  subCase("a newer answer replaces a pending one", [] {
    otaPendingNow();
    size_t m = otaCheckAnswer(304);
    CHECK(oneEv(m, "EV:OTA_NO_NEW_VER") && !otaUpdatePending, "304 after a NEW_VER clears the pending update");
  });
}

// ---- https: verified client (CA bundle, never setInsecure), time-outs, no redirects, client outlives HTTPClient; http warns ----
static void sc_ota_https_verified() {
  boot();
  CHECK(otaUrl[0] == '\0', "no default URL ('%s')", otaUrl);
  strcpy(otaUrl, SIM_OTA_URL); waitEgtOk(); runMs(100);
  answer(304); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
  CHECK(simHttpReqs.size() == 1, "one request (%zu)", simHttpReqs.size());
  auto checkTls = [](const SimHttpReq& r, const char* what, int readMs) {
    CHECK(r.url == SIM_OTA_URL && r.method == "GET" && r.clientKind == 1, "%s: GET through the TLS client (kind %d)", what, r.clientKind);
    CHECK(r.tlsBundle && r.tlsBundlePtr == ecuCaBundleStart && r.tlsBundleLen == (size_t)(ecuCaBundleEnd - ecuCaBundleStart) && r.tlsBundleLen == 8,
          "%s: CA bundle attached (IDF bundle symbols)", what);
    CHECK(!r.tlsInsecure, "%s: not insecure", what);
    CHECK(r.tlsHandshakeS == 8 && r.connectMs == 3000 && r.readMs == readMs, "%s: time-outs TLS %lu s, connect %d ms, read %d ms",
          what, r.tlsHandshakeS, r.connectMs, r.readMs);
    CHECK(r.follow == HTTPC_DISABLE_FOLLOW_REDIRECTS && r.http10, "%s: redirects off, HTTP/1.0", what);
    CHECK(simHdr(r.headers, "x-ESP32-sketch-md5") == SIM_MD5_OWN, "%s: x-ESP32-sketch-md5 = running MD5", what);
    CHECK(!r.wdtSubscribed, "%s: loop task unsubscribed from the TWDT during the call", what);
  };
  checkTls(simHttpReqs[0], "automatic check", 5000);
  CHECK(simHdr(simHttpReqs[0].headers, "Cache-Control") == "no-cache", "check asks for no cached copy");
  CHECK(simLoopWdtSubscribed, "loop task re-subscribed after the check");
  otaPendingNow();
  checkTls(simHttpReqs.back(), "manual check", 5000);
  answer(200, SIM_OTA_BIN, 1000000); cmd("ota confirm");
  CHECK(simHttpUpdates == 1 && simHttpUpdateFlashed == 1, "confirm flashed");
  checkTls(simHttpReqs.back(), "update download", 5000);
  CHECK(simHttpUpdateTimeoutMs == 5000 && !simHttpUpdateReboot, "HTTPUpdate read time-out 5000 ms, reboot done by the firmware");
  CHECK(simTlsInsecureCalls == 0 && simTlsBundleCalls == 3, "setInsecure never called, CA bundle set for each https request (%d)", simTlsBundleCalls);
  CHECK(simClientUseAfterFree == 0, "no request through a destroyed client");
  CHECK(simLoopWdtSubscribed, "loop task re-subscribed after the update");

  subCase("plain http:// works with a warning", [] {
    strcpy(otaUrl, "http://ecu.example/fw.bin"); int b0 = simTlsBundleCalls;
    size_t m = otaCheckAnswer(304);
    CHECK(hasLine(m, "HTTP OTA: WARNING - plain http:// URL, the server cannot be authenticated. Prefer https://") && oneEv(m, "EV:OTA_NO_NEW_VER"),
          "warning + check done");
    CHECK(simHttpReqs.back().clientKind == 0 && simTlsBundleCalls == b0 && simTlsInsecureCalls == 0, "plain TCP client used");
  });
  subCase("URLs that cannot be used", [] {
    int g0 = simHttpGets;
    for (const char* u : {"HTTPS://ecu.example/fw.bin", "ftp://ecu.example/fw.bin", "ecu.example/fw.bin"}) {
      strcpy(otaUrl, u);
      size_t m = lines.size(); cmd("ota check");
      CHECK(oneEv(m, "EV:OTA_ERR|BAD_URL") && hasLine(m, "HTTP OTA: OTA URL must start with https:// or http://"), "'%s' -> BAD_URL", u);
    }
    otaUrl[0] = '\0';
    size_t m = lines.size(); cmd("ota check");
    CHECK(oneEv(m, "EV:OTA_ERR|NO_URL"), "empty URL -> NO_URL");
    CHECK(simHttpGets == g0, "no request made");
  });
  subCase("WiFi not connected", [] {
    WiFi.st = WL_DISCONNECTED; int g0 = simHttpGets;
    size_t m = lines.size(); cmd("ota check");
    CHECK(hasLine(m, "HTTP OTA: WiFi not connected.") && oneEv(m, "EV:OTA_ERR|NO_WIFI") && simHttpGets == g0, "check -> NO_WIFI, no request");
  });
}

// ---- earlier repository default URLs (also with the name typo) from NVS / an imported file become "" with one notice ----
static void rebootKeep(const std::string& what, const std::function<void()>& fn);   // scenarios_telemetry.inc
static void sc_ota_url_typo() {
  const std::string tail = "_ECU/main/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin";
  const std::string typo = "https://raw.githubusercontent.com/someone/Adru" + tail, raw = "https://raw.githubusercontent.com/someone/Ardu" + tail;
  for (const std::string& u : {typo, raw}) subCase("NVS holds " + u, [&u] {
    nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = u; nvsStore["wifissid"] = "BootNet"; nvsStore["wifipass"] = "pw12345678";
    boot();
    CHECK(otaUrl[0] == '\0' && countSince(0, "CFG(NVS): otaurl old repository default -> empty (set ota url <your server>)") == 1,
          "emptied in RAM with one notice ('%s')", otaUrl);
    runMs(1500);
    CHECK(nvsStore["otaurl"] == "" && countSince(0, "NVS: Saved") == 1 && nvsGet<uint8_t>("otamig", 0) == 1, "written back once, migration key set");
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; runMs(100);
    CHECK(simHttpGets == 0 && hasLine(m, "HTTP OTA: no OTA URL set - automatic check skipped.") && countSince(m, "EV:OTA") == 0,
          "automatic check skipped with one informational line, no EV, no window");
    m = lines.size(); cmd("ota check");
    CHECK(oneEv(m, "EV:OTA_ERR|NO_URL") && simHttpGets == 0, "ota check -> NO_URL");
    m = lines.size(); cmd("ota confirm");
    CHECK(oneEv(m, "EV:OTA_ERR|NO_URL") && simHttpUpdates == 0, "ota confirm -> NO_URL");
  });
  for (const std::string& u : {typo, raw}) subCase("NVS holds " + u + " and the migration key: kept", [&u] {
    nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = u; nvsPut<uint8_t>("otamig", 1);
    boot(); runMs(1500);
    CHECK(std::string(otaUrl) == u && nvsStore["otaurl"] == u && countSince(0, "CFG(") == 0 && countSince(0, "NVS: Saved") == 0,
          "kept, no notice, not rewritten ('%s')", otaUrl);
  });
  subCase("NVS holds another file on that host, no migration key: kept, key set", [&raw] {
    const std::string u = "https://raw.githubusercontent.com/someone/Ardu_ECU/main/f.bin";
    nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = u;
    boot(); runMs(1500);
    CHECK(std::string(otaUrl) == u && nvsStore["otaurl"] == u && countSince(0, "CFG(") == 0 && nvsGet<uint8_t>("otamig", 0) == 1,
          "kept, no notice, migration key set ('%s')", otaUrl);
  });
  for (const std::string& u : {typo, raw}) subCase("loadcfg of an exported file with the old default " + u, [&u] {
    boot(); waitEgtOk(); strcpy(otaUrl, SIM_OTA_URL);
    sdFiles["/ECUCFG.TXT"] = "otaurl=" + u + "\n";
    size_t m = lines.size(); cmd("loadcfg");
    CHECK(otaUrl[0] == '\0' && hasLine(m, "CFG(SD): otaurl old repository default -> empty (set ota url <your server>)"), "emptied with a notice");
  });
  subCase("loadcfg of a file with another file on that host: kept", [] {
    const std::string u = "https://raw.githubusercontent.com/someone/Ardu_ECU/main/PROJECT_CURRENT/Firmware/ECU_ManualV1/test.bin";
    boot(); waitEgtOk(); strcpy(otaUrl, SIM_OTA_URL);
    sdFiles["/ECUCFG.TXT"] = "otaurl=" + u + "\n";
    size_t m = lines.size(); cmd("loadcfg");
    CHECK(std::string(otaUrl) == u && countSince(m, "CFG(") == 0, "kept as in the file ('%s')", otaUrl);
  });
  // the same firmware path on another host, or in another repository on that host: not the earlier default
  for (const std::string& u : {"https://ecu.example/someone/Ardu" + tail, "https://raw.githubusercontent.com/someone/Other" + tail}) {
    subCase("NVS without the migration key holds " + u + ": kept", [&u] {
      nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = u;
      boot(); runMs(1500);
      CHECK(std::string(otaUrl) == u && nvsStore["otaurl"] == u && countSince(0, "CFG(") == 0 && nvsGet<uint8_t>("otamig", 0) == 1,
            "kept, no notice, migration key set ('%s')", otaUrl);
    });
    subCase("loadcfg of a file with " + u + ": kept", [&u] {
      boot(); waitEgtOk(); strcpy(otaUrl, SIM_OTA_URL);
      sdFiles["/ECUCFG.TXT"] = "otaurl=" + u + "\n";
      size_t m = lines.size(); cmd("loadcfg");
      CHECK(std::string(otaUrl) == u && countSince(m, "CFG(") == 0, "kept as in the file ('%s')", otaUrl);
    });
  }
  subCase("set ota url <earlier default>, then loadcfg of a file without otaurl: the URL is kept", [&raw] {
    boot(); waitEgtOk(); runMs(100);
    cmd("set ota url " + raw);
    sdFiles["/ECUCFG.TXT"] = "pegtmax=740\n";
    size_t m = lines.size(); cmd("loadcfg");
    CHECK(std::string(otaUrl) == raw && countSince(m, "CFG(") == 0 && hasLine(m, "LOADCFG: applied 1 keys."), "kept, no notice ('%s')", otaUrl);
  });
  subCase("loadcfg of a file with another otaurl, then set ota url <earlier default>: the URL is kept", [&raw] {
    boot(); waitEgtOk(); runMs(100);
    sdFiles["/ECUCFG.TXT"] = "otaurl=https://ecu.example/fw.bin\n";
    cmd("loadcfg");
    const bool loaded = std::string(otaUrl) == "https://ecu.example/fw.bin";
    size_t m = lines.size(); cmd("set ota url " + raw);
    CHECK(loaded && std::string(otaUrl) == raw && countSince(m, "CFG(") == 0, "file URL loaded, then the operator's URL kept, no notice ('%s')", otaUrl);
  });
  subCase("NVS holds the earlier default, first boot powered off right after setup: gone at the next boot", [&raw] {
    nvsStore.clear(); nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = raw;
    rebootKeep("first boot: setup only", [] { boot(); });
    CHECK(nvsStore["otaurl"] == "" && nvsGet<uint8_t>("otamig", 0) == 1, "cleared URL and the migration key written during setup");
    rebootKeep("second boot", [] {
      boot(); runMs(1500);
      CHECK(otaUrl[0] == '\0' && nvsStore["otaurl"] == "" && countSince(0, "CFG(") == 0, "no URL, no notice ('%s')", otaUrl);
    });
  });
  for (int wifi = 0; wifi < 2; wifi++) subCase(std::string("empty URL, WiFi ") + (wifi ? "on" : "off") + ": ota check / ota confirm -> NO_URL", [wifi] {
    boot(); waitEgtOk(); runMs(100);
    if (wifi) { WiFi.st = WL_CONNECTED; runMs(100); }
    size_t m = lines.size(); cmd("ota check");
    CHECK(oneEv(m, "EV:OTA_ERR|NO_URL") && simHttpGets == 0, "ota check -> NO_URL (%s)", firstEv(m).c_str());
    m = lines.size(); cmd("ota confirm");
    CHECK(oneEv(m, "EV:OTA_ERR|NO_URL") && simHttpUpdates == 0, "ota confirm -> NO_URL (%s)", firstEv(m).c_str());
  });
  subCase("set ota url keeps what the operator typed", [&typo] {
    boot(); runMs(50);
    size_t m = lines.size(); cmd("set ota url " + typo);
    CHECK(std::string(otaUrl) == typo && countSince(m, "CFG(") == 0 && hasLine(m, "HTTP OTA: Host URL set to -> " + typo), "left as typed");
    m = lines.size(); cmd("set ota url https://ecu.example/Adru_ECU/fw.bin");
    CHECK(std::string(otaUrl) == "https://ecu.example/Adru_ECU/fw.bin" && countSince(m, "CFG(") == 0, "another host is left as typed");
  });
}

// ---- ota confirm: download + flash, every failure keeps the running firmware ----
static void sc_ota_update() {
  otaReady();
  subCase("success", [] {
    otaPendingNow();
    cmd("pump 1000"); cmd("starter off");
    bool safeAtGet = false;
    simHttpGetHook = [&safeAtGet] { safeAtGet = fuelPadsOff() && near(us(PIN_ESC_START), 1000) && !valve1Cmd && !ignCmd; };
    answer(200, SIM_OTA_BIN, 1000000);
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "HTTP OTA: User CONFIRMED! Starting update...") &&
          hasLine(m, "HTTP OTA: outputs safe - downloading and flashing " + std::string(SIM_OTA_URL)) &&
          hasLine(m, "HTTP OTA: SUCCESS - new firmware written and verified (MD5 " + SIM_MD5_OTHER + "). Rebooting..."), "readable lines, flashed MD5");
    CHECK(simHttpUpdates == 1 && simHttpUpdateFlashed == 1 && simRestarts == 1 && sdHas("OTA_UPDATED"), "flashed, logged, restarted");
    CHECK(safeAtGet, "outputs safe while downloading");
    CHECK(simLoopWdtSubscribed && !simPanicked, "no TWDT trip");
  });
  struct Case { const char* what; int code; Hdrs h; int size; uint8_t first; bool md5Bad; const char* ev; };
  std::vector<Case> cases = {
    {"302 to a login page", 302, {{"Location", "https://ecu.example/login"}}, 0, 0xE9, false, "EV:OTA_ERR|REDIRECT"},
    {"301 without Location", 301, {}, 0, 0xE9, false, "EV:OTA_ERR|HTTP_CODE"},
    {"200 web page (first byte '<')", 200, SIM_OTA_BIN, 5120, '<', false, "EV:OTA_ERR|NOT_FIRMWARE"},
    {"image does not match x-MD5", 200, SIM_OTA_BIN, 1000000, 0xE9, true, "EV:OTA_ERR|MD5_MISMATCH"},
    {"answer without x-MD5 after a verified check", 200, {{"Content-Type", "application/octet-stream"}}, 1000000, 0xE9, false, "EV:OTA_ERR|NO_MD5"},
    {"other x-MD5 than the checked file", 200, {{"x-MD5", "00112233445566778899aabbccddeeff"}}, 1000000, 0xE9, false, "EV:OTA_ERR|CHANGED"},
    {"invalid x-MD5 after a verified check", 200, {{"x-MD5", "abc"}}, 1000000, 0xE9, false, "EV:OTA_ERR|CHANGED"},
    {"no size", 200, SIM_OTA_BIN, -1, 0xE9, false, "EV:OTA_ERR|NO_SIZE"},
    {"too big", 200, SIM_OTA_BIN, 1310721, 0xE9, false, "EV:OTA_ERR|TOO_BIG"},
    {"404", 404, {}, 9, 0xE9, false, "EV:OTA_ERR|HTTP_404"},
    {"403", 403, {}, 9, 0xE9, false, "EV:OTA_ERR|HTTP_403"},
    {"500", 500, {}, 9, 0xE9, false, "EV:OTA_ERR|HTTP_CODE"},
    {"-1 (no connection)", -1, {}, -1, 0xE9, false, "EV:OTA_ERR|NETWORK"},
    {"304 (server has it now)", 304, {}, -1, 0xE9, false, "EV:OTA_NO_NEW_VER"},
  };
  for (auto& c : cases) {
    subCase(c.what, [&c] {
      otaPendingNow();
      answer(c.code, c.h, c.size, c.first, c.md5Bad);
      size_t m = lines.size(); cmd("ota confirm");
      CHECK(simHttpUpdates == 1 && simHttpUpdateFlashed == 0 && simRestarts == 0, "%s: nothing flashed, no restart", c.what);
      if (strstr(c.ev, "NO_MD5") || strstr(c.ev, "CHANGED"))
        CHECK(simUpdateBytesWritten == 0 && Update.aborts == 1, "%s: refused before anything is written", c.what);
      CHECK(oneEv(m, c.ev), "%s -> %s (got %s)", c.what, c.ev, firstEv(m).c_str());
      if (std::string(c.ev) != "EV:OTA_NO_NEW_VER") {
        bool unchanged = false; for (auto& l : since(m, "HTTP OTA: update FAILED (")) unchanged = l.s.find(") - running firmware unchanged.") != std::string::npos;
        CHECK(unchanged, "%s: 'update FAILED (...) - running firmware unchanged.'", c.what);
      }
      CHECK(!otaUpdatePending && !HTTPClient::simFollowedRedirect && simLoopWdtSubscribed, "%s: not pending, redirect not followed, WDT back", c.what);
      m = lines.size(); cmd("ota confirm");
      CHECK(hasLine(m, "HTTP OTA: No update pending to confirm.") && simHttpUpdates == 1, "%s: a second confirm does nothing", c.what);
    });
  }
}

// ---- UNVERIFIED pending (manual check, no x-MD5): the confirm answer's own x-MD5 is used; Updater errors -> tokens ----
static void sc_ota_update_unverified() {
  otaReady();
  auto pendingUnverified = [] {
    size_t m = otaCheckAnswer(200, {{"Content-Type", "application/octet-stream"}}, 1000000);
    CHECK(oneEv(m, "EV:OTA_NEW_VER|UNVERIFIED") && otaUpdatePending, "manual check: NEW_VER|UNVERIFIED + window (%s)", firstEv(m).c_str());
  };
  subCase("confirm answer without x-MD5: flashed, success line says so", [&] {
    pendingUnverified();
    answer(200, {{"Content-Type", "application/octet-stream"}}, 1000000);
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(simHttpUpdateFlashed == 1 && hasLine(m, "HTTP OTA: SUCCESS - new firmware written and verified (MD5 none, image checks only). Rebooting..."),
          "flashed, no MD5 printed");
  });
  subCase("confirm answer with x-MD5: enforced and printed", [&] {
    pendingUnverified();
    answer(200, SIM_OTA_BIN, 1000000);
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(simHttpUpdateFlashed == 1 && hasLine(m, "HTTP OTA: SUCCESS - new firmware written and verified (MD5 " + SIM_MD5_OTHER + "). Rebooting..."),
          "flashed, MD5 printed");
  });
  subCase("confirm answer with an invalid x-MD5", [&] {
    pendingUnverified();
    answer(200, {{"x-MD5", "abc"}}, 1000000);
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(simHttpUpdateFlashed == 0 && oneEv(m, "EV:OTA_ERR|BAD_MD5"), "BAD_MD5 (%s)", firstEv(m).c_str());
  });
  struct E { int err; const char* ev; };
  for (E e : {E{UPDATE_ERROR_STREAM, "EV:OTA_ERR|NETWORK"}, E{UPDATE_ERROR_ABORT, "EV:OTA_ERR|NETWORK"}, E{UPDATE_ERROR_WRITE, "EV:OTA_ERR|FLASH"},
              E{UPDATE_ERROR_ERASE, "EV:OTA_ERR|FLASH"}, E{UPDATE_ERROR_READ, "EV:OTA_ERR|FLASH"}, E{UPDATE_ERROR_ACTIVATE, "EV:OTA_ERR|FLASH"},
              E{UPDATE_ERROR_SPACE, "EV:OTA_ERR|TOO_BIG"}, E{UPDATE_ERROR_SIZE, "EV:OTA_ERR|TOO_BIG"}, E{UPDATE_ERROR_MAGIC_BYTE, "EV:OTA_ERR|NOT_FIRMWARE"}})
    subCase(std::string("Updater error ") + std::to_string(e.err), [e] {
      otaPendingNow();
      simUpdateForceErr = e.err; answer(200, SIM_OTA_BIN, 1000000);
      size_t m = lines.size(); cmd("ota confirm");
      CHECK(simHttpUpdateFlashed == 0 && oneEv(m, e.ev), "Updater error %d -> %s (got %s)", e.err, e.ev, firstEv(m).c_str());
    });
  subCase("server serves another image under the checked x-MD5", [] {
    otaPendingNow();
    answer(200, SIM_OTA_BIN, 1000000); simHttpAnswer.fileMd5 = "00112233445566778899aabbccddeeff";
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(simHttpUpdateFlashed == 0 && oneEv(m, "EV:OTA_ERR|MD5_MISMATCH"), "the checked MD5 is enforced by the Updater (%s)", firstEv(m).c_str());
  });
}

// ---- a download whose connection goes silent ends in bounded time (plain http and https) ----
static void sc_ota_stall() {
  struct V { const char* url; double maxS; };
  for (V v : {V{"http://ecu.example/fw/ECU_ManualV1.bin", 120.0}, V{SIM_OTA_URL, 35.0}})
    subCase(v.url, [v] {
      otaReady(); strcpy(otaUrl, v.url);
      otaPendingNow();
      simUpdateStall = true; answer(200, SIM_OTA_BIN, 1000000);
      const uint64_t t0 = sim_us; size_t m = lines.size(); cmd("ota confirm");
      const double s = (sim_us - t0) / 1e6;
      printf("      [%s] silent connection: confirm returned after %.1f s\n", v.url, s);
      CHECK(oneEv(m, "EV:OTA_ERR|NETWORK") && simHttpUpdateFlashed == 0, "stall reported as a network problem (%s)", firstEv(m).c_str());
      CHECK(s <= v.maxS, "the call ends within %.0f s (%.1f s)", v.maxS, s);
      CHECK(!simPanicked && simLoopWdtSubscribed, "no task-WDT reset, loop WDT back");
    });
}

// ---- engine live: no check, no confirm (also with force); EGT invalid / hot: confirm refused unless force ----
static void sc_ota_refusals() {
  otaReady();
  otaPendingNow();
  int g0 = simHttpGets;
  auto only = [&](const std::string& c, const std::string& reply) {
    size_t m = lines.size(); cmd(c);
    auto nl = nonTelemetry(m);
    CHECK(hasLine(m, reply) && nl.size() == 2, "'%s' -> %s (echo + reply only, %zu lines)", c.c_str(), reply.c_str(), nl.size());
  };
  cmd("starter 1300"); runMs(1500);
  only("ota check", "ERR:REFUSED|ENGINE_LIVE|ota check");
  only("ota confirm", "ERR:REFUSED|ENGINE_LIVE|ota confirm");
  only("ota confirm force", "ERR:REFUSED|ENGINE_LIVE|ota confirm");
  CHECK(near(us(PIN_ESC_START), 1300) && simHttpGets == g0 && simHttpUpdates == 0 && otaUpdatePending, "starter running: nothing happened, still pending");
  cmd("starter off"); runMs(1500); cmd("valve1 on");
  only("ota check", "ERR:REFUSED|ENGINE_LIVE|ota check");
  only("ota confirm force", "ERR:REFUSED|ENGINE_LIVE|ota confirm");
  CHECK(valve1Cmd && simHttpGets == g0 && simHttpUpdates == 0, "fuel on: nothing happened");
  cmd("valve1 off"); runMs(50);
  subCase("EGT invalid: refused, force flashes", [] {
    simEgtFault = MAX31855_FAULT_OPEN;
    for (int i = 0; i < 40 && egt.ok; i++) runMs(50);
    int g = simHttpGets; size_t m = lines.size(); cmd("ota check");
    CHECK(hasLine(m, "ERR:REFUSED|EGT_INVALID|ota check") && simHttpGets == g, "ota check refused");
    answer(200, SIM_OTA_BIN, 1000000); m = lines.size(); cmd("ota check force");
    CHECK(simHttpGets == g + 1 && oneEv(m, "EV:OTA_NEW_VER") && otaUpdatePending, "ota check force: checked");
    m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "ERR:REFUSED|EGT_INVALID|ota confirm") && simHttpUpdates == 0 && otaUpdatePending, "refused, still pending");
    answer(200, SIM_OTA_BIN, 1000000); m = lines.size(); cmd("ota confirm force");
    CHECK(hasLine(m, "HTTP OTA: User CONFIRMED! Starting update...") && simHttpUpdateFlashed == 1, "force: flashed");
  });
  subCase("EGT hot: refused, force flashes", [] {
    simEgtC = 150; runMs(1500);
    size_t m = lines.size(); cmd("ota check");
    CHECK(hasLine(m, "ERR:REFUSED|ENGINE_HOT|ota check"), "ota check refused while hot");
    m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "ERR:REFUSED|ENGINE_HOT|ota confirm") && simHttpUpdates == 0 && otaUpdatePending, "refused, still pending");
    answer(200, SIM_OTA_BIN, 1000000); m = lines.size(); cmd("set ota confirm force");
    CHECK(hasLine(m, "HTTP OTA: User CONFIRMED! Starting update...") && simHttpUpdateFlashed == 1, "force: flashed");
  });
  subCase("stopped, cold, valid EGT: confirm flashes", [] {
    answer(200, SIM_OTA_BIN, 1000000); cmd("ota confirm");
    CHECK(simHttpUpdateFlashed == 1 && simRestarts == 1, "flashed");
  });
}

// ---- automatic check: once per boot, only after a power-on / software reset, stopped and cold (EGT valid <= 100 C) ----
static const char* const AUTO_SKIP = "HTTP OTA: automatic check skipped (%s) - send ota check when cold.";
static std::string autoSkip(const char* why) { char b[128]; snprintf(b, sizeof(b), AUTO_SKIP, why); return b; }
static void sc_ota_auto_check() {
  subCase("engine live at WiFi connect: skipped for this boot", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
    cmd("starter 1300"); runMs(1500);
    answer(200, SIM_OTA_BIN, 1000000);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 0 && hasLine(m, autoSkip("engine live")), "no request while live");
    CHECK(near(us(PIN_ESC_START), 1300), "starter untouched");
    cmd("starter off"); runMs(3000);
    WiFi.st = WL_DISCONNECTED; runMs(50); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 0, "no automatic check later in this boot (stopped, WiFi reconnected)");
    m = lines.size(); cmd("ota check");
    CHECK(simHttpGets == 1 && oneEv(m, "EV:OTA_NEW_VER"), "manual check works once stopped");
  });
  subCase("fuel live at WiFi connect: skipped", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
    cmd("valve1 on");
    WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 0 && valve1Cmd, "no request, valve untouched");
  });
  subCase("EGT above 100 C at WiFi connect: skipped, one line, no event", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk(); simEgtC = 150; runMs(1500);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 0 && hasLine(m, autoSkip("EGT > 100 C")) && countSince(m, "HTTP OTA:") == 1 && countSince(m, "EV:OTA") == 0,
          "skipped with one line");
    simEgtC = 25; runMs(2000); WiFi.st = WL_DISCONNECTED; runMs(50); WiFi.st = WL_CONNECTED; runMs(50);
    CHECK(simHttpGets == 0, "not deferred: no check after cooling down / reconnecting");
  });
  subCase("EGT invalid at WiFi connect: skipped", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); simEgtFault = MAX31855_FAULT_OPEN; runMs(1500);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 0 && hasLine(m, autoSkip("EGT invalid")), "skipped");
  });
  for (esp_reset_reason_t rr : {ESP_RST_PANIC, ESP_RST_TASK_WDT, ESP_RST_INT_WDT, ESP_RST_BROWNOUT, ESP_RST_EXT, ESP_RST_UNKNOWN})
    subCase("reset reason " + std::to_string((int)rr) + ": skipped", [rr] {
      simResetReason = rr;
      boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
      size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
      CHECK(simHttpGets == 0 && hasLine(m, autoSkip("abnormal reset")), "skipped after reset reason %d", (int)rr);
    });
  subCase("software reset (after an update): checked", [] {
    simResetReason = ESP_RST_SW;
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk(); answer(304);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 1 && oneEv(m, "EV:OTA_NO_NEW_VER"), "checked");
  });
  subCase("hot reboot: no network call, STOP works at once", [] {
    simResetReason = ESP_RST_PANIC; simEgtC = 450;
    boot(); strcpy(otaUrl, SIM_OTA_URL); runMs(600);
    answer(200, SIM_OTA_BIN, 1000000);
    simHttpGetHook = [] { sim_advance_us(15000000); };
    WiFi.st = WL_CONNECTED; wifiConnecting = true;
    const uint64_t t0 = sim_us; size_t m = lines.size(); sendRaw("coolstop"); runMs(20);
    CHECK(simHttpGets == 0 && (sim_us - t0) < 100000, "no request, loop not blocked");
    CHECK(hasLine(m, autoSkip("EGT > 100 C")) || hasLine(m, autoSkip("engine live")) || hasLine(m, autoSkip("abnormal reset")), "skip line");
    CHECK(hasLine(m, "-> [RX Received]: coolstop") && purgeActive, "coolstop executed within 20 ms (purge running)");
    simHttpGetHook = nullptr;
  });
  subCase("automatic check: 200 without x-MD5 is not offered", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
    answer(200, {{"Content-Type", "application/octet-stream"}}, 1000000);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 1 && oneEv(m, "EV:OTA_ERR|NO_MD5") && !otaUpdatePending && countSince(m, "EV:OTA_NEW_VER") == 0, "NO_MD5, no window (%s)", firstEv(m).c_str());
    m = lines.size(); cmd("ota check");
    CHECK(oneEv(m, "EV:OTA_NEW_VER|UNVERIFIED") && otaUpdatePending, "manual check still shows it as UNVERIFIED with a window");
  });
  subCase("automatic check: 200 with another x-MD5 is offered", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
    answer(200, SIM_OTA_BIN, 1000000);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(oneEv(m, "EV:OTA_NEW_VER") && otaUpdatePending, "NEW_VER + window");
  });
  subCase("stopped at WiFi connect: one check per boot", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
    answer(304);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 1 && hasLine(m, "HTTP OTA: automatic check after WiFi connect...") && oneEv(m, "EV:OTA_NO_NEW_VER"), "checked once");
    WiFi.st = WL_DISCONNECTED; runMs(50); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(2000);
    CHECK(simHttpGets == 1, "reconnect: no second automatic check");
  });
  subCase("WiFi never connects: nothing", [] {
    boot(); waitEgtOk(); runMs(5000);
    CHECK(simHttpGets == 0 && countSince(0, "EV:OTA") == 0, "no request, no OTA event");
  });
}

// ---- WiFi: connected line on every association, driver retries off after the connect time-out ----
static void sc_wifi_connect() {
  subCase("association after the time-out: reported, no retries in between", [] {
    boot(); waitEgtOk(); strcpy(otaUrl, SIM_OTA_URL);
    size_t m = lines.size(); cmd("set wifi testnet secretpw");
    CHECK(!WiFi.autoReconnectCalls.empty() && WiFi.autoReconnectCalls.back() && WiFi.autoReconnect, "connect: driver retries on");
    runMs(20500);
    CHECK(hasLine(m, "WIFI: connect timeout") && !wifiConnecting && !WiFi.autoReconnect, "time-out: retries off before the disconnect");
    m = lines.size(); cmd("starter 1300"); runMs(1500);
    WiFi.st = WL_CONNECTED; runMs(50);
    CHECK(hasLine(m, "WIFI: Connected! Local IP: 192.168.1.77") && simHttpGets == 0 && hasLine(m, autoSkip("engine live")),
          "late association: connected line, no check while live");
    cmd("starter off"); runMs(3000);
    m = lines.size(); WiFi.st = WL_DISCONNECTED; runMs(50); WiFi.st = WL_CONNECTED; runMs(50);
    CHECK(countSince(m, "WIFI: Connected! Local IP: 192.168.1.77") == 1, "every new association reported");
    m = lines.size(); cmd("set wifi testnet secretpw");
    CHECK(WiFi.autoReconnect, "a new 'set wifi' turns the retries on again");
  });
}

// ---- WiFi scan: SSID bytes that would break the line grammar are sent as %XX; the whole list is one write ----
static void sc_wifi_scan() {
  auto scan = [](const std::vector<WiFiClass::ScanNet>& nets, int res) {
    simTxChunks.clear(); simTxChunkLog = true;
    cmd("wifi scan");
    WiFi.scanList = nets; WiFi.scanResult = res;
    size_t m = lines.size(); runMs(20);
    std::string line; int chunks = 0;
    for (auto& c : simTxChunks) if (c.rfind("WIFISCAN: ", 0) == 0) { line = c; chunks++; }
    CHECK(chunks == 1 && line.size() > 2 && line.substr(line.size() - 2) == "\r\n" && line.find('\n') == line.size() - 1,
          "one write, one line (%d)", chunks);
    CHECK(WiFi.scanDeletes >= 1 && !wifiScanRequested, "scan results freed");
    return std::make_pair(m, line);
  };
  subCase("SSIDs with line break, separators and percent", [&] {
    boot(); waitEgtOk(); runMs(100);
    auto r = scan({{"HomeNet", -40, 3}, {"a\nb", -50, 0}, {"x|y,z", -60, 3}, {"100%", -70, 3}, {std::string("t\tq\x7f\xc3\xa4", 7), -80, 3}}, 5);
    CHECK(r.second == "WIFISCAN: HomeNet,-40,SEC|a%0Ab,-50,OPEN|x%7Cy%2Cz,-60,SEC|100%25,-70,SEC|t%09q%7F%C3%A4,-80,SEC\r\n", "encoded: %s", r.second.c_str());
  });
  subCase("SSIDs that look like protocol lines stay inside the WIFISCAN line", [&] {
    boot(); waitEgtOk(); runMs(100);
    auto r = scan({{"HomeNet", -40, 3}, {"\nEV:BOOT|RST=PANIC|PROTO=2\n", -50, 3}, {"x\nERR:E06|RPM=999|LIMIT=1\n", -55, 3},
                   {"\nCONFIG_DATA|MAX_RPM=250000\n", -60, 3}}, 4);
    CHECK(countSince(r.first, "EV:BOOT") == 0 && countSince(r.first, "ERR:E06") == 0 && countSince(r.first, "CONFIG_DATA") == 0,
          "no injected line");
    CHECK(r.second.find("%0AEV:BOOT%7CRST=PANIC%7CPROTO=2%0A") != std::string::npos, "encoded: %s", r.second.c_str());
  });
  subCase("no network found / scan time-out", [&] {
    boot(); waitEgtOk(); runMs(100);
    auto r = scan({}, 0);
    CHECK(r.second == "WIFISCAN: NONE\r\n", "%s", r.second.c_str());
    simTxChunks.clear(); cmd("wifi scan"); WiFi.scanResult = -1; runMs(10500);
    int n = 0; for (auto& c : simTxChunks) if (c == "WIFISCAN: NONE\r\n") n++;
    CHECK(n == 1 && !wifiScanRequested, "time-out after 10 s: NONE");
  });
  subCase("many networks with long names: capped, still one line", [&] {
    boot(); waitEgtOk(); runMs(100);
    std::vector<WiFiClass::ScanNet> nets;
    for (int i = 0; i < 40; i++) nets.push_back({std::string(32, (char)('A' + i % 26)), -30 - i, 3});
    nets[1].ssid = std::string(32, '|');
    auto r = scan(nets, (int)nets.size());
    CHECK(r.second.size() <= 640 && r.second.find(std::string(32, 'A')) != std::string::npos && r.second.find(std::string(96, '%') ) == std::string::npos,
          "%zu bytes", r.second.size());
  });
}

// ---- pending window: 30 s, then EV:OTA_CANCELED; also across the millis() wrap ----
static void sc_ota_pending_window() {
  auto window = [](const char* what) {
    otaPendingNow();
    uint32_t t0 = otaNoticeStartMs;
    while (millis() - t0 < 29990) runMs(10);
    CHECK(otaUpdatePending && webField(lastWebData(), "OTA") == "PENDING_1S", "%s: still pending at 29.99 s (%s)", what, webField(lastWebData(), "OTA").c_str());
    size_t m = lines.size();
    while (otaUpdatePending && millis() - t0 < 31000) runMs(1);
    uint32_t dt = millis() - t0;
    CHECK(!otaUpdatePending && dt >= 30000 && dt <= 30001, "%s: canceled after %u ms", what, dt);
    CHECK(hasLine(m, "HTTP OTA: 30s Timeout reached! Firmware update canceled.") && oneEv(m, "EV:OTA_CANCELED") &&
          webField(webSince(m), "OTA") == "OFF", "%s: readable line, EV:OTA_CANCELED, telemetry OTA=OFF", what);
    m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "HTTP OTA: No update pending to confirm.") && simHttpUpdates == 0, "%s: confirm after the window does nothing", what);
  };
  subCase("normal", [&] { otaReady(); window("normal"); });
  subCase("across the millis() wrap", [&] {
    bootNearWrap(10000); strcpy(otaUrl, SIM_OTA_URL);
    answer(304); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    window("wrap");
    CHECK(millis() < 100000, "millis() wrapped during the window (%u)", millis());
  });
  subCase("URL change cancels a pending update", [] {
    otaReady(); otaPendingNow();
    size_t m = lines.size(); cmd("set ota url https://ecu.example/fw/other.bin");
    CHECK(hasLine(m, "HTTP OTA: pending update canceled (URL changed).") && oneEv(m, "EV:OTA_CANCELED") && !otaUpdatePending, "canceled");
    m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "HTTP OTA: No update pending to confirm.") && simHttpUpdates == 0, "nothing flashed from the unchecked URL");
  });
  subCase("loadcfg that changes the URL cancels a pending update", [] {
    otaReady(); otaPendingNow();
    sdFiles["/ECUCFG.TXT"] = "otaurl=https://ecu.example/other/firmware.bin\n";
    size_t m = lines.size(); sendRaw("loadcfg"); sendRaw("ota confirm"); runMs(5);   // same loop pass
    CHECK(!otaUpdatePending && hasLine(m, "HTTP OTA: pending update canceled (URL changed).") && countSince(m, "EV:OTA_CANCELED") == 1,
          "canceled once (pending=%d)", (int)otaUpdatePending);
    CHECK(hasLine(m, "HTTP OTA: No update pending to confirm.") && simHttpUpdates == 0, "nothing flashed from a URL that was never checked");
  });
  subCase("loadcfg alone that changes the URL: window closed at once, OTA=OFF, a later confirm flashes nothing", [] {
    otaReady(); otaPendingNow();
    sdFiles["/ECUCFG.TXT"] = "otaurl=https://ecu.example/other/firmware.bin\n";
    size_t m = lines.size(); cmd("loadcfg");
    CHECK(!otaUpdatePending && countSince(m, "EV:OTA_CANCELED") == 1 && webField(webSince(m), "OTA") == "OFF",
          "no window right after loadcfg, one EV:OTA_CANCELED, OTA=%s", webField(webSince(m), "OTA").c_str());
    answer(200, SIM_OTA_BIN, 1000000);
    m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "HTTP OTA: No update pending to confirm.") && simHttpUpdates == 0 && simHttpUpdateFlashed == 0, "nothing flashed");
  });
  subCase("set ota url with the same URL keeps the window", [] {
    otaReady(); otaPendingNow();
    size_t m = lines.size(); cmd(std::string("set ota url ") + SIM_OTA_URL);
    CHECK(otaUpdatePending && countSince(m, "EV:OTA_CANCELED") == 0, "still pending");
  });
  subCase("ota cancel", [] {
    otaReady(); otaPendingNow();
    size_t m = lines.size(); cmd("ota cancel");
    CHECK(hasLine(m, "HTTP OTA: CANCELED by user.") && oneEv(m, "EV:OTA_CANCELED") && !otaUpdatePending, "canceled by the operator");
  });
}

// ---- blocking network calls: no TWDT trip however long they take; lines sent meanwhile are stale ----
static void sc_ota_block_wdt() {
  simResetReason = ESP_RST_SW;   // reset other than power-on: with the EGT invalid the engine may be hot
  otaReady();
  simHttpGetHook = [] { sendRaw("set pumpstep 41"); sendRaw("estop"); sim_advance_us(12000000); };
  size_t m = otaCheckAnswer(200, SIM_OTA_BIN, 1000000);
  runMs(5);
  CHECK(!simPanicked && simLoopWdtSubscribed, "12 s check: no task-WDT panic, loop WDT back on");
  CHECK(oneEv(m, "EV:OTA_NEW_VER") && otaUpdatePending, "check result kept");
  CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 41") && pumpStepUs == 10 && hasLine(m, "-> [RX Received]: estop"), "stale line dropped, estop runs");
  // the estop ran with a 12 s old EGT frame (invalid, SW reset) -> fail-closed purge; ends 5 s after the cold EGT is valid
  CHECK(hasLine(m, "EV:A03|EGT=ERR"), "estop with a stale EGT -> purge");
  runMs(6000);
  CHECK(!purgeActive && hasLine(m, "EV:A06|COOL_DONE|EGT=25.0") && otaUpdatePending, "purge done, update still pending");
  runMs(1500);                               // starter ramp-down
  simHttpGetHook = [] { sendRaw("set pumpstep 42"); sendRaw("alloff"); sim_advance_us(20000000); };
  answer(-11);
  m = lines.size(); cmd("ota confirm"); runMs(5);
  CHECK(!simPanicked && simLoopWdtSubscribed, "20 s download: no task-WDT panic");
  CHECK(oneEv(m, "EV:OTA_ERR|NETWORK") && hasLine(m, "HTTP OTA: update FAILED (-11: HTTP error: read Timeout) - running firmware unchanged."),
        "failed download reported");
  CHECK(hasLine(m, "-> [RX STALE DROPPED]: set pumpstep 42") && pumpStepUs == 10 && hasLine(m, "-> [RX Received]: alloff"), "after the failed update: stale dropped, alloff runs");
  simHttpGetHook = nullptr;
  m = lines.size(); cmd("set pumpstep 43");
  CHECK(pumpStepUs == 43, "fresh line accepted");
}

#if ECU_ENABLE_ARDUINO_OTA
// ---- bench build: ArduinoOTA started only by 'set ota on' while nothing runs; handle() only while not live ----
static void sc_ota_arduino_ota() {
  otaReady();
  CHECK(ArduinoOTA.beginCalls == 0 && ArduinoOTA.handleCalls == 0 && webField(lastWebData(), "OTA") == "OFF", "not started at boot / WiFi connect");
  cmd("starter 1300"); runMs(1500);
  size_t m = lines.size(); cmd("set ota on");
  CHECK(hasLine(m, "ERR:REFUSED|ENGINE_LIVE|set ota on") && !otaWantOn, "refused while live");
  cmd("starter off"); runMs(1500);
  m = lines.size(); cmd("set ota on");
  CHECK(hasLine(m, "OTA: Enabled (password protected, uploads accepted only while nothing runs).") && otaWantOn, "enabled");
  CHECK(ArduinoOTA.password == ECU_OTA_PASSWORD && ArduinoOTA.hostname == "ECU-JetEngine", "password + hostname set");
  otaTaskStep();
  CHECK(ArduinoOTA.beginCalls == 1 && ArduinoOTA.listening && otaEnabled, "listener started by the Core-0 task");
  CHECK(ArduinoOTA.handleCalls == 1, "handle() polled while nothing runs");
  runMs(600);
  CHECK(webField(lastWebData(), "OTA") == "READY", "telemetry OTA=READY");
  cmd("starter 1300"); runMs(100);
  int h0 = ArduinoOTA.handleCalls; otaTaskStep();
  CHECK(!otaHandleAllowed && ArduinoOTA.handleCalls == h0, "handle() not polled while live");
  cmd("starter off"); runMs(1500); otaTaskStep();
  CHECK(ArduinoOTA.handleCalls == h0 + 1, "polled again when stopped");
  // an upload (callbacks run in the task): flags only, loop() prints and keeps outputs off
  ArduinoOTA.startCb(); ArduinoOTA.progressCb(0, 0); ArduinoOTA.progressCb(500, 1000);
  CHECK(otaBusy && otaProgressPct == 50, "progress 50 %% (total 0 ignored)");
  m = lines.size(); runMs(20);
  CHECK(hasLine(m, "OTA: network upload started - all outputs off.") && hasLine(m, "OTA Progress: 50%"), "loop prints start + progress");
  struct R { const char* c; const char* reply; };
  for (R r : {R{"starter 1300", "ERR:REFUSED|OTA_BUSY|starter"}, R{"pump 1200", "ERR:REFUSED|OTA_BUSY|pump"}, R{"valve1 on", "ERR:REFUSED|OTA_BUSY|valve1 on"},
              R{"valve2 on", "ERR:REFUSED|OTA_BUSY|valve2 on"}, R{"ign on", "ERR:REFUSED|OTA_BUSY|ign on"}, R{"esccal start", "ERR:REFUSED|OTA_BUSY|esccal start"}}) {
    m = lines.size(); cmd(r.c); runMs(20);
    CHECK(hasLine(m, r.reply), "'%s' during an upload -> %s", r.c, r.reply);
  }
  CHECK(near(us(PIN_ESC_START), 1000) && near(us(PIN_ESC_PUMP), 1000) && !valve1Cmd && !valve2Cmd && !ignCmd, "all outputs stay off while an upload runs");
  m = lines.size(); cmd("starter off"); cmd("estop");
  CHECK(hasLine(m, "STARTER OFF") && countSince(m, "ERR:REFUSED") == 0, "STOP commands still accepted");
  m = lines.size(); cmd("set ota off");
  CHECK(hasLine(m, "OTA: upload in progress - listener stops after it."), "off during an upload");
  ArduinoOTA.progressCb(1000, 1000); ArduinoOTA.endCb();
  m = lines.size(); runMs(20);
  CHECK(hasLine(m, "OTA: upload complete, rebooting...") && !otaBusy, "end printed by loop()");
  otaTaskStep();
  CHECK(ArduinoOTA.endCalls == 1 && !otaEnabled, "listener stopped");
  ArduinoOTA.errorCb(OTA_AUTH_ERROR);
  m = lines.size(); runMs(20);
  CHECK(hasLine(m, "OTA Error[0]"), "error printed by loop()");
}
#else
// ---- default build: no ArduinoOTA listener and no mDNS; 'set ota on|off' refused ----
static void sc_ota_no_arduino_ota() {
  otaReady();
  for (const char* c : {"set ota on", "set ota off", "SET OTA ON"}) {
    size_t m = lines.size(); cmd(c);
    auto nl = nonTelemetry(m);
    CHECK(hasLine(m, "ERR:REFUSED|DISABLED|set ota") && nl.size() == 2, "'%s' -> ERR:REFUSED|DISABLED|set ota (%zu lines)", c, nl.size());
  }
  runMs(2000);
  CHECK(ArduinoOTA.beginCalls == 0 && ArduinoOTA.handleCalls == 0 && ArduinoOTA.hostname.empty(), "ArduinoOTA never touched");
  CHECK(webField(lastWebData(), "OTA") == "OFF", "telemetry OTA=OFF");
}
#endif
