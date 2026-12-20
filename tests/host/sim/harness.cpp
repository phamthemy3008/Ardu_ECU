// Host harness: runs the repo firmware ECU_ManualV1.ino (included directly) against simulated time / sensors.
// Scenarios (PASS/FAIL, each in its own forked process = fresh global state):  ./harness            (all)
//                                                                               ./harness <scenario> (one, verbose)
// Diagnostic experiments (no verdict, print traces):                            ./harness exp <name>
// Build and run: tests/host/sim/run.sh (see README.md).
#include "Arduino.h"
#include "SPI.h"
#include "SD.h"
#include "Preferences.h"
#include "WiFi.h"
#include "WiFiClientSecure.h"
#include "HTTPClient.h"
#include "HTTPUpdate.h"
#include "ArduinoOTA.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "esp_system.h"
#include "soc/gpio_reg.h"
#include "soc/rtc_cntl_reg.h"
#include <sys/wait.h>
#include <unistd.h>
#include <regex>
#include <deque>
#include <cmath>

// ---- shim globals ----
uint64_t sim_us = 1000;
HardwareSerial Serial;
std::vector<PinEvent> pinLog;
std::vector<SimEvt> simEvt;
int pinState[64] = {0};
int pinInput[64] = {0};
void (*simPinWriteHook)(uint8_t, uint8_t) = nullptr;
void (*simPwmWriteHook)(uint8_t, bool) = nullptr;
void (*simSerAvailHook)() = nullptr;
int (*simPinReadHook)(uint8_t) = nullptr;
int pinRoute[64] = {0};
uint32_t ledcDuty[64] = {0};
voidFuncPtr rpmIsrPtr = nullptr;
std::vector<std::string> sdQueueLines;
std::map<std::string, std::string> sdFiles;
bool sdCardPresent = true;
bool simSdWriteFail = false;
int simSdExistsCalls = 0, simSdBeginCalls = 0, simSdEndCalls = 0;
SDFS SD;
std::map<std::string, std::string> nvsStore;
int nvsWrites = 0;
WiFiClass WiFi;
ArduinoOTAClass ArduinoOTA;
int simClientUseAfterFree = 0;
int simTlsInsecureCalls = 0, simTlsBundleCalls = 0;
int simTlsLastErr = 0;
std::string simTlsLastErrText;
SimHttpAnswer simHttpAnswer;
std::vector<SimHttpReq> simHttpReqs;
bool HTTPClient::simFollowedRedirect = false;
int simHttpUpdateFlashed = 0, simHttpUpdateTimeoutMs = 0;
bool simHttpUpdateReboot = true;
UpdateClass Update;
int simUpdateForceErr = 0, simUpdateBytesWritten = 0; bool simUpdateStall = false; uint64_t simUpdateStallUs = 0;
uint32_t simFreeSketchSpace = 1310720;
std::string simSketchMd5 = "0123456789abcdef0123456789abcdef";
EspClass ESP;
int simRestarts = 0;
void simEspRestart() { simRestarts++; if (simShutdownHandler) simShutdownHandler(); }
// IDF CA bundle (linked from the core's libraries on the target)
asm(".section .rodata\n.globl _binary_x509_crt_bundle_start\n_binary_x509_crt_bundle_start:\n.byte 0,2,1,2,3,4,5,6\n"
    ".globl _binary_x509_crt_bundle_end\n_binary_x509_crt_bundle_end:\n.text\n");
double simEgtC = 25.0;                 // MAX31855 model inputs (max31855_model.inc): thermocouple C (NAN = OPEN fault),
uint8_t simEgtFault = 0;               // fault bits of the next conversions,
std::function<void()> simEgtHook;      // called once per conversion before the frame is built
std::vector<SimTimer*> simTimers;
SimTimer* simTimerNow = nullptr;
esp_task_wdt_config_t simTwdtCfg = {5000, 1, true};   // IDF default before the firmware reconfigures it
int simTwdtReconfigCalls = 0;
bool simLoopWdtSubscribed = false;
int simLoopWdtEnableCalls = 0, simLoopWdtDisableCalls = 0;
uint64_t simTwdtLastFeedUs = 0;
arduino_panic_handler_t simPanicHandler = nullptr;
void* simPanicArg = nullptr;
shutdown_handler_t simShutdownHandler = nullptr;
esp_reset_reason_t simResetReason = ESP_RST_POWERON;
int simHttpGets = 0, simHttpUpdates = 0;
std::function<void()> simHttpGetHook;
bool simHttpGetWdtSubscribed = true;
int simBrownoutRegWrites = 0;
bool simPanicked = false;
uint64_t simPanicAtUs = 0;

void simRegWrite(uint32_t addr, uint32_t val) {
  simEvtPush("reg", (int)(addr & 0xFFFF), (long)val);
  if (addr == GPIO_OUT_W1TC_REG) { for (int b = 0; b < 32; b++) if (val & (1u << b)) pinState[b] = 0; }
  else if (addr == GPIO_OUT1_W1TC_REG) { for (int b = 0; b < 8; b++) if (val & (1u << b)) pinState[32 + b] = 0; }
  else if (addr == GPIO_OUT_W1TS_REG) { for (int b = 0; b < 32; b++) if (val & (1u << b)) pinState[b] = 1; }
  else if (addr == GPIO_OUT1_W1TS_REG) { for (int b = 0; b < 8; b++) if (val & (1u << b)) pinState[32 + b] = 1; }
  else if (addr == RTC_CNTL_BROWN_OUT_REG) simBrownoutRegWrites++;
}

static void simPanic(const char* why) {
  if (simPanicked) return;
  simPanicked = true; simPanicAtUs = sim_us;
  arduino_panic_info_t info = {};
  info.reason = why;
  if (simPanicHandler) simPanicHandler(&info, simPanicArg);
}

// ---- engine / sensor model ----
// RPM sensor pin (GPIO33) = shaft pulses XOR noise glitches. Every level change latches the GPIO interrupt status; the
// CHANGE ISR runs simIsrLatUs later (or when the previous ISR has finished, simIsrSvcUs) and reads the pin level from
// GPIO_IN1_REG then. While gpio_intr_disable() holds (storm guard) edges latch the status and the ISR runs once after
// gpio_intr_enable() (the disable itself clears a pending status, as in the IDF HAL).
std::function<double(double)> rpmFn;      // true shaft RPM as function of time [s]; null = no pulses
int simPpr = 1;                            // pulses per revolution of the sensor
double simDuty = 0.5;                      // active fraction of each pulse period
bool simActiveHigh = true;                 // sensor output level while a pulse is active (rpmedge rising = high)
double simPulseLoss = 0;                   // probability that a pulse is missing (random, seeded)
// optional pulse shape: per pulse period (start t0, length P in us, period index k) the active intervals in us
std::function<void(double t0, double P, long k, std::vector<std::pair<double, double>>& act)> simPulseShape;
double noiseHz = 0;                        // asynchronous noise glitches per second (pin inverted for noiseWidthUs)
double noiseWidthUs = 3, noiseWidthMaxUs = 0;   // glitch width (uniform in [noiseWidthUs, noiseWidthMaxUs] when larger)
bool noiseRandom = false;                  // exponential spacing instead of periodic
std::function<double(double)> noiseHzFn;  // optional noise rate [1/s] as a function of time [s] (bursts)
double simIsrLatUs = 2, simIsrSvcUs = 3;
uint64_t simRng = 0x9E3779B97F4A7C15ULL;
static double simRand() { simRng ^= simRng << 13; simRng ^= simRng >> 7; simRng ^= simRng << 17; return (double)(simRng >> 11) / 9007199254740992.0; }
// state
static std::deque<std::pair<double, bool>> shaftQ;   // pending shaft level changes (time, active)
static double shaftNextUs = -1;                      // start of the next pulse period (generation event)
static long shaftK = 0;
static bool shaftAct = false, noiseOn = false;
static double noiseNextUs = -1, noiseEndUs = -1;
static bool isrPend = false, irqOn = true;
static double isrAtUs = 0, isrBusyUs = -1;
uint64_t simIsrRuns = 0, simPinEdges = 0, simIrqOffEdges = 0;
int simIrqDisableCalls = 0, simIrqEnableCalls = 0;
int simMuxViolations = 0, simLoopMuxHeld = 0;
uint64_t simMuxEnters = 0;
int simRpmIrqMode = -1, simRpmAttachCalls = 0, simRpmAttachPin = -1;
#define PIN_RPM_SIM 33
static void simPinUpdate(double t) {
  int lvl = (shaftAct == simActiveHigh) ? 1 : 0;
  if (noiseOn) lvl ^= 1;
  if (lvl == pinInput[PIN_RPM_SIM]) return;
  pinInput[PIN_RPM_SIM] = lvl; simPinEdges++;
  if (!irqOn) simIrqOffEdges++;
  if (!isrPend) { isrPend = true; isrAtUs = std::max(t + simIsrLatUs, isrBusyUs); }
}
int simGpioIntrDisable(int pin) { if (pin == PIN_RPM_SIM) { irqOn = false; isrPend = false; simIrqDisableCalls++; } return 0; }
int simGpioIntrEnable(int pin) {
  if (pin == PIN_RPM_SIM) { if (!irqOn && isrPend) isrAtUs = std::max(isrAtUs, (double)sim_us); irqOn = true; simIrqEnableCalls++; }
  return 0;
}
uint32_t simRegRead(uint32_t addr) {
  uint32_t v = 0;
  if (addr == GPIO_IN1_REG) { for (int b = 0; b < 8; b++) if (pinInput[32 + b]) v |= 1u << b; }
  else if (addr == GPIO_IN_REG) { for (int b = 0; b < 32; b++) if (pinInput[b]) v |= 1u << b; }
  return v;
}
// next pulse period of the shaft model -> shaftQ
// Below 3000 RPM x ppr (period > 20 ms) the period is not fixed at its start: the phase is integrated in 1 ms steps, so
// a shaft accelerating from rest is not held by one very long first period.
static double shaftPhase = -1;                       // >= 0: low-speed period running (fraction done)
static void shaftGenerate() {
  const double t0 = shaftNextUs;
  const double rpm = rpmFn(t0 / 1e6);
  if (shaftPhase >= 0) {
    if (rpm > 1.0) shaftPhase += 1000.0 * rpm * simPpr / 60e6;
    if (shaftPhase < 1.0) { shaftNextUs += 1000.0; return; }
    shaftPhase = -1;
  }
  if (!(rpm > 1.0)) { shaftNextUs += 5000.0; return; }
  const double Pt = 60e6 / (rpm * simPpr), P = std::min(Pt, 20000.0);
  std::vector<std::pair<double, double>> act;
  if (simPulseShape) simPulseShape(t0, P, shaftK, act);
  else if (!(simPulseLoss > 0 && simRand() < simPulseLoss)) act.push_back({t0, t0 + simDuty * P});
  shaftK++;
  if (Pt > 20000.0) { shaftPhase = 0; shaftNextUs = t0 + 1000.0; } else shaftNextUs = t0 + P;
  std::sort(act.begin(), act.end());
  double lastEnd = shaftQ.empty() ? -1e300 : shaftQ.back().first;
  for (auto& iv : act) {
    double s0 = std::max(iv.first, lastEnd), e0 = iv.second;
    if (e0 <= s0) continue;
    if (!shaftQ.empty() && shaftQ.back().first >= s0 && !shaftQ.back().second) shaftQ.pop_back();   // merge touching runs
    else shaftQ.push_back({s0, true});
    shaftQ.push_back({e0, false});
    lastEnd = e0;
  }
}

// Advances simulated time. Fires RPM pin edges / ISR runs, esp_timer callbacks (CPU0 task) and the task-WDT timeout
// (-> panic hook) at their exact times. loop() is NOT called here: advancing time without calling loop() is a stalled
// loop.
void sim_advance_us(uint64_t us) {
  if (simLoopMuxHeld) simMuxViolations++;       // time (and interrupts) inside a loop critical section
  uint64_t target = sim_us + us;
  for (;;) {
    double tNext = 1e300; int which = 0; SimTimer* tim = nullptr;
    if (rpmFn) {
      if (shaftNextUs < 0) shaftNextUs = (double)sim_us;
      const double ts = shaftQ.empty() ? shaftNextUs : shaftQ.front().first;
      if (ts < tNext) { tNext = ts; which = shaftQ.empty() ? 6 : 1; }
    } else if (!shaftQ.empty() || shaftAct || shaftPhase >= 0) { shaftQ.clear(); shaftNextUs = -1; shaftPhase = -1; if (shaftAct) { shaftAct = false; simPinUpdate((double)sim_us); } }
    const double nHz = noiseHzFn ? noiseHzFn((double)sim_us / 1e6) : noiseHz;
    if (noiseOn) { if (noiseEndUs < tNext) { tNext = noiseEndUs; which = 2; } }
    else if (nHz > 0 || noiseHzFn) {
      if (noiseNextUs < 0) noiseNextUs = (double)sim_us + 37.0;
      if (noiseNextUs < tNext) { tNext = noiseNextUs; which = 2; }
    }
    if (isrPend && irqOn && rpmIsrPtr) { const double ti = std::max(isrAtUs, (double)sim_us); if (ti < tNext) { tNext = ti; which = 5; } }
    if (!simPanicked) for (SimTimer* t : simTimers) if (t->active && (double)t->next_us < tNext) { tNext = (double)t->next_us; which = 3; tim = t; }
    if (simLoopWdtSubscribed && !simPanicked) {
      double te = (double)(simTwdtLastFeedUs + (uint64_t)simTwdtCfg.timeout_ms * 1000ULL);
      if (te < tNext) { tNext = te; which = 4; }
    }
    if (which == 0 || tNext > (double)target) break;
    if ((uint64_t)tNext > sim_us) sim_us = (uint64_t)tNext;
    if (which == 1) {
      shaftAct = shaftQ.front().second; shaftQ.pop_front(); simPinUpdate(tNext);
    } else if (which == 6) {
      shaftGenerate();
    } else if (which == 2) {
      if (noiseOn) { noiseOn = false; simPinUpdate(tNext); }
      else if (nHz > 0) {
        const double wid = noiseWidthMaxUs > noiseWidthUs ? noiseWidthUs + simRand() * (noiseWidthMaxUs - noiseWidthUs) : noiseWidthUs;
        noiseOn = true; noiseEndUs = tNext + wid; simPinUpdate(tNext);
        const double gap = 1e6 / nHz;
        noiseNextUs = tNext + std::max(wid + 1.0, noiseRandom ? -std::log(1.0 - simRand()) * gap : gap);
      } else noiseNextUs = tNext + 1000.0;   // rate 0 now: look again in 1 ms
    } else if (which == 5) {
      isrPend = false; isrBusyUs = tNext + simIsrSvcUs; simIsrRuns++;
      rpmIsrPtr();
    } else if (which == 3) {
      tim->next_us += tim->period_us;
      SimTimer* outer = simTimerNow; simTimerNow = tim;
      tim->cb(tim->arg);
      simTimerNow = outer;
    } else {
      simPanic("task_wdt");
    }
  }
  if (sim_us < target) sim_us = target;   // a timer callback may itself have advanced time (delayMicroseconds)
}

// UART TX timing model (off unless simTxUsPerByte > 0) of core 3.3.11 / IDF 5.5 (uart_tx_all + NOSPLIT ring buffer):
// every write call stores a 12 B event item, then data items of at most 1020 B; every item has an 8 B header and its
// data rounded up to 4 B. An item that does not fit before the end of the ring starts again at offset 0 (the rest of the
// end stays occupied until the reader passes it). An item is freed when its last byte has moved into the 128 B hardware
// FIFO; bytes leave the wire at simTxUsPerByte. A write that finds no room waits (simulated time runs on, timers and
// interrupts included): simTxMaxBlockUs = longest wait inside one write call.
// availableForWrite() = uart_get_tx_buffer_free_size(): empty ring -> size - 28; otherwise every contiguous free chunk
// (one when the queued data wraps around the end of the ring, two when it lies in the middle) counts
// (chunk - 8) & ~3, capped at the largest item (2040 for 4096 B), summed, minus 20; a result <= 0 -> free FIFO bytes.
// simTxCap2020 (env SIM_UART_CAP=1): the value is capped at 2020 whenever the ring is not empty (worst case).
// Env SIM_UART_ALL=1: every scenario runs with the model on (115200 baud).
double simTxUsPerByte = 0;
bool simTxCap2020 = getenv("SIM_UART_CAP") != nullptr;
double simTxMaxBlockUs = 0;
bool simTxChunkLog = false;                     // record every UART write call (single-write checks)
std::vector<std::string> simTxChunks;
bool simInSdTask = false;                      // the SD task is running (it must never print)
int simSdTaskPrints = 0;
struct SimTxItem { int pos, len; double freeUs; };   // len: header + aligned data (+ the unused end of the ring)
static std::deque<SimTxItem> simTxQ;
static int simTxW = 0;                          // write offset
static double simTxWireEndUs = 0;               // every queued byte has left the wire at this time
static int simTxRing() { return (int)Serial.txBufSize; }
static int simTxMaxItem() { return ((simTxRing() / 2) - 8) & ~3; }
static void simTxPop() { while (!simTxQ.empty() && simTxQ.front().freeUs <= (double)sim_us) simTxQ.pop_front(); }
void simTxReset() { simTxQ.clear(); simTxW = 0; simTxWireEndUs = 0; }
static int simTxFifoFree() {
  const double q = std::max(0.0, (simTxWireEndUs - (double)sim_us) / simTxUsPerByte);
  return (int)std::max(0.0, 128.0 - std::min(128.0, q));
}
// offset where an item of total size T can start now (-1 = no room); wrap = the item starts again at offset 0
static int simTxFit(int T, bool& wrap) {
  const int R = simTxRing();
  wrap = false;
  if (simTxQ.empty()) { if (R - simTxW < T) wrap = true; return wrap ? 0 : simTxW; }
  const int F = simTxQ.front().pos;
  if (F == simTxW) return -1;                                       // full
  if (F > simTxW) return (F - simTxW >= T) ? simTxW : -1;           // free space is one chunk [W, F)
  if (R - simTxW >= T) return simTxW;                               // data in the middle: tail chunk, then head chunk
  if (F >= T) { wrap = true; return 0; }
  return -1;
}
static double simTxPut(int dataLen, int T, bool event, double& waited) {
  const int R = simTxRing();
  bool wrap = false;
  simTxPop();
  while (simTxFit(T, wrap) < 0 && !simTxQ.empty()) {
    const double w = simTxQ.front().freeUs - (double)sim_us;
    if (w > 0) { waited += w; sim_advance_us((uint64_t)std::ceil(w)); }
    simTxPop();
  }
  const int at = simTxFit(T, wrap);
  const double now = (double)sim_us;
  if (simTxWireEndUs < now) simTxWireEndUs = now;
  double freeUs;
  if (event) freeUs = std::max(now, simTxWireEndUs - 128.0 * simTxUsPerByte);   // read when the data before it is in the FIFO
  else { simTxWireEndUs += dataLen * simTxUsPerByte; freeUs = std::max(now, simTxWireEndUs - 128.0 * simTxUsPerByte); }
  SimTxItem it{simTxW, T, freeUs};
  if (wrap) it.len += R - simTxW;                                   // the end of the ring stays occupied
  simTxW = at + T;
  if (R - simTxW < 8) { it.len += R - simTxW; simTxW = 0; }
  simTxQ.push_back(it);
  return freeUs;
}
static void simTxWrite(size_t n) {
  if (n == 0) return;
  if (simTxRing() < 256) {                                          // no ring: the write waits for the FIFO
    const double now = (double)sim_us;
    if (simTxWireEndUs < now) simTxWireEndUs = now;
    simTxWireEndUs += n * simTxUsPerByte;
    const double block = simTxWireEndUs - now - 128.0 * simTxUsPerByte;
    if (block > 0) { if (block > simTxMaxBlockUs) simTxMaxBlockUs = block; sim_advance_us((uint64_t)std::ceil(block)); }
    return;
  }
  double waited = 0;
  simTxPut(12, 20, true, waited);
  const int chunkMax = simTxMaxItem() / 2;
  for (size_t left = n; left > 0;) {
    const int c = (int)std::min(left, (size_t)chunkMax);
    simTxPut(c, 8 + ((c + 3) & ~3), false, waited);
    left -= (size_t)c;
  }
  if (waited > simTxMaxBlockUs) simTxMaxBlockUs = waited;
}
void HardwareSerial::w(const std::string& t) {
  out += t; txBytes += t.size(); simEvtPush("serial", -1, (long)t.size()); if (echo) fputs(t.c_str(), stdout);
  if (simTxChunkLog) simTxChunks.push_back(t);
  if (simInSdTask) simSdTaskPrints++;
  if (simTxUsPerByte > 0) simTxWrite(t.size());
}

int HardwareSerial::availableForWrite() {
  if (simTxUsPerByte <= 0) return (int)(txBufSize ? txBufSize : 128);
  const int R = simTxRing();
  if (R < 256) return simTxFifoFree();
  simTxPop();
  if (simTxQ.empty()) return R - 28;
  const int F = simTxQ.front().pos, cap = simTxMaxItem();
  auto chunk = [cap](int c) { int v = (c - 8) & ~3; return v < 0 ? 0 : (v > cap ? cap : v); };
  int v = (F > simTxW) ? chunk(F - simTxW) : (F == simTxW ? 0 : chunk(R - simTxW) + chunk(F));
  v -= 20;
  if (v <= 0) return simTxFifoFree();
  return simTxCap2020 && v > 2020 ? 2020 : v;
}

#include "../../../PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino"
static_assert(PIN_RPM == PIN_RPM_SIM, "sim RPM pin");
// The scenarios compare every printed VER= field with the version the sketch defines (ECU_FW_VERSION) instead of naming
// one version, so the suite follows the version bump of the CI. FW_VER_RE: the same text with the dot escaped for std::regex.
constexpr bool fwVerShape(const char* s) {   // digits '.' digits, e.g. 8.1
  int i = 0, a = 0, b = 0;
  while (s[i] >= '0' && s[i] <= '9') { i++; a++; }
  if (s[i] != '.') return false;
  i++;
  while (s[i] >= '0' && s[i] <= '9') { i++; b++; }
  return a > 0 && b > 0 && s[i] == '\0';
}
static_assert(fwVerShape(ECU_FW_VERSION), "ECU_FW_VERSION must have the form X.Y (scripts/bump-version.js rewrites it)");
static const std::string FW_VER = ECU_FW_VERSION;
static const std::string FW_VER_RE = std::regex_replace(FW_VER, std::regex("\\."), "\\.");
#include "max31855_model.inc"

// =============================== helpers ===============================
static size_t outPos = 0;
static bool verbose = false;
static bool showWebData = false;
static uint32_t loopStepUs = 250;
struct OutLine { uint64_t t_us; std::string s; };
static std::vector<OutLine> lines;             // every complete line the firmware printed

static void flushOut() {
  std::string& o = Serial.out;
  while (true) {
    size_t nl = o.find('\n', outPos);
    if (nl == std::string::npos) break;
    std::string line = o.substr(outPos, nl - outPos);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    outPos = nl + 1;
    lines.push_back({sim_us, line});
    if (verbose && (showWebData || line.rfind("WEB_DATA|", 0) != 0)) printf("  [%9.3f s] %s\n", sim_us / 1e6, line.c_str());
  }
}
// SD writer task (Core 0 on the target): runs between loop passes, honours the sleep time sdTaskStep() returns and
// stops when the queue is empty (the real task blocks in xQueueReceive). simSdTaskOff = the task never gets the CPU.
static uint64_t simSdTaskNextUs = 0;
bool simSdTaskOff = false;
static void sdTaskRun() {
  if (sdTaskHandle == NULL || sdQueue == NULL || simSdTaskOff) return;
  for (int guard = 0; guard < 64 && sim_us >= simSdTaskNextUs; guard++) {
    simInSdTask = true;
    const uint32_t d = sdTaskStep();
    simInSdTask = false;
    if (d) { simSdTaskNextUs = sim_us + (uint64_t)d * 1000ULL; break; }
    if (!sdRowHeld && uxQueueSpacesAvailable(sdQueue) == SD_QUEUE_SIZE) break;
  }
}
// one Arduino loopTask iteration: feed the loop WDT (main.cpp does this when subscribed), then loop()
static void loopOnce() { if (simLoopWdtSubscribed) simTwdtLastFeedUs = sim_us; loop(); flushOut(); sdTaskRun(); }
// The loop's own work takes `us` of CPU time; every RPM ISR run in that time takes simIsrSvcUs from the loop task
// (same core), so an interrupt load stretches the loop period (capped at 1 s per pass: a starved loop).
uint64_t simLoopStretchMaxUs = 0;
static void loopAdvance(uint64_t us) {
  uint64_t r0 = simIsrRuns; sim_advance_us(us);
  double owe = (double)(simIsrRuns - r0) * simIsrSvcUs, total = 0;
  while (owe >= 1.0 && total < 1e6) {
    const uint64_t r1 = simIsrRuns, step = (uint64_t)owe;
    sim_advance_us(step); total += (double)step;
    owe = owe - (double)step + (double)(simIsrRuns - r1) * simIsrSvcUs;
  }
  if ((uint64_t)total > simLoopStretchMaxUs) simLoopStretchMaxUs = (uint64_t)total;
}
static void runMs(uint32_t ms) {
  uint64_t end = sim_us + (uint64_t)ms * 1000ULL;
  while (sim_us < end && !simPanicked) { loopOnce(); loopAdvance(loopStepUs); flushOut(); }
}
static void stallMs(uint32_t ms) { sim_advance_us((uint64_t)ms * 1000ULL); flushOut(); }
static uint8_t hcrc8(const std::string& s) { return crc8(s.c_str(), s.size()); }
static void sendRaw(const std::string& line) { for (char c : line) Serial.rx.push_back(c); Serial.rx.push_back('\n'); }
static void sendCrc(const std::string& line) { char b[8]; snprintf(b, sizeof(b), "#%02X", hcrc8(line)); sendRaw(line + b); }
// send a command and run the loop until it was processed
static void cmd(const std::string& c) { sendRaw(c); runMs(5); }
static void st(const char* tag) {
  printf("  >> %-28s t=%.3fs RPM=%.0f FRPM=%.0f RRPM=%.0f RNOISE=%s SIG=%s | pumpUs=%d(tgt %d) startUs=%d(tgt %d) ign=%d v1=%d v2=%d | EGT=%s%.1f PEGT=%.1f | pads: pump=%ld start=%ld V1=%d V2=%d IGN=%d | trip=%u purge=%d\n",
         tag, sim_us / 1e6, rpmV2.rpm(), rpmV2.rpmSmoothed(), rpmV2.rpmRaw(), rpmV2.noiseName(), rpmV2.sigName(),
         pumpUs, pumpTargetUs, startUs, startTargetUs, (int)ignCmd, (int)valve1Cmd, (int)valve2Cmd,
         egt.ok ? "" : "ERR ", egt.c, egt.cProjected3s,
         padOut(PIN_ESC_PUMP), padOut(PIN_ESC_START), pinState[PIN_VALVE_1], pinState[PIN_VALVE_2], pinState[PIN_IGN],
         (unsigned)tripCode, (int)purgeActive);
}
static void boot() {
  if (pinInput[PIN_BUTTON] == 0 && !getenv("SIM_KEEP_BUTTON")) pinInput[PIN_BUTTON] = HIGH;
  simTxReset();
  setup();
  flushOut();
}

// ---- verdict helpers ----
static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("    FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
                              else if (verbose) { printf("    ok: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static bool starts(const std::string& s, const std::string& p) { return s.rfind(p, 0) == 0; }
// lines printed since index `from` that start with prefix
static std::vector<OutLine> since(size_t from, const std::string& prefix = "") {
  std::vector<OutLine> r;
  for (size_t i = from; i < lines.size(); i++) if (prefix.empty() || starts(lines[i].s, prefix)) r.push_back(lines[i]);
  return r;
}
static int countSince(size_t from, const std::string& prefix) { return (int)since(from, prefix).size(); }
static bool hasLine(size_t from, const std::string& exact) { for (size_t i = from; i < lines.size(); i++) if (lines[i].s == exact) return true; return false; }
static std::string lastWebData() { for (size_t i = lines.size(); i-- > 0;) if (starts(lines[i].s, "WEB_DATA|")) return lines[i].s; return ""; }
static std::string webField(const std::string& w, const std::string& key) {
  size_t p = w.find(" | " + key + "=");
  if (p != std::string::npos) p += 3 + key.size() + 1;
  else if (starts(w, "WEB_DATA|" + key + "=")) p = 9 + key.size() + 1;
  else return "<missing>";
  size_t e = w.find(" |", p);
  return w.substr(p, e == std::string::npos ? std::string::npos : e - p);
}
static int sdEventsContaining(const std::string& needle) { int n = 0; for (auto& l : sdQueueLines) if (l.find(",EVENT,") != std::string::npos && l.find(needle) != std::string::npos) n++; return n; }
static bool fuelPadsOff() { return pinState[PIN_VALVE_1] == 0 && pinState[PIN_VALVE_2] == 0 && pinState[PIN_IGN] == 0 && padOut(PIN_ESC_PUMP) <= ESC_SAFE_US + 2 && padOut(PIN_ESC_PUMP) >= 0; }
int simSketchMd5Calls = 0, simSketchMd5Unsafe = 0;   // ESP.getSketchMD5() calls / calls with an output energised
void simOnSketchMd5() { simSketchMd5Calls++; if (!fuelPadsOff() || padOut(PIN_ESC_START) > ESC_SAFE_US + 2 || padOut(PIN_ESC_START) < 0) simSketchMd5Unsafe++; }
static long us(int pin) { return padOut(pin); }
static bool near(long a, long b, long tol = 2) { return a >= b - tol && a <= b + tol; }
// running engine on the bench model: valve1 + pump + igniter (+ optional starter), ramps finished
static void waitEgtOk() { for (int i = 0; i < 10 && !egt.ok; i++) runMs(50); }   // fuel commands need a valid EGT (EGT_INVALID)
// EGT step to c and let it settle (median gate + 1 s gradient window) before fuel goes on: a 25 -> 300 C step with
// fuel on is a real 2000+ C/s rise and trips E02 on the projection at once.
static void settleEgt(double c) { simEgtC = c; runMs(1500); }
// EGT moves to c at cps C/s (one step per conversion) - a believable light-off for the RPM experiments.
static double egtRampTarget = 25.0, egtRampCps = 50.0;
static uint64_t egtRampLastUs = 0;
static void egtRampTo(double c, double cps = 50.0) {
  egtRampTarget = c; egtRampCps = cps; egtRampLastUs = sim_us;
  simEgtHook = [] {
    double step = egtRampCps * (double)(sim_us - egtRampLastUs) / 1e6, d = egtRampTarget - simEgtC;
    egtRampLastUs = sim_us;
    simEgtC = fabs(d) <= step ? egtRampTarget : simEgtC + (d > 0 ? step : -step);
  };
}
// A5 (no fuel + ignition into a stationary engine): without a starter value the starter runs briefly (1200 us) during
// the start sequence and is switched off after "ign on" - the owner's order starter -> valve -> igniter -> pump.
static void startFuel(int pumpUsSet = 1300, int starterUs = 0) {
  waitEgtOk();
  cmd("starter " + std::to_string(starterUs ? starterUs : 1200));
  cmd("valve1 on"); cmd("pump " + std::to_string(pumpUsSet)); cmd("ign on");
  if (!starterUs) cmd("starter off");
  runMs(2000);
}

#include "scenarios_safety.inc"
#include "scenarios_cmd.inc"
#include "scenarios_ota.inc"
#include "scenarios_egt.inc"
#include "scenarios_rpm.inc"
#include "scenarios_telemetry.inc"
#include "scenarios_serial.inc"
#include "scenarios_button.inc"
#include "scenarios_estop.inc"
#include "experiments.inc"

// =============================== runner ===============================
struct Scenario { const char* name; void (*fn)(); const char* what; };
static const Scenario scenarios[] = {
  {"safety_boot_safe_first",     sc_boot_safe_first,     "outputs forced safe first in setup() after an energised CPU-only reset"},
  {"safety_boot_report",         sc_boot_report,         "hooks, brown-out kept, EV:BOOT, TWDT 8 s/idle mask 0, supervisor, telemetry tail"},
  {"safety_reset_reasons",       sc_reset_reasons,       "esp_reset_reason -> RST= names"},
  {"safety_supervisor_stall",    sc_supervisor_stall,    "loop stall > 800 ms with fuel on -> supervisor cut, ERR:E05, latch"},
  {"safety_supervisor_quiet",    sc_supervisor_quiet,    "no supervisor action when idle / starter only / < 800 ms; igniter alone counts"},
  {"safety_twdt_panic",          sc_twdt_panic,          "loop hang > 8 s -> task WDT panic -> panic hook pads low"},
  {"safety_hooks",               sc_hooks,               "panic and shutdown hooks force every output pad low"},
  {"safety_ota_check_wdt",       sc_ota_check_wdt,       "blocking OTA check runs with the loop WDT paused"},
  {"safety_latch_ack",           sc_latch_ack,           "trip latch refusals, ack rules, starter never refused"},
  {"safety_estop_hold",          sc_estop_hold,          "1500 ms hold after estop and alloff"},
  {"safety_button",              sc_button,              "button: debounced press = estop, 3 s = alloff, never OTA"},
  {"safety_button_stuck_boot",   sc_button_stuck_at_boot,"button held during boot is not a press"},
  {"safety_button_supervisor", sc_safety_button_supervisor, "button sampled in the supervisor tick: short press during a loop stall cuts fuel"},
  {"safety_button_interference", sc_safety_button_interference, "button input pulse trains that never cover two consecutive samples, loop running: no cut; after a supervisor cut no phantom 3 s hold"},
  {"button_press_gaps",        sc_button_press_gaps,   "button press with loop gaps / stalls: cut at the supervisor's second LOW sample, one report"},
  {"button_press_sweep",       sc_button_press_sweep,  "3000 random presses (tick phase, bounce, loop gaps, stalls): never later than the supervisor alone, one report"},
  {"button_hold",              sc_button_hold,         "3 s hold timed from the supervisor's cut; a new press after a release is a new report with its own hold"},
  {"button_race",              sc_button_race,         "supervisor cut and loop handling in every order: one report, cut outputs end off; fuel commanded again while held: cut again"},
  {"button_interference",      sc_button_interference, "LOW pulse and spike trains with the loop stalled: no cut, no LOW sample"},
  {"button_residual",          sc_button_residual,     "interference LOW over two consecutive samples (accepted residual): one report, no ALL-OFF, purge kept"},
  {"safety_purge",               sc_purge,               "purge: EGT invalid start, COOL_DONE 5 s, 60/120 s time-outs"},
  {"safety_purge_cancel",        sc_purge_cancel,        "purge cancelled by starter/alloff, handed over on fuel"},
  {"safety_estop_table",         sc_estop_table,         "E-STOP table: thermal -> purge; cold/never energised -> EV:A04; operator keeps a running starter; automatic cause bounds it"},
  {"safety_estop_raise",         sc_estop_raise,         "thermal reason: a running starter below 1300 us is raised to it (estop and trip), faster kept"},
  {"safety_trip2_e04_purge",     sc_trip2_e04_purge,     "link loss while latched: one EV:TRIP2|E04, purge timer bounds the starter, starter command takes over"},
  {"safety_alloff_warning",      sc_alloff_warning,      "alloff / 3 s hold: no purge; warning line when the engine may be hot"},
  {"safety_e02_latch",           sc_e02,                 "E02 trips once, cuts fuel, purges, latches, logs"},
  {"safety_e06_latch",           sc_e06,                 "E06 through the common trip function"},
  {"safety_limit_setters",       sc_limit_setters,       "NaN/inf/garbage rejected by set pegtmax|egtmax|maxrpm"},
  {"safety_estop_single_ev",     sc_estop_single_ev,     "A1: exactly one EV line per estop"},
  {"tel_tail",                sc_telemetry_tail,       "WEB_DATA appended keys in final order in several states"},
  {"tel_single_write",        sc_tel_single_write,     "WEB_DATA/status: one UART write per line, strict grammar, every state (boot..WiFi time-out)"},
  {"tel_config_build",        sc_tel_config_build,     "CONFIG_DATA grammar + BUILD, EV:BOOT BUILD, MD5 read once with outputs safe, unknown = 00000000"},
  {"tel_sd_priority",         sc_tel_sd_priority,      "SD queue full: EVENT rows keep 7 slots, the last 4 only trip/E-STOP/ACK/BOOT; drops counted, SD=-, sdstatus"},
  {"tel_refuse_flood",        sc_tel_refuse_flood,     "refusal SD rows: first per reason+keyword per second + one REPEAT row; estop row always written"},
  {"tel_sd_remount",          sc_tel_sd_remount,       "SD write failures -> unmount, re-mount every 10 s, resume (same/new card), SD=- meanwhile"},
  {"tel_sd_swap",             sc_tel_sd_swap,          "re-mount: own file continued; another card (same-named old file / every name used) -> new file / separator + header"},
  {"tel_logidx",              sc_tel_logidx,           "log index in NVS: survives reboots, skips existing files, gaps, wrap, full, no full scan"},
  {"tel_estop_rows",          sc_tel_estop_rows,       "E-stop / all-off SD rows: cause + outputs before the cut; EV row before the ERR row"},
  {"tel_event_rows",          sc_tel_event_rows,       "trip, refusal, boot and ack SD EVENT rows; long event text keeps 15 columns"},
  {"tel_wifi_timeout",        sc_tel_wifi_timeout,     "WIFI=CONNECTING ends after 20 s: one line, WIFI=OFF, driver retries stopped"},
  {"tel_no_string",           sc_tel_no_string,        "no String objects built in 5 s of telemetry/SD/trip work (idle and running)"},
  {"tel_help_cfg",            sc_tel_help_cfg,         "help/showcfg cover the command set and setup; help burst never blocks the loop"},
  {"tel_cfg_repair",          sc_tel_cfg_repair,       "config repaired at NVS load written back once; clean config not rewritten"},
  {"cmd_csum_expiry",         sc_cmd_csum_expiry,      "checksum mode on with a valid CRC, off 5000 ms after the last one; wrong CRC does not extend it"},
  {"cmd_stop_plain",          sc_cmd_stop_plain,       "every STOP command accepted without CRC in checksum mode (case/space tolerant)"},
  {"cmd_stop_bad_crc",        sc_cmd_stop_bad_crc,     "STOP commands with a wrong/mangled CRC accepted"},
  {"cmd_nonstop_bad_crc",     sc_cmd_nonstop_bad_crc,  "non-STOP lines with a wrong CRC dropped; '#'+non-hex parsed strictly"},
  {"cmd_rx_limits",           sc_cmd_rx_limits,        "255-char limit, overflow drop, 250 ms partial line, CR LF, non-printable bytes, hb silent"},
  {"cmd_rx_rescue",           sc_cmd_rx_rescue,        "control byte in a line: the STOP after the last one (else before the first) runs once, CRC-valid glitch line runs"},
  {"cmd_link_fuel",           sc_cmd_link_fuel,        "hb arms; hb/CRC lines feed; loss with fuel on -> ERR:E04 + latch + EV:LINK|DISARMED"},
  {"cmd_link_idle",           sc_cmd_link_idle,        "loss with nothing on -> only a disarm; starter alone -> E04, starter kept"},
  {"cmd_link_timeout",        sc_cmd_link_timeout,     "set linktimeout range, 0 disables, custom timeout, NVS 'linkto'"},
  {"cmd_refusals",            sc_cmd_refusals,         "ENGINE_LIVE / TRIP_LATCHED / ESTOP_HOLD / EGT_INVALID / ENGINE_HOT / RANGE exact replies"},
  {"cmd_deferred_nvs",        sc_cmd_deferred_nvs,     "limit setters while live: RAM at once, NVS after not live, max 1 write/s"},
  {"cmd_cfg_garbage",         sc_cmd_cfg_garbage,      "NaN/garbage in NVS and in /ECUCFG.TXT -> defaults + notices"},
  {"cmd_sd_config",           sc_cmd_sd_config,        "pump=/start= in /ECUCFG.TXT never move an output; boot never imports the file"},
  {"cmd_wifi_secret",         sc_cmd_wifi_secret,      "WiFi password masked in every echo, absent from output, SD log and SD export"},
  {"cmd_case",                sc_cmd_case,             "mixed-case SSID/password/OTA URL survive (RAM, NVS, export, import)"},
  {"cmd_esccal",              sc_cmd_esccal,           "esccal: 2000 us <= 5 s then 1000 us, guards, every STOP cancels, refusals"},
  {"cmd_stale_rx",            sc_cmd_stale_rx,         "lines buffered during a block > 300 ms dropped as stale, STOP/hb still run"},
  {"cmd_getcfg_boot",         sc_cmd_getcfg_boot,      "getcfg CONFIG_DATA exact line in one write; RX buffer 1024; WiFi.persistent(false)"},
  {"cmd_wrap",                sc_cmd_wrap,             "millis() wrap: checksum mode, link watchdog, esccal hold, NVS save gap"},
  {"ota_check_answers",       sc_ota_check_answers,    "ota check: 304/200+MD5/no MD5/30x/text/404/-1... -> EV:OTA_*, only new firmware is pending"},
  {"ota_https_verified",      sc_ota_https_verified,   "https via CA bundle (never setInsecure), time-outs, no redirects, client lifetime; http warns; bad URL"},
  {"ota_url_typo",            sc_ota_url_typo,         "old repository default URLs from NVS / file -> empty with one notice; empty URL: no auto check, NO_URL"},
  {"ota_update",              sc_ota_update,           "ota confirm: success reboots; every failure keeps the firmware with one EV:OTA_ERR|<reason>"},
  {"ota_update_unverified",   sc_ota_update_unverified, "confirm after an unverified check; Updater errors -> NETWORK/FLASH/TOO_BIG/NOT_FIRMWARE; checked MD5 enforced"},
  {"ota_stall",               sc_ota_stall,            "download whose connection goes silent: NETWORK within ~2 min (http) / ~30 s (https)"},
  {"ota_refusals",            sc_ota_refusals,         "check/confirm refused while live; confirm refused EGT invalid/hot unless force"},
  {"ota_auto_check",          sc_ota_auto_check,       "automatic check once per boot: only stopped, EGT valid <= 100 C, after power-on/software reset; no x-MD5 -> NO_MD5"},
  {"wifi_connect",            sc_wifi_connect,         "connected line on every association; driver retries off after the connect time-out"},
  {"wifi_scan",               sc_wifi_scan,            "WIFISCAN: SSID bytes % | , control and non-ASCII as %XX, one write, capped, NONE"},
  {"ota_pending_window",      sc_ota_pending_window,   "30 s confirm window (also across the millis wrap), URL change / ota cancel"},
  {"ota_block_wdt",           sc_ota_block_wdt,        "12 s check / 20 s download: no TWDT trip, stale lines dropped, STOP runs"},
  {"egt_boot",                sc_egt_boot,             "EGT pins set up before the first frame, frames >= 100 ms apart, first valid EGT <= 0.5 s; DO open at boot"},
  {"egt_frames",              sc_egt_frames,           "exact MAX31855 words (each fault bit, 0/~0, reserved, flag mismatch, 2047.75, ranges) -> EGT=ERR(..), no numbers"},
  {"egt_e02_ramp",            sc_egt_e02_ramp,         "E02 <= 360 ms after the true EGT crosses egtmax; projection trips before 740; report, latch"},
  {"egt_e02_alternating",     sc_egt_e02_alternating,  "every 2nd frame 250 C low: E02 still <= 720 ms after the crossing (2 of 3)"},
  {"egt_glitch",              sc_egt_glitch,           "plausible / bit-shifted / over-range glitches beside faults, glitch after a burst: no trip"},
  {"egt_e03",                 sc_egt_e03,              "EGT invalid with fuel on -> ERR:E03|EGT_INVALID|FAULT=.. <= 1 s, latch; fuel off / esccal: none; flapping trips"},
  {"egt_e03_unconfirmed",     sc_egt_e03_unconfirmed,  "fuel on, fault bursts between unconfirmed frames -> ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED"},
  {"egt_e03_unconfirmed_purge", sc_egt_e03_unconfirmed_purge, "E03 UNCONFIRMED on a hot engine: EV:A03|EGT=ERR and purge, whatever the last rejected value"},
  {"egt_refusals",            sc_egt_refusals,         "valve1/valve2/pump refused EGT_INVALID while invalid, accepted once valid"},
  {"egt_estop_purge",         sc_egt_estop_purge,      "estop with EGT invalid (DO open): fail-closed purge, COOL_TIMEOUT at 60 s"},
  {"egt_pegt_100",            sc_egt_pegt_100,         "projection over PEGT_MAX below 100 C does not trip; above 100 C it does"},
  {"egt_noise",               sc_egt_noise,            "+-0.5 C noise, fuel on, 1 h each: EGT 799.25 (egtmax 800), PEGT_MAX - 8 C, - 10 C: no trip"},
  {"rpm_lock0",               sc_rpm_lock0,            "rpmreset / loadcfg / rpmedge / dropouts 300+1000 ms at 60k and 120k: VALID again <= 0.5 s, no trip"},
  {"rpm_e06_limits",          sc_rpm_e06_limits,       "ERR:E06|RPM=..|LIMIT=.. at limits 60k/152k/160k/250k, ppr 1+2; none at 97 %"},
  {"rpm_e06_fuel_only",       sc_rpm_e06_fuel_only,    "starter only at 1.5 x limit: no E06; fuel on -> E06"},
  {"rpm_unplugged",           sc_rpm_unplugged,        "sensor unplugged at 80k (qualified): STALE, NONE, ERR:E07 after 1.5 s"},
  {"rpm_never_qualified",     sc_rpm_never_qualified,  "never qualified: EV:W07 every 5 s, no trip; trusted 20k: no W07"},
  {"rpm_rest_noise",          sc_rpm_rest_noise,       "random glitches 1k..4k edges/s at rest (and with fuel): never OK, RPM 0, no E06"},
  {"rpm_crank",               sc_rpm_crank,            "starter cranking 5k..18k within 2 %, trusted, ppr 1+2"},
  {"rpm_telemetry_truth",     sc_rpm_telemetry_truth,  "every SIG=OK frame within 3 % of the truth; SD CSV rpm/fRpm/sig/trip columns"},
  {"rpm_micros_wrap",         sc_rpm_micros_wrap,      "micros() wrap during a steady 80k run: no glitch"},
  {"rpm_micros_wrap_still",   sc_rpm_micros_wrap_still,"micros() wrap at standstill: no ghost RPM"},
  {"rpm_rpmfilter_clamp",     sc_rpm_rpmfilter_clamp,  "set rpmfilter 20..250, limit/ppr clamp + notice, CONFIG_DATA effective, showcfg"},
  {"rpm_rpmdetail",           sc_rpm_rpmdetail,        "rpmdetail line + on/off, rpmreset, rpmcal no-op, rpmlearn removed, help"},
  {"rpm_tone_rest",           sc_rpm_tone_rest,        "2.6 kHz tone at rest: UNTRUSTED, NO_ROTATION, W08 rate limits, W07, never qualified"},
  {"rpm_tone_e06",            sc_rpm_tone_e06,         "2.8 kHz tone (168k) with fuel -> ERR:E06"},
  {"rpm_tone_recorded",       sc_rpm_tone_recorded,    "recorded bench interference: at rest never trusted + W08; with fuel E06 above the limit; SD row RNOISE"},
  {"rpm_asym_ppr2",           sc_rpm_asym_ppr2,        "asymmetric ppr-2 train: AMBIG, SIG=LOST, RPM=0; E06 at the true limit"},
  {"rpm_chatter",             sc_rpm_chatter,          "comparator chatter ppr 1: CHATTER, VALID, RNOISE=WARN"},
  {"rpm_duty10",              sc_rpm_duty10,           "duty 10 % ramp into over-speed on a qualified engine: E06 or E07, never unprotected"},
  {"rpm_pulse_loss",          sc_rpm_pulse_loss,       "30 % random pulse loss at 100k (qualified): no false E07"},
  {"rpm_storm",               sc_rpm_storm,            "80 kHz noise bursts at rest: storm guard, loop period bounded, never OK"},
  {"rpm_reboot_at_speed",     sc_rpm_reboot_at_speed,  "boot with the shaft at 100k: UNTRUSTED, W08, NO_ROTATION, W07; E06 at the limit"},
  {"rpm_esccal",              sc_rpm_esccal,           "esccal with the shaft over the limit: no E06/E07/W07/W08; control with fuel trips"},
  {"rpm_trip2",               sc_rpm_trip2,            "second trip code while latched: EV:TRIP2|E04 once + SD row, no side effects, TRIP= kept"},
  {"rpm_a5",                  sc_rpm_a5,               "A5 NO_ROTATION refusals (ign on / pump) and the accepted cases"},
  {"rpm_cadence",             sc_rpm_cadence,          "UART model 115200 + rpmdetail + long replies: RPM service <= 10 ms apart, fast-path E06 latency"},
#if ECU_ENABLE_ARDUINO_OTA
  {"ota_arduino_ota",         sc_ota_arduino_ota,      "bench build: set ota on while stopped, handle() only when not live, outputs off during upload"},
#else
  {"ota_no_arduino_ota",      sc_ota_no_arduino_ota,   "default build: no ArduinoOTA/mDNS, 'set ota on|off' -> ERR:REFUSED|DISABLED|set ota"},
#endif
  {"ser_burst",                sc_ser_burst,           "pasted bursts on a running engine: loop never waits for the UART, every line executed or reported"},
  {"ser_deadlines",            sc_ser_deadlines,       "E06 / estop line / button / purge during a burst"},
  {"ser_dash_seq",             sc_ser_dash_seq,        "dashboard sequences never refused BUSY (both availableForWrite models)"},
  {"ser_stop_mixed",           sc_ser_stop_mixed,      "floods of different STOP lines: outputs off after the first line, no E05/E04, loop pass <= 60 ms"},
  {"ser_stop_lines",           sc_ser_stop_lines,      "STOP lines: outputs switched before anything is printed, echo after, coalesced, quiet drop count"},
};
struct Exp { const char* name; void (*fn)(); };
static const Exp experiments[] = {
  {"sizes", exp_rpm_sizes},
  {"unplug", exp_rpm_unplug},
  {"crank", exp_rpm_crank},
  {"asym", exp_rpm_asym},
};

static int runOne(const Scenario& s) {
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    if (getenv("SIM_UART_ALL")) simTxUsPerByte = 1e6 / 11520.0;   // every scenario with the UART model (115200 baud)
    s.fn();
    // every scenario: the firmware's MAX31855 reads kept the protocol (32 clocks, mode 0, >= 100 ms apart, idle state)
    CHECK(simEgtViolations == 0, "MAX31855 protocol: %u violations, first: %s", simEgtViolations, simEgtViolationText.c_str());
    CHECK(simPanicked || simEgtIdleOk(), "MAX31855 pins idle (CS high, SCK low) between frames");
    // every scenario: RPM ISR/loop share the spinlock correctly, the interrupt is attached once with CHANGE on GPIO33
    CHECK(simMuxViolations == 0, "RPM spinlock: %d violations", simMuxViolations);
    CHECK(rpmIsrPtr == nullptr || (simRpmIrqMode == CHANGE && simRpmAttachCalls == 1 && simRpmAttachPin == PIN_RPM),
          "RPM interrupt attached once with CHANGE on GPIO33 (mode %d, %d calls)", simRpmIrqMode, simRpmAttachCalls);
    fflush(stdout);
    _exit(failures ? 1 : 0);
  }
  int stt = 0; waitpid(pid, &stt, 0);
  bool ok = WIFEXITED(stt) && WEXITSTATUS(stt) == 0;
  printf("%s  %-24s %s\n", ok ? "PASS" : "FAIL", s.name, s.what);
  if (!ok && !WIFEXITED(stt)) printf("      (crashed, signal %d)\n", WTERMSIG(stt));
  fflush(stdout);
  return ok ? 0 : 1;
}

int main(int argc, char** argv) {
  std::string a1 = argc > 1 ? argv[1] : "";
  if (a1 == "exp") {
    std::string w = argc > 2 ? argv[2] : "";
    for (auto& e : experiments) if (w == e.name) { verbose = true; e.fn(); return 0; }
    printf("usage: harness exp sizes | unplug | crank | asym\n");
    return 2;
  }
  if (a1 == "list") { for (auto& s : scenarios) printf("%-24s %s\n", s.name, s.what); return 0; }
  int bad = 0, n = 0;
  for (auto& s : scenarios) {
    if (!a1.empty() && a1 != s.name) continue;
    if (!a1.empty()) verbose = getenv("QUIET") == nullptr;
    bad += runOne(s); n++;
  }
  if (!n) { printf("unknown scenario '%s' (try: harness list)\n", a1.c_str()); return 2; }
  printf("%d/%d scenarios passed\n", n - bad, n);
  return bad ? 1 : 0;
}
