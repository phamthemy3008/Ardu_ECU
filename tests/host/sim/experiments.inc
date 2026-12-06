// =============================== Diagnostic experiments (no verdict): ./harness exp <name> ===============================
static void exp_rpm_sizes() {
  boot(); waitEgtOk(); runMs(500);
  for (const char* c : {"help", "showcfg", "getcfg", "status", "rpmdetail", "ota status", "wifi status", "sdstatus", "version"}) {
    uint64_t b0 = Serial.txBytes; cmd(c); uint64_t b1 = Serial.txBytes;
    printf("  %-12s %llu B (incl. telemetry in 5 ms)\n", c, (unsigned long long)(b1 - b0));
  }
  std::string w = lastWebData(); printf("  WEB_DATA %zu B\n", w.size() + 2);
}
static void exp_rpm_unplug() {
  boot(); engStart(80000); runMs(1500);
  st("before");
  engGap = true;
  for (int i = 0; i < 30; i++) { runMs(10); printf("  t+%3d ms state=%s rpm=%.0f frpm=%.0f raw=%.0f fast=%.0f e06=%.0f q=%u shape=%s\n", (i+1)*10, rpmStateName(), rpmV2.rpm(), rpmV2.rpmSmoothed(), rpmV2.rpmRaw(), rpmV2.fastRpm(), rpmV2.e06Rpm(), rpmV2.quality(), rpmV2.shapeName()); }
}
static void exp_rpm_crank() {
  boot(); engUse(); waitEgtOk();
  cmd("starter 1300");
  engTo(5000, 5000);
  for (int i = 0; i < 40; i++) { runMs(100); printf("  t=%.2f true=%.0f state=%s rpm=%.0f raw=%.0f trusted=%d q=%u shape=%s noise=%s A=%.0f B=%.0f per=%u\n", sim_us/1e6, engNow(), rpmStateName(), rpmV2.rpm(), rpmV2.rpmRaw(), (int)rpmV2.trusted(), rpmV2.quality(), rpmV2.shapeName(), rpmV2.noiseName(), rpmV2.rpmCfgFloor(), rpmV2.rpmRelFloor(), (unsigned)rpmV2.medianPeriodUs()); }
}
static double pwA = 0.25, pwB = 0.095;
static void exp_rpm_asym() {
  const char* e = getenv("ASYM"); if (e) sscanf(e, "%lf,%lf", &pwA, &pwB);
  boot(); cmd("set ppr 2"); cmd("set maxrpm 152000"); if (getenv("FILT")) cmd(std::string("set rpmfilter ") + getenv("FILT")); waitEgtOk();
  simPpr = 1;
  simPulseShape = [](double t0, double P, long, std::vector<std::pair<double, double>>& act) {
    act.push_back({t0, t0 + pwA * P}); act.push_back({t0 + 0.5 * P, t0 + (0.5 + pwB) * P});
  };
  engUse(); engTo(60000);
  for (int i = 0; i < 20; i++) { runMs(100); printf("  t=%.2f true=%.0f state=%s rpm=%.0f raw=%.0f amb=%d q=%u shape=%s noise=%s A=%.0f B=%.0f e06=%.0f\n", sim_us/1e6, engNow(), rpmStateName(), rpmV2.rpm(), rpmV2.rpmRaw(), (int)rpmV2.ambiguous(), rpmV2.quality(), rpmV2.shapeName(), rpmV2.noiseName(), rpmV2.rpmCfgFloor(), rpmV2.rpmRelFloor(), rpmV2.e06Rpm()); }
}
