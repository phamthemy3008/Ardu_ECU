// Replay of the recorded runs (LogFileFromSD/*.CSV, BringUp_Logs/Telemetry_Log_*.txt) through EgtGuard with the default
// limits (EGT 800 C, PEGT 740 C), and the noise gain of the new projection measured against the logged old derivative.
//
// The logs hold one EGT value per ~500 ms (the last 120 ms read before the row); the reads in between are unknown.
// Two frame models bracket reality:
//   HOLD - every read of a row's 500 ms slot returned the logged value (a logged glitch lasted ~4 reads: worst case)
//   ISO  - only the first read of the slot returned the logged value; the other reads return the robust local level
//          (median of the valid rows i-2..i+2): a logged glitch or fault was one read (best case)
// Encoding: empty egtC -> SHORT_GND fault frame; exactly 0.0 -> 0x00000000 (all-zero word, diagnosed in ECU220);
// >= 2047 -> 2047.75 over-range code; anything else -> a good frame with CJ 25 C. Fuel = pumpUs > 1000 or a valve open.
// DATA gaps > 1.5 s (logging paused) are unknown time: no frames, the E03 timer is reset.
#include "egt_test.h"

#include <algorithm>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <string.h>

namespace {

struct LogRow { uint32_t ms; double egt; bool valid; bool fuel; double dEgt; bool hasD; };

std::vector<std::string> splitCsv(const std::string& line) {
  std::vector<std::string> out; std::string cur; bool q = false;
  for (char ch : line) {
    if (ch == '"') q = !q;
    else if (ch == ',' && !q) { out.push_back(cur); cur.clear(); }
    else if (ch != '\r') cur += ch;
  }
  out.push_back(cur);
  return out;
}

std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool loadCsv(const std::string& path, std::vector<LogRow>& rows, std::string& fmtName) {
  std::ifstream in(path);
  std::string line;
  if (!std::getline(in, line)) return false;
  std::vector<std::string> h = splitCsv(line);
  auto col = [&](const char* n) { for (size_t i = 0; i < h.size(); i++) if (trim(h[i]) == n) return (int)i; return -1; };
  int cMs = col("ms"), cType = col("type"), cEgt = col("egtC"), cD = col("dEgtCps"), cPump = col("pumpUs"),
      cV1 = col("valve1"), cV2 = col("valve2");
  if (cMs < 0 || cType < 0 || cEgt < 0 || cPump < 0 || cV1 < 0 || cV2 < 0) return false;
  fmtName = col("fRpm") >= 0 ? "ManualV1" : "TestV1";
  while (std::getline(in, line)) {
    std::vector<std::string> f = splitCsv(line);
    if ((int)f.size() <= std::max(std::max(cEgt, cPump), std::max(cV1, cV2)) || trim(f[cType]) != "DATA") continue;
    LogRow r;
    r.ms = (uint32_t)strtoul(trim(f[cMs]).c_str(), nullptr, 10);
    std::string e = trim(f[cEgt]);
    r.valid = !e.empty();
    r.egt = r.valid ? atof(e.c_str()) : NAN;
    std::string d = cD >= 0 ? trim(f[cD]) : std::string();
    r.hasD = !d.empty(); r.dEgt = r.hasD ? atof(d.c_str()) : NAN;
    r.fuel = atoi(trim(f[cPump]).c_str()) > 1000 || atoi(trim(f[cV1]).c_str()) != 0 || atoi(trim(f[cV2]).c_str()) != 0;
    rows.push_back(r);
  }
  return true;
}

// "RX <- WEB_DATA|EGT=59.7C | dEGT=2.1 | ... | PUMP=1045us | ... | V1=1 | V2=1 | ..." one line per 500 ms.
bool loadTelemetry(const std::string& path, std::vector<LogRow>& rows) {
  std::ifstream in(path);
  std::string line; uint32_t ms = 0;
  while (std::getline(in, line)) {
    size_t p = line.find("WEB_DATA|");
    if (p == std::string::npos) continue;
    LogRow r{}; r.ms = ms; ms += 500;
    std::stringstream ss(line.substr(p + 9)); std::string kv;
    int pump = 1000, v1 = 0, v2 = 0;
    r.valid = false; r.egt = NAN; r.hasD = false; r.dEgt = NAN;
    while (std::getline(ss, kv, '|')) {
      kv = trim(kv);
      if (kv.rfind("EGT=", 0) == 0) {
        std::string v = kv.substr(4);
        if (v.rfind("ERR", 0) != 0) { r.valid = true; r.egt = atof(v.c_str()); }
      } else if (kv.rfind("dEGT=", 0) == 0) { r.hasD = true; r.dEgt = atof(kv.c_str() + 5); }
      else if (kv.rfind("PUMP=", 0) == 0) pump = atoi(kv.c_str() + 5);
      else if (kv.rfind("V1=", 0) == 0) v1 = atoi(kv.c_str() + 3);
      else if (kv.rfind("V2=", 0) == 0) v2 = atoi(kv.c_str() + 3);
    }
    r.fuel = pump > 1000 || v1 || v2;
    rows.push_back(r);
  }
  return !rows.empty();
}

uint32_t encodeRow(const LogRow& r) {
  if (!r.valid) return mkFault(EgtFrame::SHORT_GND);
  if (r.egt == 0.0) return 0x00000000u;
  if (r.egt >= 2047.0) return mkFields(0x1FFF, 0x190, 0);
  return mkFrame(r.egt);
}
bool isCode(const LogRow& r) { return r.valid && (r.egt == 0.0 || r.egt >= 2047.0); }

struct Stats {
  uint64_t frames = 0, samples = 0;
  int e02 = 0, e03 = 0, e03Legit = 0, fuelRows = 0, maxBadReads = 0;  // bad reads in the E03 window (fuel on)
  double maxC = -1e9, maxProjFuel = -1e9, maxSpike = 0, maxSpikeRaw = 0, maxCodePassed = 0;
  std::string where, whereProj, whereRaw, whereBad;
  std::vector<std::string> tripFiles;
};

// How far x lies outside [min,max] of the valid, non-code rows within +-1000 ms of t (row `skip` excluded).
// 0 for anything a real monotonic change could produce; a glitch shows as its distance from its neighbours.
double outside(const std::vector<LogRow>& rows, size_t hint, uint32_t t, size_t skip, double x) {
  double lo = 1e9, hi = -1e9; int n = 0;
  size_t a = hint > 6 ? hint - 6 : 0, b = std::min(rows.size(), hint + 7);
  for (size_t i = a; i < b; i++) {
    uint32_t d = rows[i].ms > t ? rows[i].ms - t : t - rows[i].ms;
    if (i == skip || d > 1000 || !rows[i].valid || isCode(rows[i])) continue;
    lo = std::min(lo, rows[i].egt); hi = std::max(hi, rows[i].egt); n++;
  }
  if (n < 2) return 0;
  return x < lo ? lo - x : (x > hi ? x - hi : 0);
}

// An E03 is legitimate when the log itself shows fuel on and no usable EGT for the whole second before it.
bool e03Legit(const std::vector<LogRow>& rows, uint32_t t) {
  int n = 0;
  for (size_t i = 0; i < rows.size(); i++) {
    uint32_t end = i + 1 < rows.size() ? rows[i + 1].ms : rows[i].ms + 500;
    if (end + 1000 <= t || rows[i].ms > t) continue;                // slot does not overlap [t-1000, t]
    if (!rows[i].fuel || (rows[i].valid && !isCode(rows[i]))) return false;
    n++;
  }
  return n > 0;
}

// Robust local level of the log around row i (median of the valid rows i-2..i+2 within 1.5 s; NAN if none).
double localLevel(const std::vector<LogRow>& rows, size_t i) {
  std::vector<double> v;
  for (size_t j = i >= 2 ? i - 2 : 0; j <= i + 2 && j < rows.size(); j++)
    if (rows[j].valid && !isCode(rows[j]) && rows[j].ms + 1500 > rows[i].ms && rows[j].ms < rows[i].ms + 1500)
      v.push_back(rows[j].egt);
  std::sort(v.begin(), v.end());
  if (v.size() >= 3) return v[v.size() / 2];
  if (v.size() == 2) return 0.5 * (v[0] + v[1]);
  return v.size() == 1 ? v[0] : NAN;
}

// Frames on a uniform 120 ms grid (as the firmware reads); each frame takes the row whose slot contains it.
void replay(const std::string& name, const std::vector<LogRow>& rows, bool iso, Stats& st) {
  EgtGuard g;
  bool prevE02 = false, prevE03 = false;
  uint32_t badWin = 0, nWin = 0;  // same 24-read window as the guard's E03 rule (fuel on), for the margin report
  const uint32_t base = 1000;  // keep the guard's clock away from 0
  for (size_t i = 0; i < rows.size(); i++) {
    if (rows[i].fuel) st.fuelRows++;
    if (!iso && rows[i].valid) {
      double lvl = localLevel(rows, i);
      double sp = isCode(rows[i]) ? (isnan(lvl) ? 0.0 : fabs(rows[i].egt - lvl)) : outside(rows, i, rows[i].ms, i, rows[i].egt);
      if (sp > st.maxSpikeRaw) { st.maxSpikeRaw = sp; st.whereRaw = fmt("%s@%u (%.1f C)", name.c_str(), rows[i].ms, rows[i].egt); }
    }
  }
  size_t i = 0;
  uint32_t t = rows[0].ms;
  bool first = true;
  double fill = iso ? localLevel(rows, 0) : NAN;
  for (;;) {
    while (i + 1 < rows.size() && rows[i + 1].ms <= t) { i++; first = true; fill = iso ? localLevel(rows, i) : NAN; }
    const LogRow& r = rows[i];
    uint32_t next = i + 1 < rows.size() ? rows[i + 1].ms : r.ms + 500;
    bool unknownGap = next < r.ms || next - r.ms > 1500;            // logging paused: unknown time
    if ((i + 1 == rows.size() && t >= next) || (unknownGap && t >= r.ms + 480)) {
      if (i + 1 == rows.size()) break;
      g.e03(base + t, false); prevE03 = false; badWin = 0; nWin = 0; // fuel state unknown: E03 timer reset
      i++; t = rows[i].ms; first = true; fill = iso ? localLevel(rows, i) : NAN;
      continue;
    }
    uint32_t raw = (!iso || first || isnan(fill)) ? encodeRow(r) : mkFrame(fill);
    first = false;
    uint32_t now = base + t;
    uint8_t ev = g.update(raw, now, r.fuel, 800.0f, 740.0f);
    bool e03 = g.e03(now, r.fuel);
    st.frames++;
    // Flapping margin: windows that hold at least one good read (pure loss is the 1000 ms rule's case).
    badWin = r.fuel ? (((badWin << 1) | (g.lastFrame().cls != EgtFrame::GOOD ? 1u : 0u)) & 0xFFFFFFu) : 0u;
    nWin = r.fuel ? std::min(nWin + 1, 24u) : 0u;
    int nBad = __builtin_popcount(badWin);
    if (nBad > st.maxBadReads && (uint32_t)nBad < nWin && !e03Legit(rows, t)) {
      st.maxBadReads = nBad; st.whereBad = fmt("%s@%u", name.c_str(), t);
    }
    if (ev & EgtGuard::EV_SAMPLE) {
      st.samples++;
      double c = g.c();
      if (c > st.maxC) st.maxC = c;
      if (r.fuel && c > 100.0 && g.projected3s() > st.maxProjFuel) {
        st.maxProjFuel = g.projected3s();
        st.whereProj = fmt("%s@%u (EGT %.1f, grad %.1f)", name.c_str(), t, c, g.gradientCps());
      }
      double sp = outside(rows, i, r.ms, i, c);
      if (sp > st.maxSpike) { st.maxSpike = sp; st.where = fmt("%s@%u (%.1f C)", name.c_str(), t, c); }
      if (c > 1350.0 || c == 0.0) st.maxCodePassed = std::max(st.maxCodePassed, c == 0.0 ? 1.0 : c);
    }
    bool e02 = (ev & EgtGuard::EV_E02) != 0;
    if (e02 && !prevE02) { st.e02++; st.tripFiles.push_back(fmt("E02 %s@%u EGT %.1f PEGT %.1f", name.c_str(), t, g.c(), g.projected3s())); }
    if (e03 && !prevE03) {
      bool legit = e03Legit(rows, t);
      if (legit) st.e03Legit++; else st.e03++;
      st.tripFiles.push_back(fmt("E03 %s@%u (%s) %s", name.c_str(), t, g.faultText(),
                                 legit ? "LEGITIMATE: fuel on, no EGT in the log for >= 1 s" : "FALSE"));
    }
    if (ev & EgtGuard::EV_SAMPLE) prevE02 = e02;
    prevE03 = e03;
    t += 120;
  }
}

std::vector<std::string> listDir(const std::string& dir, const char* prefix, const char* suffix) {
  std::vector<std::string> out;
  DIR* d = opendir(dir.c_str());
  if (!d) return out;
  while (dirent* e = readdir(d)) {
    std::string n = e->d_name;
    if (n.rfind(prefix, 0) == 0 && n.size() > strlen(suffix) && n.compare(n.size() - strlen(suffix), strlen(suffix), suffix) == 0)
      out.push_back(n);
  }
  closedir(d);
  std::sort(out.begin(), out.end());
  return out;
}

double stdOf(const std::vector<double>& v) {
  if (v.size() < 2) return 0;
  double m = 0; for (double x : v) m += x; m /= v.size();
  double s = 0; for (double x : v) s += (x - m) * (x - m);
  return sqrt(s / (v.size() - 1));
}

// Simulated old/new derivative noise for Gaussian read noise sigma (slow drift dithers the 0.25 C quantisation).
void simNoise(double sigma, double& oldGradStd, double& newGradStd, double& oldProjStd, double& newProjStd) {
  EgtGuard g; OldDerivative o; Lcg rng(77);
  std::vector<double> og, ng, op, np;
  uint32_t t = 1000;
  for (int k = 0; k < 30000; k++, t += 120) {
    double tr = 500.0 + 0.002 * k, v = tr + sigma * rng.gauss();
    g.update(mkFrame(v), t, true, 800.0f, 740.0f);
    o.feed(quant(v), t);
    if (k > 10) {
      og.push_back(o.grad); ng.push_back(g.gradientCps());
      op.push_back(o.proj - tr); np.push_back(g.projected3s() - tr);  // constant bias drops out of the std
    }
  }
  oldGradStd = stdOf(og); newGradStd = stdOf(ng); oldProjStd = stdOf(op); newProjStd = stdOf(np);
}

}  // namespace

void testReplay(const std::string& root) {
  const std::string sdDir = root + "/LogFileFromSD", telDir = root + "/PROJECT_CURRENT/Docs/BringUp_Logs";
  // The replay needs the recorded logs of the repository: a missing folder is a failed check that names it, no replay.
  std::vector<std::string> missing;
  for (const std::string& d : {sdDir, telDir}) {
    DIR* h = opendir(d.c_str());
    if (h) closedir(h); else missing.push_back(d);
  }
  if (!missing.empty()) {
    beginTest("replay: all SD logs + telemetry, default limits");
    for (const std::string& d : missing) CHECKM(false, "missing directory %s (recorded logs needed for the replay)", d.c_str());
    return;
  }
  std::vector<std::string> csvs = listDir(sdDir, "ECU", ".CSV");
  std::vector<std::string> tels = listDir(telDir, "Telemetry_Log", ".txt");

  struct Run { std::string name; std::vector<LogRow> rows; std::string fmt; };
  std::vector<Run> runs;
  int emptyFiles = 0;
  for (const std::string& f : csvs) {
    Run r; r.name = f;
    if (!loadCsv(sdDir + "/" + f, r.rows, r.fmt) || r.rows.empty()) { emptyFiles++; continue; }
    runs.push_back(r);
  }
  for (const std::string& f : tels) {
    Run r; r.name = f; r.fmt = "Telemetry";
    if (loadTelemetry(telDir + "/" + f, r.rows)) runs.push_back(r);
  }

  beginTest("replay: all SD logs + telemetry, default limits");
  {
    CHECKM(csvs.size() >= 270, "found %zu CSV files under %s", csvs.size(), sdDir.c_str());
    CHECKM(tels.size() >= 5, "found %zu telemetry logs", tels.size());
    size_t rowsTotal = 0;
    for (const Run& r : runs) rowsTotal += r.rows.size();
    Stats hold, iso;
    for (const Run& r : runs) { replay(r.name, r.rows, false, hold); replay(r.name, r.rows, true, iso); }
    for (const std::string& s : hold.tripFiles) note("HOLD trip: %s", s.c_str());
    for (const std::string& s : iso.tripFiles) note("ISO trip: %s", s.c_str());
    CHECKM(hold.e02 == 0 && iso.e02 == 0, "E02 trips: hold %d iso %d", hold.e02, iso.e02);
    CHECKM(hold.e03 == 0 && iso.e03 == 0, "false E03 trips: hold %d iso %d", hold.e03, iso.e03);
    CHECKM(hold.maxCodePassed == 0 && iso.maxCodePassed == 0, "0.0/2047.75 passed (%.1f/%.1f)", hold.maxCodePassed, iso.maxCodePassed);
    CHECKM(iso.maxSpike <= 5.0, "ISO max spike passed %.1f at %s", iso.maxSpike, iso.where.c_str());
    CHECKM(hold.maxProjFuel < 740.0 && iso.maxProjFuel < 740.0, "max PEGT with fuel: %.1f / %.1f", hold.maxProjFuel, iso.maxProjFuel);
    CHECKM(hold.maxBadReads <= 6 && iso.maxBadReads <= 6, "E03 window margin: %d / %d bad reads of 24 (trip at 13)",
           hold.maxBadReads, iso.maxBadReads);
    note("%zu runs: %zu SD CSV with DATA rows (%d of %zu files have none), %zu telemetry logs; %zu rows, %llu frames "
         "per model, fuel-on rows %d", runs.size(), csvs.size() - emptyFiles, emptyFiles, csvs.size(), tels.size(),
         rowsTotal, (unsigned long long)hold.frames, hold.fuelRows);
    note("false trips: HOLD E02 %d E03 %d | ISO E02 %d E03 %d; legitimate E03 (fuel on, no EGT logged): %d / %d",
         hold.e02, hold.e03, iso.e02, iso.e03, hold.e03Legit, iso.e03Legit);
    note("spike = distance outside the +-1 s neighbour rows: logged raw (old firmware display) max %.1f C at %s",
         hold.maxSpikeRaw, hold.whereRaw.c_str());
    note("max spike passed: HOLD %.1f C at %s (a value held for ~4 reads is indistinguishable from a real step)",
         hold.maxSpike, hold.where.c_str());
    note("max spike passed: ISO  %.1f C at %s", iso.maxSpike, iso.where.c_str());
    note("E03 read window, fuel on, windows with >= 1 good read: max %d (HOLD, %s) / %d (ISO) bad reads of 24; "
         "trips at 13", hold.maxBadReads, hold.whereBad.c_str(), iso.maxBadReads);
    note("max filtered EGT %.1f / %.1f C; max PEGT with fuel on %.1f C at %s (ISO %.1f) - margin to 740: %.1f C",
         hold.maxC, iso.maxC, hold.maxProjFuel, hold.whereProj.c_str(), iso.maxProjFuel, 740.0 - std::max(hold.maxProjFuel, iso.maxProjFuel));
  }

  beginTest("replay: noise gain vs logged old 2-point derivative");
  {
    // Quiet rows: fuel on, EGT > 100, both neighbours valid, locally flat (no trend, no glitch). The logged dEgtCps
    // of such rows is the old 120 ms 2-point derivative of pure read noise (no pump-off clamp: fuel on).
    std::vector<double> quiet, all;
    for (const Run& r : runs) {
      if (r.fmt == "Telemetry") continue;
      const std::vector<LogRow>& v = r.rows;
      for (size_t i = 1; i + 1 < v.size(); i++) {
        const LogRow &a = v[i - 1], &b = v[i], &c = v[i + 1];
        if (!b.fuel || !b.valid || !b.hasD || b.egt <= 100.0 || isCode(b)) continue;
        all.push_back(b.dEgt);
        if (!a.valid || !c.valid || isCode(a) || isCode(c)) continue;
        if (c.ms - a.ms > 1100) continue;
        if (fabs(c.egt - a.egt) <= 1.0 && fabs(b.egt - 0.5 * (a.egt + c.egt)) <= 0.5) quiet.push_back(b.dEgt);
      }
    }
    double sOld = stdOf(quiet);
    CHECKM(quiet.size() > 500, "quiet rows %zu", quiet.size());
    // Calibrate the read noise so the simulated old derivative matches the logged one, then compare.
    double lo = 0.01, hi = 3.0, og = 0, ng = 0, op = 0, np = 0;
    for (int it = 0; it < 22; it++) {
      double mid = 0.5 * (lo + hi);
      simNoise(mid, og, ng, op, np);
      if (og < sOld) lo = mid; else hi = mid;
    }
    double sigma = 0.5 * (lo + hi);
    simNoise(sigma, og, ng, op, np);
    CHECKM(fabs(og - sOld) < 0.05 * sOld + 0.05, "calibration: sim old %.3f vs logged %.3f", og, sOld);
    CHECKM(op / np >= 3.0, "projection noise gain %.2f", op / np);
    std::vector<double> s = all; std::sort(s.begin(), s.end());
    note("logged old dEGT on %zu quiet fuel-on rows (EGT>100): std %.2f C/s -> equivalent read noise %.3f C", quiet.size(), sOld, sigma);
    note("same noise through EgtGuard: dEGT std %.2f C/s (old %.2f), PEGT std %.2f C (old %.2f) -> %.1fx less noise",
         ng, og, np, op, op / np);
    if (!s.empty())
      note("all %zu fuel-on rows EGT>100 (incl. real transients): logged old dEGT p1 %.1f p99 %.1f C/s",
           s.size(), s[s.size() / 100], s[s.size() * 99 / 100]);
  }
}
