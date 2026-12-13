// egtReadRaw(): bit-level fake MAX31855 with the datasheet timing checks (virtual time in ns).
// Each pin call costs 50 ns (lower bound; ESP32 digitalWrite/digitalRead take longer); delayUs(1) lasts 0.05..1 us
// (delayMicroseconds(1) may return early at a microsecond tick).
#include "egt_test.h"

namespace {

struct FakeChip {
  uint32_t word = 0;
  int pos = 0, rises = 0, reads = 0, viol = 0;
  bool cs = true, clk = false;
  double t = 0, tCsFall = -1, tLastRise = -1e9, tLastFall = -1e9, tDataValid = 0;
  Lcg* rng = nullptr;
  std::vector<std::string> why;
  void bad(const char* w) { viol++; if (why.size() < 5) why.push_back(w); }
  void setCs(bool h) {
    t += 50;
    if (!h && cs) { if (clk) bad("CS fell while SCK high (not mode 0)"); tCsFall = t; pos = 0; tDataValid = t + 100; }
    cs = h;
  }
  void setClk(bool h) {
    t += 50;
    if (h && !clk) {
      if (!cs) {
        if (rises == 0 && t - tCsFall < 100) bad("CS low to first SCK rise < 100 ns");
        if (t - tLastFall < 100) bad("SCK low < 100 ns");
      }
      rises++; tLastRise = t;
    }
    if (!h && clk) {
      if (!cs) { if (t - tLastRise < 100) bad("SCK high < 100 ns"); pos++; tDataValid = t + 40; }
      tLastFall = t;
    }
    clk = h;
  }
  bool readDo() {
    t += 50; reads++;
    if (cs) { bad("DO read while CS high"); return true; }   // tri-state + pull-up
    if (t < tDataValid) { bad("DO sampled before the bit was valid"); return rng->next() & 1; }
    if (!clk) bad("DO sampled while SCK low");
    return pos < 32 ? ((word >> (31 - pos)) & 1u) != 0 : false;
  }
  void delayUs(uint32_t us) { t += us * 1000.0 * (0.05 + 0.95 * rng->uni()); }
};
FakeChip chip;

}  // namespace

void testReadRaw() {
  beginTest("egtReadRaw: fake MAX31855, 32 clocks, mode 0, datasheet timing");
  {
    Lcg r(42); chip.rng = &r;
    const uint32_t fixed[] = {0u, 0xFFFFFFFFu, 0x80000001u, 0x7FFC0000u, 0x55555555u, 0xAAAAAAAAu};
    int wrong = 0, idleBad = 0, countBad = 0;
    for (int i = 0; i < 20000; i++) {
      chip.word = i < 6 ? fixed[i] : (r.next() ^ (r.next() << 7));
      chip.rises = chip.reads = 0; chip.cs = true;
      chip.clk = (i % 2) != 0;                                   // SCK left high by someone else: must not matter
      uint32_t v = egtReadRaw([](bool h) { chip.setClk(h); }, [](bool h) { chip.setCs(h); },
                              [] { return chip.readDo(); }, [](uint32_t us) { chip.delayUs(us); });
      if (v != chip.word) wrong++;
      if (!chip.cs || chip.clk) idleBad++;                       // idle: CS high (next conversion runs), SCK low
      if (chip.rises != 32 || chip.reads != 32) countBad++;
    }
    CHECKM(wrong == 0, "%d of 20000 words read wrong", wrong);
    CHECKM(chip.viol == 0, "%d timing/protocol violations, first: %s", chip.viol, chip.why.empty() ? "-" : chip.why[0].c_str());
    CHECKM(idleBad == 0 && countBad == 0, "idle state wrong %d, clock/sample count wrong %d", idleBad, countBad);
    // Missing callbacks: no pin is touched, 0 (= INVALID frame) comes back.
    CHECK(egtReadRaw(nullptr, [](bool) {}, [] { return true; }, nullptr) == 0u);
    CHECK(egtReadRaw([](bool) {}, nullptr, [] { return true; }, nullptr) == 0u);
    CHECK(egtReadRaw([](bool) {}, [](bool) {}, nullptr, nullptr) == 0u);
    CHECK(egtDecodeFrame(0u).cls == EgtFrame::INVALID);
    note("20000 words (incl. 0x0, 0xFFFFFFFF, alternating patterns) read bit-exact, 0 timing violations, CS high and "
         "SCK low after every read");
  }
}
