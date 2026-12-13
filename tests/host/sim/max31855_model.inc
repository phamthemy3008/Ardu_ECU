// Pin-level MAX31855 model, clocked by the firmware's own digitalWrite/digitalRead on the EGT pins (CLK 18, CS 5,
// DO 19). Included by harness.cpp after the firmware.
// - CS falling edge latches the newest conversion result and presents D31 on DO; each SCK falling edge shifts the next
//   bit out (data valid while SCK is high); after D0 the chip shifts out 0. CS high: DO tri-stated -> the pull-up (1)
//   when the firmware enabled it, else 0.
// - CS high starts a conversion (100 ms max). CS falling earlier aborts it: the previous result is read again and a
//   protocol violation is counted ("read faster than the conversion").
// - Like core 3.3.11: digitalWrite on a pin that was never pinMode(OUTPUT)'d does nothing (CS stays pulled high).
// - Frame source per conversion: simEgtWords (exact 32-bit words, FIFO) if not empty, else simEgtFixedWord (>= 0: that
//   word every time), else simEgtHook() and then simEgtFault (fault frame with those bits) / simEgtC (NAN -> OPEN fault)
//   with cold junction simEgtCj.
// - Checked protocol rules (simEgtViolations, first text in simEgtViolationText): CS falls while SCK high, SCK not low
//   at idle, DO sampled while SCK low or while CS high, not exactly 32 SCK rises and 32 DO samples per CS-low window,
//   SCK rise less than 1 us after CS fell, CS low before the conversion ended (< 100 ms after CS rose or after the
//   firmware started driving CS: pinMode(OUTPUT) may pulse CS low and restart the conversion).
#define MAX31855_FAULT_NONE 0x00
#define MAX31855_FAULT_OPEN 0x01
#define MAX31855_FAULT_SHORT_GND 0x02
#define MAX31855_FAULT_SHORT_VCC 0x04

double simEgtCj = 25.0;
std::deque<uint32_t> simEgtWords;
int64_t simEgtFixedWord = -1;
uint32_t simEgtFramesRead = 0, simEgtViolations = 0;
std::string simEgtViolationText;

static uint32_t egtWord(double tcC, double cjC = 25.0, uint32_t faultBits = 0) {
  int32_t t = (int32_t)lround(tcC * 4.0), j = (int32_t)lround(cjC * 16.0);
  return (((uint32_t)t & 0x3FFFu) << 18) | (((uint32_t)j & 0xFFFu) << 4) | (faultBits ? (1u << 16) : 0u) | (faultBits & 7u);
}

namespace egtchip {
int modeCs = -1, modeClk = -1, modeDo = -1;
bool cs = true, clk = false;          // GPIO5 strapping pull-up keeps CS high until the firmware drives it
uint64_t csRiseUs = 0, csFallUs = 0, csDrivenUs = 0;
uint32_t latched = 0;
bool haveResult = false;
int bitPos = 0, rises = 0, samples = 0;

void violation(const char* why) {
  simEgtViolations++;
  if (simEgtViolationText.empty()) {
    char b[160]; snprintf(b, sizeof(b), "%s (t=%.6f s)", why, sim_us / 1e6); simEgtViolationText = b;
  }
}
uint32_t nextConversion() {
  if (!simEgtWords.empty()) { uint32_t w = simEgtWords.front(); simEgtWords.pop_front(); return w; }
  if (simEgtFixedWord >= 0) return (uint32_t)simEgtFixedWord;
  if (simEgtHook) simEgtHook();
  if (simEgtFault) return egtWord(0.0, simEgtCj, simEgtFault & 7u);
  if (std::isnan(simEgtC)) return egtWord(0.0, simEgtCj, MAX31855_FAULT_OPEN);
  return egtWord(simEgtC, simEgtCj);
}
void setCs(bool high) {
  if (high == cs) return;
  if (!high) {                                       // CS falls: latch + start shifting
    if (clk) violation("CS fell while SCK high");
    if ((haveResult && sim_us - csRiseUs < 100000) || sim_us - csDrivenUs < 100000)
      violation("CS low before the conversion ended (< 100 ms)");
    else { latched = nextConversion(); haveResult = true; }
    csFallUs = sim_us; bitPos = 0; rises = 0; samples = 0;
  } else {                                           // CS rises: frame ends, a new conversion starts
    if (rises != 32 || samples != 32) violation("not exactly 32 SCK rises / 32 DO samples in one frame");
    simEgtFramesRead++;
    csRiseUs = sim_us;
  }
  cs = high;
}
void setClk(bool high) {
  if (high == clk) return;
  if (!cs) {
    if (high) { rises++; if (rises == 1 && sim_us - csFallUs < 1) violation("SCK rose < 1 us after CS fell"); }
    else bitPos++;                                   // falling edge: next bit
  }
  clk = high;
}
int readDo() {
  if (cs) { violation("DO sampled while CS high"); return modeDo == INPUT_PULLUP ? 1 : 0; }
  if (!clk) violation("DO sampled while SCK low");
  samples++;
  return bitPos < 32 ? (int)((latched >> (31 - bitPos)) & 1u) : 0;
}
}  // namespace egtchip

void simEgtPinMode(uint8_t pin, uint8_t mode) {
  if (pin == PIN_EGT_CS) { if (mode == OUTPUT && egtchip::modeCs != OUTPUT) egtchip::csDrivenUs = sim_us; egtchip::modeCs = mode; }
  else if (pin == PIN_EGT_CLK) egtchip::modeClk = mode;
  else if (pin == PIN_EGT_DO) egtchip::modeDo = mode;
}
bool simEgtPinWrite(uint8_t pin, uint8_t v) {
  if (pin == PIN_EGT_CS) { if (egtchip::modeCs == OUTPUT) egtchip::setCs(v != 0); return true; }
  if (pin == PIN_EGT_CLK) { if (egtchip::modeClk == OUTPUT) egtchip::setClk(v != 0); return true; }
  return false;
}
bool simEgtPinRead(uint8_t pin, int& v) {
  if (pin != PIN_EGT_DO) return false;
  v = egtchip::readDo();
  return true;
}
// End-of-scenario protocol check: SCK must idle low and CS high between frames.
static bool simEgtIdleOk() { return egtchip::cs && !egtchip::clk; }
