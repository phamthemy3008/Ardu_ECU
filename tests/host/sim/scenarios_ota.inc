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
  CHECK(strstr(otaUrl, "/Ardu_ECU/main/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin") != nullptr && strstr(otaUrl, "Adru") == nullptr &&
        starts(otaUrl, "https://"), "default URL: https, repository name spelled Ardu_ECU");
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

// ---- the default URL typo saved in NVS / imported by older firmware is corrected (exact host + path segment only) ----
static void sc_ota_url_typo() {
  std::string def = otaUrl, typo = def; size_t p = typo.find("/Ardu_ECU/"); typo.replace(p, 10, "/Adru_ECU/");
  subCase("NVS holds the old default URL", [&] {
    nvsPut<float>("pegtLimit", 740.0f); nvsStore["otaurl"] = typo;
    boot();
    CHECK(std::string(otaUrl) == def && hasLine(0, "CFG(NVS): otaurl repository name Adru_ECU -> Ardu_ECU"), "fixed in RAM with a notice ('%s')", otaUrl);
  });
  subCase("set ota url with the typo, other hosts untouched", [&] {
    boot(); runMs(50);
    size_t m = lines.size(); cmd("set ota url " + typo);
    CHECK(std::string(otaUrl) == def && hasLine(m, "CFG(set): otaurl repository name Adru_ECU -> Ardu_ECU") &&
          hasLine(m, "HTTP OTA: Host URL set to -> " + def), "fixed");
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
          hasLine(m, "HTTP OTA: SUCCESS - new firmware written and verified. Rebooting..."), "readable lines");
    CHECK(simHttpUpdates == 1 && simHttpUpdateFlashed == 1 && simRestarts == 1 && sdHas("OTA_UPDATED"), "flashed, logged, restarted");
    CHECK(safeAtGet, "outputs safe while downloading");
    CHECK(simLoopWdtSubscribed && !simPanicked, "no TWDT trip");
  });
  struct Case { const char* what; int code; Hdrs h; int size; uint8_t first; bool md5Bad; const char* ev; };
  std::vector<Case> cases = {
    {"302 to a login page", 302, {{"Location", "https://ecu.example/login"}}, 0, 0xE9, false, "EV:OTA_ERR|REDIRECT"},
    {"301 without Location", 301, {}, 0, 0xE9, false, "EV:OTA_ERR|HTTP_CODE"},
    {"200 web page (first byte '<')", 200, {{"Content-Type", "application/octet-stream"}}, 5120, '<', false, "EV:OTA_ERR|NOT_FIRMWARE"},
    {"image does not match x-MD5", 200, SIM_OTA_BIN, 1000000, 0xE9, true, "EV:OTA_ERR|MD5_MISMATCH"},
    {"invalid x-MD5", 200, {{"x-MD5", "abc"}}, 1000000, 0xE9, false, "EV:OTA_ERR|BAD_MD5"},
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
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "ERR:REFUSED|EGT_INVALID|ota confirm") && simHttpUpdates == 0 && otaUpdatePending, "refused, still pending");
    answer(200, SIM_OTA_BIN, 1000000); m = lines.size(); cmd("ota confirm force");
    CHECK(hasLine(m, "HTTP OTA: User CONFIRMED! Starting update...") && simHttpUpdateFlashed == 1, "force: flashed");
  });
  subCase("EGT hot: refused, force flashes", [] {
    simEgtC = 150; runMs(1500);
    size_t m = lines.size(); cmd("ota confirm");
    CHECK(hasLine(m, "ERR:REFUSED|ENGINE_HOT|ota confirm") && simHttpUpdates == 0 && otaUpdatePending, "refused, still pending");
    answer(200, SIM_OTA_BIN, 1000000); m = lines.size(); cmd("set ota confirm force");
    CHECK(hasLine(m, "HTTP OTA: User CONFIRMED! Starting update...") && simHttpUpdateFlashed == 1, "force: flashed");
  });
  subCase("stopped, cold, valid EGT: confirm flashes", [] {
    answer(200, SIM_OTA_BIN, 1000000); cmd("ota confirm");
    CHECK(simHttpUpdateFlashed == 1 && simRestarts == 1, "flashed");
  });
}

// ---- automatic check: once per boot, only if nothing runs when WiFi first connects ----
static void sc_ota_auto_check() {
  subCase("engine live at WiFi connect: skipped for this boot", [] {
    boot(); strcpy(otaUrl, SIM_OTA_URL); waitEgtOk();
    cmd("starter 1300"); runMs(1500);
    answer(200, SIM_OTA_BIN, 1000000);
    size_t m = lines.size(); WiFi.st = WL_CONNECTED; wifiConnecting = true; runMs(50);
    CHECK(simHttpGets == 0 && hasLine(m, "HTTP OTA: automatic check skipped (engine live) - send 'ota check' when stopped."), "no request while live");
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
  cmd("starter 1300"); runMs(20);
  CHECK(near(us(PIN_ESC_START), 1000), "starter forced off while an upload runs");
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
