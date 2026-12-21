#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <math.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#if __has_include(<esp_arduino_version.h>)
  #include <esp_arduino_version.h>
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
  #define ESP_ARDUINO_VERSION_MAJOR 2
#endif
#include "EgtGuard.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "esp_rom_gpio.h"

// Single firmware version marker (VER= in telemetry, EV:BOOT)
#define ECU_FW_VERSION "8.1"
char buildId[9] = "00000000";   // BUILD=: first 8 hex chars of the running image MD5 (set in setup(); zeros = unknown)

// 1 = disable the brown-out detector (old behaviour). Default 0: a supply sag resets the chip cleanly (outputs float low).
#ifndef ECU_DISABLE_BROWNOUT
  #define ECU_DISABLE_BROWNOUT 0
#endif

// 1 = ArduinoOTA network upload (UDP 3232 + mDNS) for bench use, started only by "set ota on" while nothing runs.
// Default 0: no OTA listener and no mDNS at all; firmware updates go through the HTTP(S) check/confirm flow.
#ifndef ECU_ENABLE_ARDUINO_OTA
  #define ECU_ENABLE_ARDUINO_OTA 0
#endif
#if ECU_ENABLE_ARDUINO_OTA
  #ifndef ECU_OTA_PASSWORD
    #error "ECU_ENABLE_ARDUINO_OTA needs ECU_OTA_PASSWORD (at least 8 characters)"
  #endif
  #include <ArduinoOTA.h>
#endif

// Forward declarations
extern char otaUrl[192];
extern SemaphoreHandle_t sdMutex;
void allOff(const char* cause);
bool sendWebStatus();
bool sdLogEvent(const char* evt);
void applyOutputs();
void tripEngine(uint8_t code, const char* detail, const char* sdMore = "");
bool fuelOn();
bool tripFuelOn();
bool engineLive();
bool parseFloatStrict(const char* s, float& out);
bool parseIntStrict(const char* s, long& out);
void validateConfig(const char* src);
void sendWebConfig();
void refuse(const char* reason, const char* kw);

// ---------------- Pins ----------------
#define PIN_EGT_CLK    18
#define PIN_EGT_CS      5
#define PIN_EGT_DO     19
#define PIN_RPM        33
#define PIN_ESC_PUMP   26
#define PIN_ESC_START  25
#define PIN_VALVE_1    17
#define PIN_VALVE_2    16
#define PIN_IGN        32
#define PIN_SD_CS      13
#define PIN_SD_SCK     14
#define PIN_SD_MOSI    23
#define PIN_SD_MISO    27
#define PIN_LED         2  // Status LED (Onboard NodeMCU-32S)
#define PIN_BUTTON     22  // User Button
#define PIN_RC_1       34  // RC Input 1
#define PIN_RC_2       35  // RC Input 2

static const bool IGN_ACTIVE_HIGH   = true;
static const bool VALVE_ACTIVE_HIGH = true;

// ---------------- Safety Limits Config ----------------
float pegtLimit = 740.0f;       // PEGT 3s forecast limit (°C)
float egtMaxLimit = 800.0f;     // Direct EGT max limit (°C)
float maxRpmLimit = 160000.0f;  // Maximum RPM safety threshold

// ---------------- ESC PWM (raw LEDC) ----------------
static const int ESC_SAFE_US = 1000;   
static const int ESC_MIN_US  = 1000;   
static const int ESC_MAX_US  = 2000;   
static const int ESC_ARM_US  = 1000;    
static const int ESC_PWM_FREQ_HZ  = 50;
static const int ESC_PWM_RES_BITS = 16;
static const int LEDC_CH_PUMP  = 0;    
static const int LEDC_CH_START = 1;

double escPumpPeriodUs  = 20000.0;
double escStartPeriodUs = 20000.0;

// Forward declarations
void handleCommand(String cmd);

double escAttach(uint8_t pin, int legacyChannel) {
  double actualHz;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)legacyChannel;
  ledcAttach(pin, ESC_PWM_FREQ_HZ, ESC_PWM_RES_BITS);
  actualHz = ledcReadFreq(pin);
#else
  ledcSetup(legacyChannel, ESC_PWM_FREQ_HZ, ESC_PWM_RES_BITS);
  ledcAttachPin(pin, legacyChannel);
  actualHz = ledcReadFreq(legacyChannel);
#endif
  return (actualHz > 0.0) ? (1000000.0 / actualHz) : (1000000.0 / ESC_PWM_FREQ_HZ);
}

void escWriteUs(uint8_t pin, int legacyChannel, int us, double periodUs) {
  const uint32_t maxDuty = (1UL << ESC_PWM_RES_BITS) - 1;
  double dutyRatio = (double)us / periodUs;
  uint32_t duty = (uint32_t)(dutyRatio * (double)maxDuty + 0.5);
  if (duty > maxDuty) duty = maxDuty;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(pin, duty);
#else
  (void)pin;
  ledcWrite(legacyChannel, duty);
#endif
}

// ---------------- RPM measurement (RpmV2.h) ----------------
// CHANGE-edge run-length debouncer in the ISR, validated period in the loop, E06 over-speed / E07 RPM loss latches.
// The ISR and the loop share one spinlock; the storm guard masks the GPIO interrupt from the loop task only.
static portMUX_TYPE rpmMux = portMUX_INITIALIZER_UNLOCKED;
#define RPMV2_ENTER_CRITICAL() portENTER_CRITICAL(&rpmMux)
#define RPMV2_EXIT_CRITICAL()  portEXIT_CRITICAL(&rpmMux)
#define RPMV2_IRQ_DISABLE()    gpio_intr_disable((gpio_num_t)PIN_RPM)
#define RPMV2_IRQ_ENABLE()     gpio_intr_enable((gpio_num_t)PIN_RPM)
#include "RpmV2.h"
static RpmV2 rpmV2;
static_assert(PIN_RPM >= 32 && PIN_RPM <= 39, "rpmIsr reads GPIO_IN1_REG");

// Level from the input register, time from esp_timer (micros()/digitalRead are not in IRAM). No float, no flash data.
void IRAM_ATTR rpmIsr() {
  const bool level = (REG_READ(GPIO_IN1_REG) >> (PIN_RPM - 32)) & 1u;
  const uint32_t t = (uint32_t)esp_timer_get_time();
  portENTER_CRITICAL_ISR(&rpmMux);
  rpmV2.onEdge(level, t);
  portEXIT_CRITICAL_ISR(&rpmMux);
}

// Requested debounce floor 20..250 us; the module clamps it to 30 % of the period at 1.15 x maxrpm (CONFIG_DATA shows
// the effective value). Stored values outside the range (old default 450) are clamped on load.
static const uint32_t RPM_FILTER_MIN_US = 20, RPM_FILTER_MAX_US = 250, RPM_FILTER_DEF_US = 40;
uint32_t rpmMinPulseUs = RPM_FILTER_DEF_US;
int rpmEdgeMode = RISING;
uint8_t  pulsesPerRev = 1;
bool     rpmDetailMode = false;

const char* rpmEdgeName() { return (rpmEdgeMode == FALLING) ? "FALLING" : "RISING"; }
static long rpmL(float v) { return v > 0.0f ? (long)(v + 0.5f) : 0L; }

// Config -> module. A ppr/edge change resets the measurement and the module latches: only reachable while the engine
// is not live (set ppr/rpmedge and loadcfg are refused live). Limit/filter changes keep the measurement.
void rpmApplyConfig() {
  const bool wasClamped = rpmV2.minPulseClamped();
  const uint32_t wasUs = rpmV2.minPulseUs(), wasReq = rpmV2.requestedMinPulseUs();
  rpmV2.configure(pulsesPerRev, rpmMinPulseUs, maxRpmLimit, rpmEdgeMode != FALLING);
  if (rpmV2.minPulseClamped() && (!wasClamped || wasUs != rpmV2.minPulseUs() || wasReq != rpmV2.requestedMinPulseUs())) {
    Serial.printf("RPM FILTER: requested %lu us clamped to %lu us (limit/ppr)\n",
                  (unsigned long)rpmV2.requestedMinPulseUs(), (unsigned long)rpmV2.minPulseUs());
  }
}

// ---------------- Output state & Ramp Control ----------------
int pumpUs = ESC_SAFE_US, startUs = ESC_SAFE_US;
int startSetUs = 1200, pumpSetUs = 1200;
int startStepUs = 10, pumpStepUs = 10;
bool ignCmd = false, valve1Cmd = false, valve2Cmd = false;

// Ramp Settings
bool pumpRampEnabled = true;
bool starterRampEnabled = true;
float pumpRampDuration = 1.5f;     // 1.5 giây
float starterRampDuration = 1.0f;  // 1.0 giây
float starterRampK = 1.2f;

int pumpTargetUs = ESC_SAFE_US, pumpStartUs = ESC_SAFE_US;
uint32_t pumpRampStartMs = 0;

int startTargetUs = ESC_SAFE_US, startStartUs = ESC_SAFE_US;
uint32_t startRampStartMs = 0;

bool escCalActive = false;
uint32_t escCalStartMs = 0;
static const uint32_t ESC_CAL_MAX_HOLD_MS = 5000;

// ---------------- Hard-safety state ----------------
uint8_t  tripCode = 0;                       // latched trip: 2..7 = E02..E07; cleared only by "ack" (fuel off) or reboot
bool     estopHoldActive = false;            // refuse fuel/ignition for ESTOP_HOLD_MS after any estop/alloff
uint32_t estopHoldStartMs = 0;
static const uint32_t ESTOP_HOLD_MS = 1500;

bool     purgeActive = false;                // automatic cooling purge (starter) after an estop
bool     purgeEgtSeen = false;               // a valid EGT was seen during this purge
bool     purgeCoolTiming = false;
uint32_t purgeStartMs = 0, purgeCoolSinceMs = 0;
static const int      PURGE_STARTER_US = 1300;
static const float    PURGE_COOL_C = 80.0f;
static const uint32_t PURGE_COOL_HOLD_MS = 5000;
static const uint32_t PURGE_MAX_MS = 120000;
static const uint32_t PURGE_MAX_NO_EGT_MS = 60000;
bool outputsEverOn = false;                  // fuel or igniter energised since boot
bool egtSeenHot = false;                     // a valid EGT >= PURGE_COOL_C seen since boot

// Supervisor (esp_timer task, CPU0): cuts fuel/igniter when loop() stops beating while they are on
volatile uint32_t loopBeatMs = 0;
volatile bool supTrip = false;
volatile bool supBtnCut = false;             // the supervisor cut fuel/igniter on a button press; loop() reports the E-STOP
static int8_t supBtnLow = -1;                // supervisor: consecutive LOW button samples (-1: LOW since boot, wait for HIGH)
volatile bool supBtnHigh = false;            // supervisor: a HIGH button sample since its last button cut (released)
volatile uint32_t supBtnCutMs = 0;           // millis() of the supervisor's button cut
volatile uint32_t supStallMs = 0;            // loop beat age when the supervisor cut
static const uint32_t SUP_PERIOD_US = 50000;
static const uint32_t SUP_STALL_MS = 800;
static const uint32_t LOOP_WDT_MS = 8000;    // task WDT backstop on the loop task only
uint32_t loopMaxMs = 0;                      // longest loop period since the last periodic WEB_DATA
bool loopWdtOn = false;                      // loop task subscribed to the task WDT (end of setup)

// Long blocking calls (HTTP check / OTA flash) run with the loop task unsubscribed from the task WDT;
// the supervisor still cuts fuel if they stall while fuel is on.
struct LoopWdtPause {
  bool paused;
  LoopWdtPause() : paused(loopWdtOn) { if (paused) disableLoopWDT(); }
  ~LoopWdtPause() { if (paused) enableLoopWDT(); }
};

bool fuelOn() {
  return pumpUs > ESC_SAFE_US || pumpTargetUs > ESC_SAFE_US || valve1Cmd || valve2Cmd;
}
// "Fuel on" for the trip/warning evaluators: ESC calibration runs the pump ESC with the valves closed, so it does not
// count. E02 keeps fuelOn().
bool tripFuelOn() {
  return fuelOn() && !escCalActive;
}
bool engineLive() {
  return fuelOn() || ignCmd || startUs > ESC_SAFE_US || startTargetUs > ESC_SAFE_US || escCalActive;
}
bool estopHoldNow() {
  if (estopHoldActive && millis() - estopHoldStartMs >= ESTOP_HOLD_MS) estopHoldActive = false;
  return estopHoldActive;
}

// ---------------- Link watchdog (dashboard heartbeat) ----------------
// Armed by the first "hb"; fed by "hb" and every CRC-valid line. On timeout: estop + E04 if anything runs, then disarm.
uint32_t linkTimeoutMs = 3000;               // 0 = off; NVS key "linkto"
bool     linkArmed = false;
uint32_t linkLastMs = 0;

const char* linkStateName() { return linkTimeoutMs == 0 ? "OFF" : (linkArmed ? "ARMED" : "IDLE"); }

void linkDisarm() {
  linkArmed = false;
  Serial.println("EV:LINK|DISARMED");
  sdLogEvent("EV:LINK|DISARMED");
}

void linkHeartbeat() {
  linkLastMs = millis();
  if (!linkArmed && linkTimeoutMs > 0) {
    linkArmed = true;
    Serial.println("EV:LINK|ARMED");
    sdLogEvent("EV:LINK|ARMED");
  }
}

void updateLink() {
  if (!linkArmed) return;
  if (linkTimeoutMs == 0) { linkDisarm(); return; }
  uint32_t age = millis() - linkLastMs;
  if (age < linkTimeoutMs) return;
  if (fuelOn() || ignCmd || startUs > ESC_SAFE_US) {
    char d[40];
    snprintf(d, sizeof(d), "LINK_LOST|MS=%lu", (unsigned long)age);
    tripEngine(4, d);
  }
  linkDisarm();
}

// ---------------- Deferred NVS save ----------------
// Setters change RAM at once; the flash write (stalls both cores) waits until the engine is not live, max once per second.
bool cfgDirty = false;
bool nvsSavedOnce = false;
uint32_t lastNvsSaveMs = 0;
static const uint32_t NVS_MIN_SAVE_GAP_MS = 1000;

void configChanged(const char* src) { validateConfig(src); cfgDirty = true; }

// 1. HÀM BƠM NHIÊN LIỆU: S-Curve (Smoothstep) 3x^2 - 2x^3
float CalculatePumpSymmetricRamp(float current_time, float ramp_duration, float p_start, float p_target) {
    if (current_time <= 0.0f) return p_start;
    if (current_time >= ramp_duration) return p_target;
    float x = current_time / ramp_duration;
    float s_curve = (3.0f * x * x) - (2.0f * x * x * x);
    return p_start + (p_target - p_start) * s_curve;
}

// 2. HÀM MÔ-TƠ ĐỀ: Gia tốc Mũ (Exponential Ramp Up)
float CalculateStarterRampUp(float current_time, float ramp_duration, float s_min, float s_max, float k) {
    if (current_time <= 0.0f) return s_min;
    if (current_time >= ramp_duration) return s_max;
    float exp_factor = 1.0f - expf(-k * current_time);
    float max_factor = 1.0f - expf(-k * ramp_duration);
    if (max_factor < 1e-6f) return s_max;
    float normalized_factor = exp_factor / max_factor;
    return s_min + (s_max - s_min) * normalized_factor;
}

void setPumpTargetUs(int targetUs) {
  targetUs = constrain(targetUs, ESC_MIN_US, ESC_MAX_US);
  if (targetUs != pumpTargetUs) {
    pumpStartUs = pumpUs;
    pumpTargetUs = targetUs;
    pumpRampStartMs = millis();
  }
}

void setStartTargetUs(int targetUs) {
  targetUs = constrain(targetUs, ESC_MIN_US, ESC_MAX_US);
  if (targetUs != startTargetUs) {
    startStartUs = startUs;
    startTargetUs = targetUs;
    startRampStartMs = millis();
  }
}

void updateRamps() {
  if (escCalActive) return;   // ESC calibration holds both ESCs at a fixed value (updateEscCal)
  uint32_t now = millis();

  // BƠM RAMP (S-Curve)
  if (pumpRampEnabled && pumpUs != pumpTargetUs) {
    float elapsedS = (float)(now - pumpRampStartMs) / 1000.0f;
    if (elapsedS >= pumpRampDuration) {
      pumpUs = pumpTargetUs;
    } else {
      pumpUs = (int)roundf(CalculatePumpSymmetricRamp(elapsedS, pumpRampDuration, (float)pumpStartUs, (float)pumpTargetUs));
    }
  } else if (!pumpRampEnabled) {
    pumpUs = pumpTargetUs;
  }

  // ĐỀ RAMP (Exponential)
  if (starterRampEnabled && startUs != startTargetUs) {
    float elapsedS = (float)(now - startRampStartMs) / 1000.0f;
    if (elapsedS >= starterRampDuration) {
      startUs = startTargetUs;
    } else {
      startUs = (int)roundf(CalculateStarterRampUp(elapsedS, starterRampDuration, (float)startStartUs, (float)startTargetUs, starterRampK));
    }
  } else if (!starterRampEnabled) {
    startUs = startTargetUs;
  }
}

// ---------------- Serial RX framing ----------------
// One command per line ('\n', '\r' ignored), printable ASCII, max 255 chars, optional "#HH" CRC-8 suffix.
// Checksum mode (plain non-STOP lines dropped) lasts 5 s after the last line with a valid CRC.
// STOP commands are accepted with a wrong/missing CRC and are never dropped as stale.
static const uint16_t RX_MAX_LINE = 255;
static const uint32_t RX_PARTIAL_MS = 250;      // partial line without new bytes for this long is discarded
static const uint32_t RX_CSUM_MODE_MS = 5000;
static const uint32_t RX_STALE_GAP_MS = 300;    // lines buffered while the loop was blocked longer are stale
static char rxBuf[RX_MAX_LINE + 1];
static uint16_t rxLen = 0;
static bool rxOverflow = false;     // line longer than RX_MAX_LINE: dropped whole
static bool rxSawCtl = false;       // line contained a non-printable byte
static bool rxLineStale = false;    // line has bytes that arrived during a blocking operation
static char rxSeg[24];              // text after the last non-printable byte (STOP rescue)
static uint8_t rxSegLen = 0;
static bool rxSegOver = false;
static uint16_t rxFirstLen = 0;     // text length before the first non-printable byte (second STOP rescue)
static uint32_t rxLastByteMs = 0, rxLastPollMs = 0;
static int rxStaleBytes = 0;        // pending UART bytes that arrived during a blocking operation
static bool csSeen = false;         // checksum mode: a valid CRC line was seen at csLastMs
static uint32_t csLastMs = 0;
bool cmdWasUnknown = false;         // set by handleCommand()

// Serial output never blocks the loop (core 3.3.11: TX ring 4096 B, every write call costs a 20 B event item plus 8 B
// per data item; availableForWrite() reports at most 2020 B while the queued data wraps around the end of the ring).
// Non-essential output (echo, replies, WEB_DATA, status, help, detail) is written only when it leaves TX_ESS_RESERVE free
// for ERR:/EV: lines, which are never dropped (one write each; a pass of different STOP lines prints one EV line per
// line, so an abnormal flood of them can fill the ring and make a pass wait - bounded by RX_LINES_PER_PASS).
// A non-STOP line is executed only with RX_EXEC_RESERVE free: echo (<= ~300 B) + largest reply except help (showcfg
// <= ~800 B) + TX_ESS_RESERVE; otherwise it is not executed (ERR:REFUSED|BUSY for the first of an episode, one
// EV:RX_BUSY|DROPPED=<n> when room returns). STOP lines always run, outputs first.
static const int TX_ESS_RESERVE = 384;
static const int RX_EXEC_RESERVE = 1536;
static_assert(TX_ESS_RESERVE <= 1900 && RX_EXEC_RESERVE <= 1900, "reserve above what availableForWrite() reports in the wrapped state");
static const uint8_t RX_LINES_PER_PASS = 8;   // executed lines per loop pass; the rest waits in the 1 kB RX ring
static uint32_t rxBusyEpisode = 0, rxBusyTotal = 0, rxQuietDrops = 0;
static int txMinFree = 4096;                  // lowest availableForWrite() seen at the gate (status txmin=)
static uint8_t rxPassLines = 0;
static const char* rxPassStop = NULL;         // STOP command run last in this pass (identical repeats coalesced)
bool txRoom(size_t n) { return Serial.availableForWrite() >= (int)n + TX_ESS_RESERVE; }
#define TX_LIT(s) Serial.write((const uint8_t*)(s), sizeof(s) - 1)   // string literal (with its CR LF), one write

static const char* const STOP_CMDS[] = {"estop", "coolstop", "alloff", "stop", "off", "shutdown", "pump off", "ign off",
                                        "valve1 off", "valve2 off", "starter off", "esccal cancel", "esccal off"};

// CRC-8 (polynomial 0x07) - industry standard error detection
uint8_t crc8(const char* data, unsigned int len) {
  uint8_t crc = 0;
  for (unsigned int i = 0; i < len; i++) {
    crc ^= (uint8_t)data[i];
    for (int j = 0; j < 8; j++) {
      if (crc & 0x80) crc = (crc << 1) ^ 0x07;
      else crc = crc << 1;
    }
  }
  return crc;
}

bool checksumModeActive() { return csSeen && millis() - csLastMs < RX_CSUM_MODE_MS; }

// Canonical STOP command matching s[0..n) (trimmed, lower case, runs of spaces collapsed), or NULL
const char* stopCommand(const char* s, size_t n) {
  char t[16]; size_t k = 0; bool sp = false;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == ' ') { sp = (k > 0); continue; }
    if (sp) { if (k >= sizeof(t) - 1) return NULL; t[k++] = ' '; sp = false; }
    if (k >= sizeof(t) - 1) return NULL;
    t[k++] = (char)tolower((unsigned char)c);
  }
  t[k] = '\0';
  for (const char* sc : STOP_CMDS) if (strcmp(t, sc) == 0) return sc;
  return NULL;
}
bool isStopText(const char* s, size_t n) { return stopCommand(s, n) != NULL; }

static bool isHbText(const char* s, size_t n) {
  while (n && *s == ' ') { s++; n--; }
  while (n && s[n - 1] == ' ') n--;
  return n == 2 && (s[0] | 0x20) == 'h' && (s[1] | 0x20) == 'b';
}

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// prefix + line in one write; a WiFi password ("wifi <ssid> <password>") is printed as "****".
// needRoom: written only when it leaves the ERR:/EV: reserve free (returns false if not written).
static bool rxEcho(const char* prefix, const char* s, size_t n, bool needRoom = false) {
  const size_t pl = strlen(prefix);
  if (needRoom && !txRoom(pl + n + 2)) return false;
  char buf[24 + RX_MAX_LINE + 8];
  char* out = buf + pl;
  memcpy(buf, prefix, pl);
  size_t m = n < RX_MAX_LINE ? n : RX_MAX_LINE;
  memcpy(out, s, m); out[m] = '\0';
  for (size_t i = 0; i + 5 <= m; i++) {
    if (i > 0 && out[i - 1] != ' ') continue;
    if ((out[i] | 0x20) != 'w' || (out[i + 1] | 0x20) != 'i' || (out[i + 2] | 0x20) != 'f' || (out[i + 3] | 0x20) != 'i' || out[i + 4] != ' ') continue;
    size_t j = i + 5;
    while (j < m && out[j] == ' ') j++;
    bool unterminated = false;
    if (j < m && out[j] == '"') {
      size_t q = j + 1;
      while (q < m && out[q] != '"') q++;
      if (q < m) j = q + 1; else { j++; unterminated = true; }
    } else {
      while (j < m && out[j] != ' ') j++;
    }
    size_t k = j;
    while (k < m && out[k] == ' ') k++;
    if (k < m || unterminated) { memcpy(out + j, " ****", 6); m = j + 5; }
    break;
  }
  memcpy(out + m, "\r\n", 2);
  Serial.write((const uint8_t*)buf, pl + m + 2);
  return true;
}

// "pump <us>" that does not raise the pump target lowers fuel: it runs even while TX is busy (its output only with room)
static bool fuelCutText(const char* s) {
  while (*s == ' ') s++;
  if (strncasecmp(s, "pump ", 5) != 0) return false;
  s += 5;
  while (*s == ' ') s++;
  char a[12]; size_t k = 0;
  while (k < sizeof(a) - 1 && s[k] && s[k] != ' ') { a[k] = s[k]; k++; }
  a[k] = '\0';
  long v;
  return parseIntStrict(a, v) && v >= ESC_MIN_US && v <= pumpTargetUs;
}

// STALE / NOISE drop echo; while TX is busy only counted (one summary when room returns)
static void rxDropEcho(const char* prefix, const char* s, size_t n) { if (!rxEcho(prefix, s, n, true)) rxQuietDrops++; }

// Non-STOP line not executed (TX busy): counted; the first of an episode is refused by its first word
static void rxBusyDrop(const char* s, size_t n) {
  rxBusyTotal++;
  if (rxBusyEpisode++) return;
  char w[17]; size_t k = 0;
  while (n && *s == ' ') { s++; n--; }
  for (; k < n && k < sizeof(w) - 1 && s[k] != ' ' && s[k] != '#'; k++) w[k] = (char)tolower((unsigned char)s[k]);
  w[k] = '\0';
  refuse("BUSY", w);
}

// One complete line. stopOnly: execute only a STOP command (rescue path). Returns true if a known command ran.
static bool rxDispatch(char* s, size_t n, bool stale, bool stopOnly) {
  int hash = -1;
  for (size_t i = n; i-- > 0;) if (s[i] == '#') { hash = (int)i; break; }
  bool hasCrc = hash > 0 && n - (size_t)hash == 3 && hexVal(s[hash + 1]) >= 0 && hexVal(s[hash + 2]) >= 0;
  bool crcOk = hasCrc && crc8(s, (unsigned)hash) == (uint8_t)(hexVal(s[hash + 1]) * 16 + hexVal(s[hash + 2]));
  size_t textLen = hasCrc ? (size_t)hash : n;     // command text as sent
  size_t stopLen = hash >= 0 ? (size_t)hash : n;  // the STOP test ignores everything from the last '#'
  const char* stopCmd = stopCommand(s, stopLen);
  bool isStop = (stopCmd != NULL);
  if (crcOk) { csSeen = true; csLastMs = millis(); linkLastMs = csLastMs; }
  bool accepted = crcOk || isStop || (!hasCrc && !checksumModeActive());
  if (isHbText(s, textLen)) {                     // heartbeat: never echoed or logged, link evidence even if stale
    if (accepted && !stopOnly) linkHeartbeat();
    return accepted && !stopOnly;
  }
  if (stopOnly && !isStop) return false;
  if (!accepted) { rxDropEcho("-> [RX NOISE DROPPED]: ", s, n); return false; }
  if (stale && !isStop) { rxDropEcho("-> [RX STALE DROPPED]: ", s, n); return false; }
  size_t cmdLen = crcOk ? textLen : (isStop ? stopLen : n);
  const char* prefix = crcOk ? "-> [RX OK]: " : "-> [RX Received]: ";
  if (isStop) {                                   // always executed, outputs first; echo after the action, if room
    if (stopCmd == rxPassStop) return true;       // identical STOP line in the same pass: already done
    rxPassStop = stopCmd; rxPassLines++;
    handleCommand(String(stopCmd));
    rxEcho(prefix, s, cmdLen, true);
    return true;
  }
  rxPassStop = NULL;
  const int room = Serial.availableForWrite();
  if (room < txMinFree) txMinFree = room;
  s[cmdLen] = '\0';
  const bool cut = fuelCutText(s);
  if (room < RX_EXEC_RESERVE && !cut) { rxBusyDrop(s, cmdLen); return true; }
  rxPassLines++;
  if (!cut) rxEcho(prefix, s, cmdLen);
  handleCommand(String(s));
  if (cut) rxEcho(prefix, s, cmdLen, true);
  return !cmdWasUnknown;
}

static void rxResetLine() { rxLen = 0; rxOverflow = false; rxSawCtl = false; rxLineStale = false; rxSegLen = 0; rxSegOver = false; rxFirstLen = 0; }

// Bytes pending now (and a partial line) arrived while the loop was blocked: only STOP commands may run from them.
void rxMarkStale() {
  rxStaleBytes = Serial.available();
  if (rxLen || rxOverflow || rxSawCtl) rxLineStale = true;
}
// End of setup(): whatever arrived during the boot is stale; polling starts now.
void rxSetupDone() { rxMarkStale(); rxLastPollMs = millis(); }

static void rxLine() {
  uint32_t t0 = millis();
  bool stale = rxLineStale, lineStop = false;
  char pre[24]; size_t preLen = 0;              // text before the first control byte (dispatch may change rxBuf)
  if (rxSawCtl && rxFirstLen && rxFirstLen < sizeof(pre)) { preLen = rxFirstLen; memcpy(pre, rxBuf, preLen); }
  if (rxOverflow) { if (txRoom(26)) TX_LIT("-> [RX OVERFLOW DROPPED]\r\n"); }
  else if (rxLen) {
    size_t sl = rxLen;
    for (size_t i = rxLen; i-- > 0;) if (rxBuf[i] == '#') { sl = i; break; }
    lineStop = isStopText(rxBuf, sl);
    rxDispatch(rxBuf, rxLen, stale, false);
  }
  // A control byte splits the line: a STOP command after the last one runs whatever happened to the text before it
  // (not when the whole line already was a STOP command: one action, one EV line). Otherwise a STOP command before the
  // first control byte runs. At most one STOP per line; text between control bytes is ignored.
  if (!lineStop && rxSawCtl) {
    const bool done = rxSegLen && !rxSegOver && rxDispatch(rxSeg, rxSegLen, stale, true);
    if (!done && preLen) rxDispatch(pre, preLen, stale, true);
  }
  rxResetLine();
  if (millis() - t0 > RX_STALE_GAP_MS) rxStaleBytes = Serial.available();   // buffered while the command blocked
}

void processSerialRx() {
  if (csSeen && millis() - csLastMs >= RX_CSUM_MODE_MS) csSeen = false;   // expired (also keeps it wrap-safe)
  rxPassLines = 0; rxPassStop = NULL;
  if (rxBusyEpisode && Serial.availableForWrite() >= RX_EXEC_RESERVE) {   // room again: report the episode
    char ev[40];
    snprintf(ev, sizeof(ev), "EV:RX_BUSY|DROPPED=%lu", (unsigned long)rxBusyEpisode);
    rxBusyEpisode = 0;
    Serial.println(ev);
    sdLogEvent(ev);
  }
  if (rxQuietDrops && txRoom(72)) {
    char b[80];
    const int k = snprintf(b, sizeof(b), "-> [RX DROPPED] %lu stale/noise lines not shown (serial output busy)\r\n", (unsigned long)rxQuietDrops);
    rxQuietDrops = 0;
    Serial.write((const uint8_t*)b, (size_t)k);
  }
  if (millis() - rxLastPollMs > RX_STALE_GAP_MS) rxMarkStale();
  if ((rxLen || rxOverflow || rxSawCtl) && !Serial.available() && millis() - rxLastByteMs > RX_PARTIAL_MS) rxResetLine();

  while (rxPassLines < RX_LINES_PER_PASS && Serial.available()) {
    int b = Serial.read();
    if (b < 0) break;
    rxLastByteMs = millis();
    if (rxStaleBytes > 0) { rxStaleBytes--; rxLineStale = true; }
    if (b == '\n') { rxLine(); continue; }
    if (b == '\r') continue;
    if (b < 32 || b > 126) { if (!rxSawCtl) rxFirstLen = rxLen; rxSawCtl = true; rxSegLen = 0; rxSegOver = false; continue; }
    if (rxLen < RX_MAX_LINE) rxBuf[rxLen++] = (char)b; else rxOverflow = true;
    if (rxSegLen < sizeof(rxSeg) - 1) rxSeg[rxSegLen++] = (char)b; else rxSegOver = true;
  }
  rxLastPollMs = millis();
}

// ---------------- EGT (MAX31855, bit-banged; frame check / filter / E02 / E03 in EgtGuard.h) ----------------
static const uint32_t EGT_READ_PERIOD_MS = 120;   // >= 100 ms: CS low aborts a running conversion
EgtGuard egtGuard;

// Snapshot of egtGuard for the rest of the firmware. c/gradientCps/cProjected3s are NAN when not valid
// (gradientCps also when no gradient can be computed; cProjected3s is then equal to c).
struct EgtState {
  bool ok = false;
  float c = NAN, gradientCps = NAN, cProjected3s = NAN;
  uint32_t lastReadMs = 0;
} egt;

// No critical section around a read: the chip has no minimum SCK rate, so an interrupt only stretches a clock
// phase; nothing else drives GPIO 5/18/19 and digitalWrite is an atomic W1TS/W1TC write.
static void egtSetClk(bool high) { digitalWrite(PIN_EGT_CLK, high ? HIGH : LOW); }
static void egtSetCs(bool high) { digitalWrite(PIN_EGT_CS, high ? HIGH : LOW); }
static bool egtReadDo() { return digitalRead(PIN_EGT_DO) != LOW; }
static void egtDelayUs(uint32_t us) { delayMicroseconds(us); }

// Before the first read: CS idle high (chip converts), SCK idle low (mode 0), DO pulled up (open line = INVALID).
// The first frame is read one period later, so a conversion restarted here has finished.
void egtPinsInit() {
  pinMode(PIN_EGT_CS, OUTPUT);  digitalWrite(PIN_EGT_CS, HIGH);
  pinMode(PIN_EGT_CLK, OUTPUT); digitalWrite(PIN_EGT_CLK, LOW);
  pinMode(PIN_EGT_DO, INPUT_PULLUP);
  egt.lastReadMs = millis();
}

void egtRefresh() {
  uint32_t nowMs = millis();
  egt.ok = egtGuard.ok(nowMs);
  egt.c = egt.ok ? egtGuard.c() : NAN;
  egt.gradientCps = egt.ok ? egtGuard.gradientCps() : NAN;
  egt.cProjected3s = egt.ok ? egtGuard.projected3s() : NAN;
}

// RPM service: called twice per loop pass (loop start and before the EGT read), so the 10 ms fast over-speed check is
// not held up by the command / telemetry work of the same pass. Trips are consumed here at once, never via telemetry.
static bool rpmE06Was = false, rpmE07Was = false;       // module latches seen (edge detect: one report per latch)
static bool rpmSvcHave = false;
static uint32_t rpmSvcLastUs = 0, rpmSvcGapMaxUs = 0;   // longest gap between two services (rpmdetail, rpmreset clears)
void rpmService() {
  const uint32_t nowUs = micros();
  if (rpmSvcHave && nowUs - rpmSvcLastUs > rpmSvcGapMaxUs) rpmSvcGapMaxUs = nowUs - rpmSvcLastUs;
  rpmSvcHave = true; rpmSvcLastUs = nowUs;
  rpmV2.update(millis(), nowUs, tripFuelOn(), startUs > ESC_SAFE_US);
  const bool e06 = rpmV2.overspeedTrip(), e07 = rpmV2.rpmLostTrip();
  if (e06 && !rpmE06Was) {
    char d[40];
    snprintf(d, sizeof(d), "RPM=%ld|LIMIT=%ld", rpmL(rpmV2.tripRpm()), rpmL(rpmV2.maxRpm()));
    char n[24];                                        // SD row only: was the value trusted (interference or shaft)
    snprintf(n, sizeof(n), "RNOISE=%s", rpmV2.noiseName());
    tripEngine(6, d, n);
  }
  if (e07 && !rpmE07Was) {
    char d[40];
    snprintf(d, sizeof(d), "RPM_LOST|LAST=%ld", rpmL(rpmV2.lastValidRpm()));
    tripEngine(7, d);
  }
  rpmE06Was = e06; rpmE07Was = e07;
  if (rpmV2.takeW07()) { Serial.println("EV:W07|RPM_UNVERIFIED"); sdLogEvent("EV:W07|RPM_UNVERIFIED"); }
  if (rpmV2.takeW08()) {
    char w[40];
    snprintf(w, sizeof(w), "EV:W08|RPM_UNTRUSTED|RPM=%ld", rpmL(rpmV2.w08Rpm()));
    Serial.println(w); sdLogEvent(w);
  }
}

void rpmResetStats() { rpmV2.resetStats(); rpmSvcGapMaxUs = 0; }

// Every loop: a frame every EGT_READ_PERIOD_MS (E02 is judged on that sample), E03 on every pass.
void updateEgt() {
  if (millis() - egt.lastReadMs >= EGT_READ_PERIOD_MS) {
    egt.lastReadMs = millis();
    uint32_t raw = egtReadRaw(egtSetClk, egtSetCs, egtReadDo, egtDelayUs);
    uint8_t ev = egtGuard.update(raw, egt.lastReadMs, fuelOn(), egtMaxLimit, pegtLimit);
    egtRefresh();
    if (egt.ok && egt.c >= PURGE_COOL_C) egtSeenHot = true;
    if (ev & EgtGuard::EV_E02) {   // egt.* already holds the sample that tripped
      char d[48];
      snprintf(d, sizeof(d), "PEGT=%.1f|EGT=%.1f", (double)egt.cProjected3s, (double)egt.c);
      tripEngine(2, d);
    }
  }
  egtRefresh();
  if (egtGuard.e03(millis(), tripFuelOn())) {
    char d[64];
    snprintf(d, sizeof(d), "EGT_INVALID|FAULT=%s", egtGuard.e03Text());
    tripEngine(3, d);
  }
}

// ---------------- SD card (HSPI, separate from the MAX31855 pins) ----------------
SPIClass sdSPI(HSPI);
bool sdMounted = false;                      // FAT mounted; changed with sdMutex held once the SD task runs
static const char* CONFIG_PATH = "/ECUCFG.TXT";

// quiet = no prints (the SD task on Core 0 re-mounts with it). A failed card is unmounted first: SD.begin() is a
// no-op while an old mount is still registered.
bool mountSd(bool quiet = false) {
  if (sdMounted) return true;
  SD.end();
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  delay(20);
  if (!SD.begin(PIN_SD_CS, sdSPI, 4000000) && !SD.begin(PIN_SD_CS, sdSPI, 1000000)) {   // 4 MHz, then 1 MHz
    if (!quiet) Serial.println("SD: begin() FAIL.");
    return false;
  }
  if (SD.cardType() == CARD_NONE) {
    SD.end();
    if (!quiet) Serial.println("SD: no card inserted.");
    return false;
  }
  sdMounted = true;
  if (!quiet) Serial.println("SD: Mounted OK.");
  return true;
}

// ---------------- ESP32 Preferences / NVS Config Persistence ----------------
// NVS is the only config loaded at boot. /ECUCFG.TXT is an export (savecfg) / explicit import (loadcfg) file.
Preferences preferences;

char wifiSsid[33] = "";
char wifiPass[64] = "";
bool wifiConnecting = false;
uint32_t wifiConnectStartMs = 0;
static const uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;   // WIFI=CONNECTING ends after this without association
bool wifiScanRequested = false;
unsigned long wifiScanStartMs = 0;

void connectWifi() {
  if (strlen(wifiSsid) == 0) {
    Serial.println("WIFI: Cannot connect - SSID empty.");
    return;
  }
  Serial.printf("WIFI: Connecting to '%s'...\n", wifiSsid);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);       // off again after a connect time-out
  WiFi.begin(wifiSsid, wifiPass);
  wifiConnecting = true;
  wifiConnectStartMs = millis();
}

// loop(): no association 20 s after connectWifi() -> stop the driver's retries (non-blocking) and report WIFI=OFF
void updateWifiConnect() {
  if (!wifiConnecting || WiFi.status() == WL_CONNECTED) return;
  if (millis() - wifiConnectStartMs < WIFI_CONNECT_TIMEOUT_MS) return;
  wifiConnecting = false;
  WiFi.setAutoReconnect(false);      // a late "reconnectable" driver event must not restart the retries
  WiFi.disconnect(false, false, 0);
  Serial.println("WIFI: connect timeout");
  sendWebStatus();
}

// Config ranges / defaults. validateConfig() runs after the NVS load, the SD import and every setter.
static const float    CFG_DEF_PEGT_C = 740.0f, CFG_DEF_EGTMAX_C = 800.0f, CFG_DEF_MAXRPM = 160000.0f;
static const int      CFG_DEF_SET_US = 1200, CFG_DEF_STEP_US = 10;
static const uint32_t LINK_TO_DEF_MS = 3000, LINK_TO_MIN_MS = 1000, LINK_TO_MAX_MS = 10000;

bool linkTimeoutValid(long v) { return v == 0 || (v >= (long)LINK_TO_MIN_MS && v <= (long)LINK_TO_MAX_MS); }
static bool cfgFloatOk(float v, float lo, float hi) { return isfinite(v) && v >= lo && v <= hi; }
static bool cfgRepaired = false;   // validateConfig() replaced a value (NVS load: the repaired config is written back)
static void cfgNotice(const char* src, const char* key, const char* what, double v = NAN) {
  cfgRepaired = true;
  Serial.print("CFG("); Serial.print(src); Serial.print("): "); Serial.print(key); Serial.print(" "); Serial.print(what);
  if (isfinite(v)) { Serial.print(" "); Serial.print(v, 0); }
  Serial.println();
}

// The earlier default OTA file (repository file host, repository name also with the old typo, firmware path in the
// repository): that host sends neither x-MD5 nor 304, so the ECU cannot tell its file from the running one.
static bool otaUrlOldDefault(const char* u) {
  static const char tail[] = "/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin";
  const size_t n = strlen(u), t = sizeof(tail) - 1;
  return strncmp(u, "https://raw.githubusercontent.com/", 34) == 0 && (strstr(u, "/Adru_ECU/") || strstr(u, "/Ardu_ECU/")) &&
         n > t && strcmp(u + n - t, tail) == 0;
}
// the URL being validated may hold the earlier default: NVS load on a device whose NVS has no "otamig" key yet
// (one-shot migration), or an imported file that sets otaurl
static bool otaUrlMigrate = false;

void validateConfig(const char* src) {
  if (!cfgFloatOk(pegtLimit, 300.0f, 1200.0f))      { pegtLimit = CFG_DEF_PEGT_C;     cfgNotice(src, "pegtmax", "invalid -> default", CFG_DEF_PEGT_C); }
  if (!cfgFloatOk(egtMaxLimit, 300.0f, 1200.0f))    { egtMaxLimit = CFG_DEF_EGTMAX_C; cfgNotice(src, "egtmax", "invalid -> default", CFG_DEF_EGTMAX_C); }
  if (!cfgFloatOk(maxRpmLimit, 5000.0f, 250000.0f)) { maxRpmLimit = CFG_DEF_MAXRPM;   cfgNotice(src, "maxrpm", "invalid -> default", CFG_DEF_MAXRPM); }
  if (pulsesPerRev != 1 && pulsesPerRev != 2)       { pulsesPerRev = 1;               cfgNotice(src, "ppr", "invalid -> default", 1); }
  uint32_t& f = rpmMinPulseUs;
  if (f == 0)                     { f = RPM_FILTER_DEF_US; cfgNotice(src, "rpmfilter", "invalid -> default", f); }
  else if (f < RPM_FILTER_MIN_US) { f = RPM_FILTER_MIN_US; cfgNotice(src, "rpmfilter", "out of range -> clamped to", f); }
  else if (f > RPM_FILTER_MAX_US) { f = RPM_FILTER_MAX_US; cfgNotice(src, "rpmfilter", "out of range -> clamped to", f); }
  if (rpmEdgeMode != RISING && rpmEdgeMode != FALLING) { rpmEdgeMode = RISING; cfgNotice(src, "rpmedge", "invalid -> default RISING"); }
  if (startSetUs < ESC_MIN_US || startSetUs > ESC_MAX_US) { startSetUs = CFG_DEF_SET_US; cfgNotice(src, "startset", "invalid -> default", CFG_DEF_SET_US); }
  if (pumpSetUs < ESC_MIN_US || pumpSetUs > ESC_MAX_US)   { pumpSetUs = CFG_DEF_SET_US;  cfgNotice(src, "pumpset", "invalid -> default", CFG_DEF_SET_US); }
  if (startStepUs < 1 || startStepUs > 100) { startStepUs = CFG_DEF_STEP_US; cfgNotice(src, "startstep", "invalid -> default", CFG_DEF_STEP_US); }
  if (pumpStepUs < 1 || pumpStepUs > 100)   { pumpStepUs = CFG_DEF_STEP_US;  cfgNotice(src, "pumpstep", "invalid -> default", CFG_DEF_STEP_US); }
  if (!linkTimeoutValid((long)linkTimeoutMs)) { linkTimeoutMs = LINK_TO_DEF_MS; cfgNotice(src, "linktimeout", "invalid -> default", LINK_TO_DEF_MS); }
  wifiSsid[sizeof(wifiSsid) - 1] = '\0'; wifiPass[sizeof(wifiPass) - 1] = '\0'; otaUrl[sizeof(otaUrl) - 1] = '\0';
  // Earlier default URL -> no URL: once per device at the NVS load, and from an imported file's otaurl. 'set ota url'
  // keeps it.
  if (otaUrlMigrate && otaUrlOldDefault(otaUrl)) {
    otaUrl[0] = '\0'; cfgNotice(src, "otaurl", "old repository default -> empty (set ota url <your server>)");
  }
  rpmApplyConfig();   // the RPM module always runs the validated config
}

void saveConfigToNvs() {
  preferences.begin("ecu_cfg", false);
  preferences.putFloat("pegtLimit", pegtLimit);
  preferences.putFloat("egtMaxLimit", egtMaxLimit);
  preferences.putFloat("maxRpmLimit", maxRpmLimit);
  preferences.putUChar("ppr", pulsesPerRev);
  preferences.putUInt("rpmfilter", rpmMinPulseUs);
  preferences.putUChar("rpmedge", (uint8_t)rpmEdgeMode);
  preferences.putUShort("startset", startSetUs);
  preferences.putUShort("pumpset", pumpSetUs);
  preferences.putUChar("startstep", startStepUs);
  preferences.putUChar("pumpstep", pumpStepUs);
  preferences.putUShort("linkto", (uint16_t)linkTimeoutMs);
  preferences.putString("wifissid", wifiSsid);
  preferences.putString("wifipass", wifiPass);
  preferences.putString("otaurl", otaUrl);
  preferences.putUChar("otamig", 1);   // this config is past the one-shot URL migration
  preferences.end();
  cfgDirty = false; nvsSavedOnce = true; lastNvsSaveMs = millis();
  Serial.println("NVS: Saved safety & setup config to ESP32 Flash NVS.");
}

// Deferred write of a changed config (see configChanged)
void updateConfigSave() {
  if (!cfgDirty || engineLive()) return;
  if (nvsSavedOnce && millis() - lastNvsSaveMs < NVS_MIN_SAVE_GAP_MS) return;
  saveConfigToNvs();
}

bool loadConfigFromNvs() {
  preferences.begin("ecu_cfg", true);
  if (!preferences.isKey("pegtLimit")) {
    preferences.end();
    Serial.println("NVS: No saved config found in flash NVS.");
    return false;
  }
  pegtLimit     = preferences.getFloat("pegtLimit", CFG_DEF_PEGT_C);
  egtMaxLimit   = preferences.getFloat("egtMaxLimit", CFG_DEF_EGTMAX_C);
  maxRpmLimit   = preferences.getFloat("maxRpmLimit", CFG_DEF_MAXRPM);
  pulsesPerRev  = preferences.getUChar("ppr", 1);
  rpmMinPulseUs = preferences.getUInt("rpmfilter", RPM_FILTER_DEF_US);
  rpmEdgeMode   = preferences.getUChar("rpmedge", RISING);
  startSetUs    = preferences.getUShort("startset", 1300);
  pumpSetUs     = preferences.getUShort("pumpset", CFG_DEF_SET_US);
  startStepUs   = preferences.getUChar("startstep", CFG_DEF_STEP_US);
  pumpStepUs    = preferences.getUChar("pumpstep", CFG_DEF_STEP_US);
  linkTimeoutMs = preferences.getUShort("linkto", LINK_TO_DEF_MS);
  String wSsid  = preferences.getString("wifissid", "");
  String wPass  = preferences.getString("wifipass", "");
  String oUrl   = preferences.getString("otaurl", otaUrl);
  wSsid.toCharArray(wifiSsid, sizeof(wifiSsid));
  wPass.toCharArray(wifiPass, sizeof(wifiPass));
  oUrl.toCharArray(otaUrl, sizeof(otaUrl));
  const bool urlMigrate = !preferences.isKey("otamig");
  preferences.end();
  Serial.println("NVS: Config loaded from ESP32 Flash NVS.");
  cfgRepaired = false;
  otaUrlMigrate = urlMigrate;
  validateConfig("NVS");
  otaUrlMigrate = false;
  if (cfgRepaired) cfgDirty = true;   // deferred save writes the repaired values (engine not live at boot)
  if (urlMigrate) {                   // first boot of this firmware: the URL as migrated, then the one-shot key
    preferences.begin("ecu_cfg", false);
    preferences.putString("otaurl", otaUrl);
    preferences.putUChar("otamig", 1);
    preferences.end();
  }
  return true;
}

// Export: everything except the WiFi password (and never output values).
bool saveConfigToSd() {
  saveConfigToNvs(); // Synchronize NVS flash whenever SD config is saved
  if (sdMutex && xSemaphoreTake(sdMutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
    Serial.println("SAVECFG: SD bus busy.");
    return false;
  }

  bool success = false;
  if (mountSd()) {
    if (SD.exists(CONFIG_PATH)) {
      SD.remove(CONFIG_PATH);
    }

    File f = SD.open(CONFIG_PATH, FILE_WRITE);
    if (f) {
      f.println("# ECU Manual V1 config export - imported only by the loadcfg command (never at boot)");
      f.print("ppr=");        f.println((int)pulsesPerRev);
      f.print("rpmfilter="); f.println((uint32_t)rpmMinPulseUs);
      f.print("rpmedge=");   f.println(rpmEdgeName());
      f.print("startset=");  f.println(startSetUs);
      f.print("pumpset=");   f.println(pumpSetUs);
      f.print("startstep="); f.println(startStepUs);
      f.print("pumpstep=");  f.println(pumpStepUs);
      f.print("pegtmax=");   f.println(pegtLimit, 1);
      f.print("egtmax=");    f.println(egtMaxLimit, 1);
      f.print("maxrpm=");    f.println(maxRpmLimit, 0);
      f.print("linktimeout="); f.println((uint32_t)linkTimeoutMs);
      f.print("wifissid=");  f.println(wifiSsid);
      f.print("otaurl=");    f.println(otaUrl);
      f.flush();
      f.close();
      Serial.println("SAVECFG: OK -> /ECUCFG.TXT");
      success = true;
    } else {
      Serial.println("SAVECFG: open FILE_WRITE FAIL.");
    }
  } else {
    Serial.println("SAVECFG: saved to NVS, but no SD card.");
    success = true;
  }

  if (sdMutex) xSemaphoreGive(sdMutex);
  return success;
}

// Explicit import (loadcfg only). Strict parsing; a bad value becomes invalid and validateConfig() puts the default.
bool loadConfigFromSd() {
  if (sdMutex && xSemaphoreTake(sdMutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
    Serial.println("LOADCFG: SD bus busy.");
    return false;
  }

  bool success = false;
  if (mountSd() && SD.exists(CONFIG_PATH)) {
    File f = SD.open(CONFIG_PATH, FILE_READ);
    if (f) {
      int applied = 0;
      bool urlInFile = false;
      while (f.available()) {
        String line = f.readStringUntil('\n'); line.trim();
        if (line.length() == 0 || line[0] == '#') continue;
        int eq = line.indexOf('='); if (eq <= 0) continue;
        String key = line.substring(0, eq); key.trim(); key.toLowerCase();
        String val = line.substring(eq + 1); val.trim();
        const char* v = val.c_str();
        long n = 0; float x = NAN;
        bool okN = parseIntStrict(v, n);

        if      (key == "ppr")         pulsesPerRev = (okN && n >= 1 && n <= 2) ? (uint8_t)n : 0;
        else if (key == "rpmfilter")   rpmMinPulseUs = (okN && n > 0) ? (uint32_t)n : 0;
        else if (key == "rpmedge")     { String e = val; e.toLowerCase(); rpmEdgeMode = (e == "falling") ? FALLING : (e == "rising") ? RISING : -1; }
        else if (key == "startset")    startSetUs = okN ? (int)n : -1;
        else if (key == "pumpset")     pumpSetUs = okN ? (int)n : -1;
        else if (key == "startstep")   startStepUs = okN ? (int)n : -1;
        else if (key == "pumpstep")    pumpStepUs = okN ? (int)n : -1;
        else if (key == "linktimeout") linkTimeoutMs = (okN && n >= 0) ? (uint32_t)n : 1;
        else if (key == "pegtmax")     pegtLimit = parseFloatStrict(v, x) ? x : NAN;
        else if (key == "egtmax")      egtMaxLimit = parseFloatStrict(v, x) ? x : NAN;
        else if (key == "maxrpm")      maxRpmLimit = parseFloatStrict(v, x) ? x : NAN;
        else if (key == "wifissid")    val.toCharArray(wifiSsid, sizeof(wifiSsid));
        else if (key == "wifipass")    val.toCharArray(wifiPass, sizeof(wifiPass));
        else if (key == "otaurl")      { val.toCharArray(otaUrl, sizeof(otaUrl)); urlInFile = true; }
        else if (key == "pump" || key == "start") {
          Serial.print("LOADCFG: '"); Serial.print(key); Serial.println("=' ignored (a config file never sets an output).");
          continue;
        }
        else continue;

        applied++;
      }
      f.close();
      otaUrlMigrate = urlInFile;
      validateConfig("SD");
      otaUrlMigrate = false;
      Serial.print("LOADCFG: applied "); Serial.print(applied); Serial.println(" keys.");
      success = (applied > 0);
    } else {
      Serial.println("LOADCFG: open FILE_READ FAIL.");
    }
  } else {
    Serial.println("LOADCFG: no SD card or /ECUCFG.TXT.");
  }

  if (sdMutex) xSemaphoreGive(sdMutex);
  if (success) sdLogEvent("CONFIG_LOADED");
  return success;
}

// ---------------- WiFi / OTA ----------------
// HTTP(S) OTA: "ota check" (or once per boot when WiFi first connects on a cold, stopped engine) asks the server whether
// it has other firmware; "ota confirm" within 30 s flashes it - only the file the check reported when the server sent its
// x-MD5. HTTPS is verified against the IDF root CA bundle, redirects are never followed (a login page is not firmware),
// every network step has a time-out.
extern const uint8_t ecuCaBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ecuCaBundleEnd[]   asm("_binary_x509_crt_bundle_end");
static const int32_t  OTA_CONNECT_MS = 3000;     // TCP connect
static const uint32_t OTA_TLS_S      = 8;        // TLS handshake (seconds)
static const uint16_t OTA_READ_MS    = 5000;     // waiting for response data
static const uint32_t OTA_PENDING_MS = 30000;    // confirmation window after a check found new firmware
static const uint32_t OTA_STALL_MS   = 250;      // plain http download: wait per read (core retries 300 x, + 100 ms each)

char otaUrl[192] = "";                           // no default: the server must send x-MD5 / 304 (set ota url <url>)
bool otaBootCheckDone = false;
bool otaUpdatePending = false;
uint32_t otaNoticeStartMs = 0;
static char otaPendingMd5[33] = "";              // x-MD5 of the pending file ("" = UNVERIFIED check)
static char otaPendingUrl[sizeof(otaUrl)];       // URL the pending file was found at
static char otaGotMd5[33];                       // x-MD5 of the confirm answer
static volatile uint8_t otaStartFail = 0;        // confirm after a verified check: 1 = answer without x-MD5, 2 = other x-MD5

// One readable line (only with TX room) + one EV line per check / update attempt, in one write
static void otaResult(const char* ev, const char* msg) {
  char b[300];
  int n = snprintf(b, sizeof(b), "HTTP OTA: %s\r\n", msg);
  if (n >= (int)sizeof(b) - 48 || !txRoom((size_t)n + strlen(ev) + 2)) n = 0;
  n += snprintf(b + n, sizeof(b) - (size_t)n, "%s\r\n", ev);
  Serial.write((const uint8_t*)b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
  sdLogEvent(ev);
}

// "HTTP OTA: <a><b>" in one write, only with TX room (informational)
static void otaSay(const char* a, const char* b = "") {
  char t[240];
  const int n = snprintf(t, sizeof(t), "HTTP OTA: %s%s\r\n", a, b);
  if (n > 0 && n < (int)sizeof(t) && txRoom((size_t)n)) Serial.write((const uint8_t*)t, (size_t)n);
}

// A pending update belongs to the URL it was found at: any change of otaUrl (set ota url/host, loadcfg) cancels it
static void otaCancelOnUrlChange() {
  if (!otaUpdatePending || strcmp(otaUrl, otaPendingUrl) == 0) return;
  otaUpdatePending = false;
  if (txRoom(52)) TX_LIT("HTTP OTA: pending update canceled (URL changed).\r\n");
  TX_LIT("EV:OTA_CANCELED\r\n");
  sendWebStatus();
}

// A URL and WiFi up; returns 1 = https, 0 = http, -1 = not possible (already reported)
static int otaPrecheck() {
  if (otaUrl[0] == '\0') { otaResult("EV:OTA_ERR|NO_URL", "OTA URL empty (set ota url <url>)."); return -1; }
  if (WiFi.status() != WL_CONNECTED) { otaResult("EV:OTA_ERR|NO_WIFI", "WiFi not connected."); return -1; }
  if (strncmp(otaUrl, "https://", 8) == 0) return 1;
  if (strncmp(otaUrl, "http://", 7) == 0) {
    otaSay("WARNING - plain http:// URL, the server cannot be authenticated. Prefer https://");
    return 0;
  }
  otaResult("EV:OTA_ERR|BAD_URL", "OTA URL must start with https:// or http://");
  return -1;
}

// TLS client verified against the CA bundle (never setInsecure). The clients must outlive the HTTPClient using them.
static WiFiClient& otaClient(bool https, WiFiClientSecure& tls, WiFiClient& plain) {
  if (!https) return plain;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  tls.setCACertBundle(ecuCaBundleStart, ecuCaBundleEnd - ecuCaBundleStart);
#else
  tls.setCACertBundle(ecuCaBundleStart);
#endif
  tls.setHandshakeTimeout(OTA_TLS_S);
  return tls;
}

static bool isMd5Hex(const String& s) {
  if (s.length() != 32) return false;
  for (unsigned int i = 0; i < 32; i++) if (!isxdigit((unsigned char)s[i])) return false;
  return true;
}

// Check only: one GET with x-ESP32-sketch-md5 (a server that knows the MD5 answers 304), headers read, body not downloaded.
// automatic (boot check): a file without x-MD5 is not offered (it may be the running or an OLDER build).
void checkHttpOta(bool automatic) {
  otaUpdatePending = false;                    // the newest answer decides
  int scheme = otaPrecheck();
  if (scheme < 0) return;
  otaPendingMd5[0] = '\0';
  otaSay("checking ", otaUrl);
  String own = ESP.getSketchMD5();             // computed once, cached by the core
  int code, len;
  String md5, ctype;
  char tlsErr[64] = "";
  {
    LoopWdtPause wdtPause;
    WiFiClientSecure tls; WiFiClient plain;    // declared before http: destroyed after it
    HTTPClient http;
    http.setConnectTimeout(OTA_CONNECT_MS);
    http.setTimeout(OTA_READ_MS);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.useHTTP10(true);                      // same request form as the update (Content-Length, no chunking)
    if (!http.begin(otaClient(scheme == 1, tls, plain), otaUrl)) { otaResult("EV:OTA_ERR|BAD_URL", "cannot parse the OTA URL."); return; }
    if (own.length()) http.addHeader("x-ESP32-sketch-md5", own);
    http.addHeader("Cache-Control", "no-cache");
    const char* keys[] = {"x-MD5", "Content-Type"};
    http.collectHeaders(keys, 2);
    code = http.GET();
    len = http.getSize();
    md5 = http.header("x-MD5"); md5.trim();
    ctype = http.header("Content-Type"); ctype.trim();
    http.end();
    if (code < 0 && scheme == 1 && tls.lastError(tlsErr, sizeof(tlsErr)) == 0) tlsErr[0] = '\0';
  }

  char msg[200], ev[40];
  if (code == 304 || code == 204) {
    snprintf(msg, sizeof(msg), "server has the running firmware (HTTP %d) - no update.", code);
    otaResult("EV:OTA_NO_NEW_VER", msg);
  } else if (code >= 300 && code < 400) {
    snprintf(msg, sizeof(msg), "server answered HTTP %d (redirect, not followed) - login page in front of the URL? "
             "The firmware URL must be reachable without login.", code);
    otaResult("EV:OTA_ERR|REDIRECT", msg);
  } else if (code == 200) {
    if (strncasecmp(ctype.c_str(), "text/", 5) == 0) {
      snprintf(msg, sizeof(msg), "server answered a web page (%.40s), not a firmware file - no update.", ctype.c_str());
      otaResult("EV:OTA_ERR|NOT_FIRMWARE", msg);
    } else if (md5.length() && !isMd5Hex(md5)) {
      otaResult("EV:OTA_ERR|BAD_MD5", "server sent an invalid x-MD5 header - no update.");
    } else if (md5.length() && own.length() && strcasecmp(md5.c_str(), own.c_str()) == 0) {
      otaResult("EV:OTA_NO_NEW_VER", "server firmware MD5 equals the running firmware - no update.");
    } else if (len <= 0) {
      otaResult("EV:OTA_ERR|NO_SIZE", "server did not send the file size - no update.");
    } else if ((uint32_t)len > ESP.getFreeSketchSpace()) {
      snprintf(msg, sizeof(msg), "file of %d bytes does not fit the OTA slot - no update.", len);
      otaResult("EV:OTA_ERR|TOO_BIG", msg);
    } else if (md5.length() == 0 && automatic) {
      otaResult("EV:OTA_ERR|NO_MD5", "server sent no x-MD5 - cannot tell its file from the running firmware (may be OLDER), "
                "nothing offered. Send 'ota check' to see it anyway.");
    } else {
      bool verified = md5.length() > 0;        // 32 hex digits (checked above)
      if (verified) snprintf(msg, sizeof(msg), "NEW firmware on the server (%d bytes, MD5 %s). Send 'ota confirm' within 30 s "
                             "(engine stopped, EGT valid and <= 100 C).", len, md5.c_str());
      else snprintf(msg, sizeof(msg), "NEW firmware on the server (%d bytes) - UNVERIFIED: no x-MD5 from the server. "
                    "Send 'ota confirm' within 30 s (engine stopped, EGT valid and <= 100 C).", len);
      otaResult(verified ? "EV:OTA_NEW_VER" : "EV:OTA_NEW_VER|UNVERIFIED", msg);
      snprintf(otaPendingMd5, sizeof(otaPendingMd5), "%s", md5.c_str());
      memcpy(otaPendingUrl, otaUrl, sizeof(otaUrl));
      otaUpdatePending = true;
      otaNoticeStartMs = millis();
      sendWebStatus();
    }
  } else if (code < 0) {
    snprintf(msg, sizeof(msg), "no answer from the server (%d %s%s%s) - no update.", code, HTTPClient::errorToString(code).c_str(),
             tlsErr[0] ? ", TLS: " : "", tlsErr);
    otaResult("EV:OTA_ERR|NETWORK", msg);
  } else {
    snprintf(msg, sizeof(msg), "server answered HTTP %d - no update.", code);
    snprintf(ev, sizeof(ev), "EV:OTA_ERR|HTTP_%d", code);
    otaResult(ev, msg);
  }
}

static const char* otaUpdateErrToken(int e, bool redirected) {
  if (e == HTTP_UE_SERVER_WRONG_HTTP_CODE && redirected) return "REDIRECT";
  switch (e) {
    case HTTP_UE_BIN_VERIFY_HEADER_FAILED:                         // first byte is not the ESP image magic (e.g. a web page)
    case HTTP_UE_BIN_FOR_WRONG_FLASH: case UPDATE_ERROR_MAGIC_BYTE: return "NOT_FIRMWARE";
    case HTTP_UE_SERVER_FAULTY_MD5:        return "BAD_MD5";
    case UPDATE_ERROR_MD5:                 return "MD5_MISMATCH";
    case HTTP_UE_SERVER_NOT_REPORT_SIZE:   return "NO_SIZE";
    case HTTP_UE_TOO_LESS_SPACE: case UPDATE_ERROR_SPACE: case UPDATE_ERROR_SIZE: return "TOO_BIG";
    case HTTP_UE_SERVER_FILE_NOT_FOUND:    return "HTTP_404";
    case HTTP_UE_SERVER_FORBIDDEN:         return "HTTP_403";
    case HTTP_UE_SERVER_WRONG_HTTP_CODE:   return "HTTP_CODE";
    case UPDATE_ERROR_STREAM: case UPDATE_ERROR_ABORT: return "NETWORK";   // download stalled / ended early
    default: break;
  }
  return (e < 0 && e > -100) ? "NETWORK" : "FLASH";               // FLASH: write / erase / read / activate
}

// Called by "ota confirm" (engine not live). After a verified check only the checked file is flashed (its MD5 is enforced;
// an answer without that x-MD5 is refused before anything is written); the running firmware stays unchanged unless the
// whole image was written and verified.
void performHttpOtaUpdate() {
  int scheme = otaPrecheck();
  if (scheme < 0) return;
  allOff("OTA");
  otaSay("outputs safe - downloading and flashing ", otaUrl);
  t_httpUpdate_return ret;
  int err;
  bool redirected;
  String errText;
  otaStartFail = 0; otaGotMd5[0] = '\0';
  {
    LoopWdtPause wdtPause;
    WiFiClientSecure tls; WiFiClient plain;    // declared before http: destroyed after it
    HTTPClient http;
    HTTPUpdate upd(OTA_READ_MS);
    http.setConnectTimeout(OTA_CONNECT_MS);
    if (!http.begin(otaClient(scheme == 1, tls, plain), otaUrl)) { otaResult("EV:OTA_ERR|BAD_URL", "cannot parse the OTA URL."); return; }
    upd.rebootOnUpdate(false);
    upd.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    if (otaPendingMd5[0]) upd.setMD5sum(otaPendingMd5);   // Update.end() accepts only the checked file
    // Headers read, nothing downloaded yet (same task): a dead plain connection now ends after 300 x (OTA_STALL_MS +
    // 100 ms) instead of 300 x 5.1 s; the answer must carry the checked x-MD5.
    upd.onStart([&http, &plain]() {
      plain.setTimeout(OTA_STALL_MS);
      String m = http.header("x-MD5"); m.trim();
      snprintf(otaGotMd5, sizeof(otaGotMd5), "%s", m.c_str());
      if (otaPendingMd5[0]) otaStartFail = m.length() == 0 ? 1 : (strcasecmp(m.c_str(), otaPendingMd5) != 0 ? 2 : 0);
    });
    // First progress call comes from HTTPUpdate before writeStream(): an abort here writes nothing. Captures nothing
    // (the Updater keeps this callback after the update).
    upd.onProgress([](int done, int) { if (done == 0 && otaStartFail) Update.abort(); });
    ret = upd.update(http);
    err = upd.getLastError();
    errText = upd.getLastErrorString();
    redirected = http.getLocation().length() > 0;
  }
  const uint8_t refused = otaStartFail;
  otaStartFail = 0;
  if (ret == HTTP_UPDATE_OK) {
    char b[120];
    const int n = snprintf(b, sizeof(b), "HTTP OTA: SUCCESS - new firmware written and verified (MD5 %s). Rebooting...\r\n",
                           otaPendingMd5[0] ? otaPendingMd5 : otaGotMd5[0] ? otaGotMd5 : "none, image checks only");
    if (txRoom((size_t)n)) Serial.write((const uint8_t*)b, (size_t)n);
    sdLogEvent("OTA_UPDATED");
    delay(200);                                // let the SD task write the event
    ESP.restart();                             // shutdown hook forces every output low
    return;
  }
  if (refused) {
    if (refused == 1) otaResult("EV:OTA_ERR|NO_MD5", "update FAILED (server sent no x-MD5 now - send ota check again) - running firmware unchanged.");
    else otaResult("EV:OTA_ERR|CHANGED", "update FAILED (server offers another file than the checked one - send ota check again) - running firmware unchanged.");
    return;
  }
  if (ret == HTTP_UPDATE_NO_UPDATES) { otaResult("EV:OTA_NO_NEW_VER", "server says the running firmware is current - nothing flashed."); return; }
  char msg[160], ev[40];
  snprintf(msg, sizeof(msg), "update FAILED (%d: %.80s) - running firmware unchanged.", err, errText.c_str());
  snprintf(ev, sizeof(ev), "EV:OTA_ERR|%s", otaUpdateErrToken(err, redirected));
  otaResult(ev, msg);
}

void updateOtaNotice() {
  otaCancelOnUrlChange();
  if (!otaUpdatePending) return;

  uint32_t elapsed = millis() - otaNoticeStartMs;
  if (elapsed >= OTA_PENDING_MS) {
    otaUpdatePending = false;
    Serial.println("HTTP OTA: 30s Timeout reached! Firmware update canceled.");
    Serial.println("EV:OTA_CANCELED");
    sendWebStatus();
  }
}

#if ECU_ENABLE_ARDUINO_OTA
// ArduinoOTA bench mode. Every ArduinoOTA call runs in otaTask (Core 0); loop() only sets requests and reads flags.
static_assert(sizeof(ECU_OTA_PASSWORD) > 8, "ECU_OTA_PASSWORD must have at least 8 characters");
volatile bool otaWantOn = false;           // "set ota on|off"
volatile bool otaEnabled = false;          // listening
volatile bool otaHandleAllowed = false;    // loop(): !engineLive() - invitations are not even parsed while live
volatile bool otaBusy = false;             // an upload is running
volatile uint8_t otaProgressPct = 0;
volatile int otaLastError = -1;
static TaskHandle_t otaTaskHandle = NULL;

void otaTaskStep() {
  bool want = otaWantOn;
  if (want != otaEnabled) {
    if (want) ArduinoOTA.begin(); else ArduinoOTA.end();
    otaEnabled = want;
  }
  if (otaEnabled && otaHandleAllowed) ArduinoOTA.handle();   // blocks here for a whole upload
}
void otaTaskWorker(void*) {
  for (;;) { otaTaskStep(); vTaskDelay(pdMS_TO_TICKS(20)); }
}

void startArduinoOta() {
  if (otaTaskHandle == NULL) {
    ArduinoOTA.setHostname("ECU-JetEngine");
    ArduinoOTA.setPassword(ECU_OTA_PASSWORD);
    // Core 0 callbacks: flags only (no output writes, no prints); loop() acts on them
    ArduinoOTA.onStart([]() { otaProgressPct = 0; otaBusy = true; });
    ArduinoOTA.onEnd([]() { otaProgressPct = 100; otaBusy = false; });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
      if (total) otaProgressPct = (uint8_t)((uint64_t)progress * 100U / total);
    });
    ArduinoOTA.onError([](ota_error_t error) { otaLastError = (int)error; otaBusy = false; });
    xTaskCreatePinnedToCore(otaTaskWorker, "otaTask", 4096, NULL, 1, &otaTaskHandle, 0);
  }
  otaWantOn = true;
}

// loop(): outputs forced off while an upload runs; progress / errors printed here (one core prints protocol lines)
void updateArduinoOta() {
  static bool wasBusy = false;
  static uint8_t lastTens = 255;
  otaHandleAllowed = !engineLive();
  if (otaBusy) {
    if (!wasBusy) { wasBusy = true; lastTens = 255; Serial.println("OTA: network upload started - all outputs off."); }
    if (engineLive()) allOff("OTA");
    uint8_t tens = otaProgressPct / 10;
    if (tens != lastTens) { lastTens = tens; Serial.printf("OTA Progress: %u%%\n", (unsigned)tens * 10); }
  } else if (wasBusy) {
    wasBusy = false;
    Serial.println(otaProgressPct >= 100 ? "OTA: upload complete, rebooting..." : "OTA: upload ended.");
  }
  int e = otaLastError;
  if (e >= 0) { otaLastError = -1; Serial.printf("OTA Error[%d]\n", e); }
}
#endif

// ---------------- SD logging (writer task on Core 0) ----------------
// loop() builds every CSV row and queues it; the SD task is the only writer of the log file and never prints.
// EVENT rows have priority: a DATA row is queued only while >= SD_DATA_MIN_FREE slots are free and the card is not
// failed; the last SD_PRIO_SLOTS free slots take only trip, E-STOP / all-off, ACK and BOOT rows; a row that cannot be
// queued is counted (sdDroppedRows). A failed write is retried; after SD_MAX_CONSEC_FAIL
// failures in a row the card is unmounted and a re-mount is tried every SD_REMOUNT_MS. Logging then resumes, starting
// with the row that failed, in the same file if it is this boot's (it exists and holds at least what this boot wrote),
// else in a new file with a header. When every log name is used, /ECU999.CSV gets a separator line and the header.
static const char* const SD_CSV_HEADER = "ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event,sig,trip";
static const char* const SD_CSV_SEPARATOR = "# ---- next log (all 1000 log names used) ----";
static const uint32_t SD_LOG_PERIOD_MS = 500;        // DATA row every 500 ms
static const uint8_t  SD_QUEUE_SIZE = 32, SD_DATA_MIN_FREE = 8, SD_PRIO_SLOTS = 4, SD_MAX_CONSEC_FAIL = 5;
static const uint32_t SD_RETRY_MS = 100, SD_REMOUNT_MS = 10000;
static const uint16_t SD_LOG_SLOTS = 1000;           // /ECU000.CSV .. /ECU999.CSV
static const uint16_t SD_PROBE_FILES = 8;            // slots tried from the NVS index before a binary search

bool sdLoggingEnabled = true;                        // "set sdlog on|off" (RAM only; loop task)
char sdLogPath[16] = "/ECU000.CSV";
enum : uint8_t { SDL_NONE = 0, SDL_OK, SDL_RETRY, SDL_FAIL };   // logger state; the SD task writes it once it runs
volatile uint8_t sdLogState = SDL_NONE;
volatile uint32_t sdWriteFails = 0, sdFailCount = 0, sdResumeCount = 0;   // written by the SD task only
uint32_t sdDroppedRows = 0;                          // loop task only
static bool sdDropRecent = false;                    // a row was dropped less than SD_DROP_SHOW_MS ago (SD=- meanwhile)
static uint32_t sdLastDropMs = 0, sdSeenFail = 0, sdSeenResume = 0, lastSdTelemetryMs = 0;
static const uint32_t SD_DROP_SHOW_MS = 2000;

static QueueHandle_t sdQueue = NULL;
SemaphoreHandle_t sdMutex = NULL;
static TaskHandle_t sdTaskHandle = NULL;
struct SdLogMsg { char line[256]; };

// ---- SD task ----
static SdLogMsg sdRow;                               // row being written, kept until it is on the card
static bool sdRowHeld = false;
static bool sdRemounted = false;                     // re-mounted after a failure, no row written since
static uint8_t sdConsecFail = 0;
static int16_t sdSlot = -1;                          // slot of sdLogPath (-1 = every name used: /ECU999.CSV)
static uint32_t sdBootBytes = 0;                     // bytes this boot wrote to sdLogPath
static int sdPickLogSlot(uint16_t start);
static void sdLogName(uint16_t i);

// Card mutex held: start the log file of `slot` (separator first when every name is used) with the header
static bool sdStartFile(int slot) {
  sdSlot = (int16_t)slot;
  sdLogName(slot >= 0 ? (uint16_t)slot : SD_LOG_SLOTS - 1);
  File f = SD.open(sdLogPath, FILE_APPEND);
  if (!f) { sdBootBytes = 0; return false; }
  const size_t sep = slot >= 0 ? 0 : f.println(SD_CSV_SEPARATOR);
  const size_t hdr = f.println(SD_CSV_HEADER);
  f.close();
  sdBootBytes = (uint32_t)(sep + hdr);
  return hdr > 0;
}

// 1 = written, 0 = card error, -1 = bus busy (config I/O holds the card)
static int sdWriteLine(const char* line) {
  if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(500)) != pdTRUE) return -1;
  int ok = 0;
  if (sdMounted) {
    File f = SD.open(sdLogPath, FILE_APPEND);
    if (f) { const size_t w = f.println(line); ok = w > 0; f.close(); sdBootBytes += (uint32_t)w; }
  }
  xSemaphoreGive(sdMutex);
  return ok;
}

static bool sdRemount() {
  if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(500)) != pdTRUE) return false;
  sdMounted = false;
  bool ok = mountSd(true);
  if (ok) {
    File f = SD.open(sdLogPath, FILE_READ);
    const bool own = f && f.size() >= sdBootBytes;    // this boot's file (the same card back)
    if (f) f.close();
    if (!own) ok = sdStartFile(sdPickLogSlot(sdSlot >= 0 ? (uint16_t)sdSlot : 0));   // another card: new file
  }
  xSemaphoreGive(sdMutex);
  return ok;
}

// One step of the SD task; returns how long the task sleeps before the next step (0 = go on at once).
// Logging counts as resumed only when a row reached the card after the re-mount; a card that mounts but still fails
// stays in the same failure episode (no new fail/resume report).
uint32_t sdTaskStep() {
  if (sdLogState == SDL_FAIL) {
    if (!sdRemount()) return SD_REMOUNT_MS;
    sdConsecFail = 0; sdLogState = SDL_RETRY; sdRemounted = true;
  }
  if (!sdRowHeld) {
    if (xQueueReceive(sdQueue, &sdRow, pdMS_TO_TICKS(1000)) != pdTRUE) return 0;
    sdRowHeld = true;
  }
  const int r = sdWriteLine(sdRow.line);
  if (r < 0) return SD_RETRY_MS;
  if (r > 0) {
    sdRowHeld = false; sdConsecFail = 0; sdLogState = SDL_OK;
    if (sdRemounted) { sdRemounted = false; sdResumeCount = sdResumeCount + 1; }
    return 0;
  }
  sdWriteFails = sdWriteFails + 1;
  if (++sdConsecFail < SD_MAX_CONSEC_FAIL) { sdLogState = SDL_RETRY; return SD_RETRY_MS; }
  if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(500)) == pdTRUE) { SD.end(); sdMounted = false; xSemaphoreGive(sdMutex); }
  if (!sdRemounted) sdFailCount = sdFailCount + 1;   // a new failure episode
  sdLogState = SDL_FAIL;
  return SD_REMOUNT_MS;
}

void sdTaskWorker(void*) {
  for (;;) { const uint32_t d = sdTaskStep(); if (d) vTaskDelay(pdMS_TO_TICKS(d)); }
}

// ---- loop side ----
static const char* tripName() {
  static const char* const n[] = {"NONE", "E01", "E02", "E03", "E04", "E05", "E06", "E07"};
  return tripCode < 8 ? n[tripCode] : "E??";
}

// ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,"event",sig,trip. The event text is quoted
// ('"' doubled) and shortened if the row would not fit; rpm/fRpm are empty unless the RPM state is VALID or STALE.
static void sdCsvRow(char* out, size_t cap, bool event, const char* text) {
  char egtC[16] = "", dEgt[16] = "", rpm[16] = "", fRpm[16] = "", tail[24];
  if (egt.ok && isfinite(egt.c)) snprintf(egtC, sizeof(egtC), "%.1f", (double)egt.c);
  if (egt.ok && isfinite(egt.gradientCps)) snprintf(dEgt, sizeof(dEgt), "%.1f", (double)egt.gradientCps);
  if (rpmV2.state() == RpmV2::VALID || rpmV2.state() == RpmV2::STALE) {
    snprintf(rpm, sizeof(rpm), "%ld", rpmL(rpmV2.rpm()));
    snprintf(fRpm, sizeof(fRpm), "%ld", rpmL(rpmV2.rpmSmoothed()));
  }
  const size_t tl = (size_t)snprintf(tail, sizeof(tail), "\",%s,%s", rpmV2.sigName(), tripName());
  size_t n = (size_t)snprintf(out, cap, "%lu,%s,%s,%s,%s,%s,%ld,%d,%d,%d,%d,%d,\"", (unsigned long)millis(),
                              event ? "EVENT" : "DATA", egtC, dEgt, rpm, fRpm, rpmL(rpmV2.rpmRaw()), pumpUs, startUs,
                              (int)ignCmd, (int)valve1Cmd, (int)valve2Cmd);
  const size_t lim = cap - 1 - tl;                   // the event text ends before lim
  for (const char* p = text; *p && n < lim; p++) {
    if (*p == '"') { if (n + 2 > lim) break; out[n++] = '"'; }
    out[n++] = *p;
  }
  memcpy(out + n, tail, tl + 1);
}

static bool sdDrop() { sdDroppedRows++; sdDropRecent = true; sdLastDropMs = millis(); return false; }

// loop task only. Returns true if the row was queued. prio: trip / E-STOP / all-off / ACK / BOOT row.
static bool sdQueueRow(bool event, const char* text, bool prio = false) {
  if (sdQueue == NULL || !sdLoggingEnabled) return false;
  const unsigned freeSlots = (unsigned)uxQueueSpacesAvailable(sdQueue);
  const unsigned need = !event ? SD_DATA_MIN_FREE : prio ? 1u : SD_PRIO_SLOTS + 1u;
  if (freeSlots < need || (!event && sdLogState == SDL_FAIL)) return sdDrop();
  static SdLogMsg m;                                 // kept off the loop stack
  sdCsvRow(m.line, sizeof(m.line), event, text);
  return xQueueSend(sdQueue, &m, 0) == pdTRUE || sdDrop();
}

bool sdLogEvent(const char* msg) { return msg != NULL && sdQueueRow(true, msg); }
static bool sdLogPrio(const char* msg) { return sdQueueRow(true, msg, true); }

// Refusal rows: the first per reason + keyword per second; the repeats of that second become one row
// "REFUSED <reason> <keyword> REPEAT=<n>" when the second is over (refusals of fuel commands stay in the log).
struct SdRefuseRow {
  char row[64]; uint32_t ms; uint16_t n;            // row as refuse() builds it (char[64])
  void flush() {                                     // the count row of the repeats, if any
    if (!n) return;
    char b[80];
    snprintf(b, sizeof(b), "%s REPEAT=%u", row, (unsigned)n);
    n = 0;
    sdLogEvent(b);
  }
};
static SdRefuseRow sdRefRows[4];
static void sdLogRefusal(const char* row) {
  const uint32_t now = millis();
  SdRefuseRow* r = NULL;
  for (SdRefuseRow& e : sdRefRows) if (strcmp(e.row, row) == 0) { r = &e; break; }
  if (r && now - r->ms < 1000) { if (r->n < 0xFFFF) r->n++; return; }
  if (!r) { r = &sdRefRows[0]; for (SdRefuseRow& e : sdRefRows) if (now - e.ms > now - r->ms || !e.row[0]) r = &e; }
  r->flush();
  snprintf(r->row, sizeof(r->row), "%s", row);
  r->ms = now;
  sdLogEvent(row);
}

// SD= in telemetry: OK = logger running, writes succeed, no row lost in the last 2 s; OFF = "set sdlog off";
// - = no card / not started / failing / rows being dropped
static const char* sdStateText() {
  if (!sdLoggingEnabled) return "OFF";
  return (sdQueue != NULL && sdLogState == SDL_OK && !sdDropRecent) ? "OK" : "-";
}

// loop(): SD task state changes are reported here (the task never prints); DATA row every SD_LOG_PERIOD_MS
void updateSdTelemetry() {
  char ev[48];
  if (sdDropRecent && millis() - sdLastDropMs >= SD_DROP_SHOW_MS) sdDropRecent = false;
  if (sdFailCount != sdSeenFail) {
    sdSeenFail = sdFailCount;
    Serial.println("SD LOG: card write failed - logging paused, re-mount tried every 10 s.");
    snprintf(ev, sizeof(ev), "SD_LOG_FAIL|FAILS=%lu", (unsigned long)sdWriteFails);
    sdLogEvent(ev);
  }
  if (sdResumeCount != sdSeenResume) {
    sdSeenResume = sdResumeCount;
    Serial.printf("SD LOG: card back - logging resumed in %s (dropped rows: %lu).\n", sdLogPath, (unsigned long)sdDroppedRows);
    snprintf(ev, sizeof(ev), "SD_LOG_RESUMED|DROPPED=%lu", (unsigned long)sdDroppedRows);
    sdLogEvent(ev);
  }
  if (sdQueue == NULL || !sdLoggingEnabled) return;
  const uint32_t now = millis();
  for (SdRefuseRow& r : sdRefRows) if (r.n && now - r.ms >= 1000) r.flush();
  if (now - lastSdTelemetryMs < SD_LOG_PERIOD_MS) return;
  lastSdTelemetryMs = now;
  sdQueueRow(false, "");
}

static void sdLogName(uint16_t i) { snprintf(sdLogPath, sizeof(sdLogPath), "/ECU%03u.CSV", (unsigned)i); }
// probe with a local name: sdLogPath changes only when the file is chosen (sdStartFile)
static bool sdLogUsed(uint16_t i) { char p[sizeof(sdLogPath)]; snprintf(p, sizeof(p), "/ECU%03u.CSV", (unsigned)i); return SD.exists(p); }

// First free log slot without scanning the card: the NVS index (next slot) and a few after it; only when those are all
// used (a card written by older firmware) a binary search over the higher slots (files are created in order), then
// the slots below the index. -1 = every slot used.
static int sdPickLogSlot(uint16_t start) {
  uint16_t i = start;
  for (; i < SD_LOG_SLOTS && i < start + SD_PROBE_FILES; i++) if (!sdLogUsed(i)) return i;
  uint16_t lo = i, hi = SD_LOG_SLOTS;                // slot lo - 1 is used
  while (lo < hi) { const uint16_t mid = (uint16_t)((lo + hi) / 2); if (sdLogUsed(mid)) lo = mid + 1; else hi = mid; }
  if (lo < SD_LOG_SLOTS) return lo;                  // hi moved: slot lo was seen free
  for (i = 0; i < start; i++) if (!sdLogUsed(i)) return i;
  return -1;
}

// Boot and "set sdlog on" (engine not live): mount, choose the file (NVS "logidx" = next slot), header into the new
// file, start the SD task. Without a card the ECU runs without logging (SD=-).
void initSdLogging() {
  if (sdQueue != NULL) return;
  if (sdMutex == NULL) sdMutex = xSemaphoreCreateMutex();
  if (sdMutex == NULL || xSemaphoreTake(sdMutex, pdMS_TO_TICKS(1000)) != pdTRUE) return;
  int slot = -1;
  bool fileOk = false;
  const bool mounted = mountSd();
  if (mounted) {
    preferences.begin("ecu_log", false);
    uint16_t start = preferences.getUShort("logidx", 0);
    if (start >= SD_LOG_SLOTS) start = 0;
    slot = sdPickLogSlot(start);
    if (slot >= 0) preferences.putUShort("logidx", (uint16_t)((slot + 1) % SD_LOG_SLOTS));
    preferences.end();
    fileOk = sdStartFile(slot);                      // every slot used: separator + header appended to /ECU999.CSV
  }
  xSemaphoreGive(sdMutex);
  if (!mounted) { Serial.println("SD LOG: card not available. ECU continues without SD logging."); return; }
  if (slot < 0) Serial.println("SD LOG: WARNING - all 1000 slots full! Appending to ECU999.CSV.");
  sdQueue = xQueueCreate(SD_QUEUE_SIZE, sizeof(SdLogMsg));
  sdLogState = fileOk ? SDL_OK : SDL_FAIL;           // FAIL: the task re-mounts before it writes
  if (sdQueue == NULL || xTaskCreatePinnedToCore(sdTaskWorker, "sdTask", 4096, NULL, 1, &sdTaskHandle, 0) != pdPASS) {
    if (sdQueue != NULL) vQueueDelete(sdQueue);
    sdQueue = NULL; sdLogState = SDL_NONE;
    Serial.println("SD LOG: start FAILED - no SD logging.");
    return;
  }
  if (fileOk) { Serial.print("SD LOG: OK (Async Core 0) file="); Serial.println(sdLogPath); }
  else Serial.printf("SD LOG: cannot write %s - re-mount tried every 10 s.\n", sdLogPath);
  sdLogPrio(slot >= 0 ? "BOOT SD_LOG_READY" : "BOOT SD_LOG_READY (slots full)");
}

void printSdStatus() {
  static const char* const st[] = {"NOT_STARTED", "OK", "RETRY", "FAILED (re-mount every 10 s)"};
  char b[480];
  const int n = snprintf(b, sizeof(b), "===== SD LOG STATUS =====\r\nstate=%s | logging=%s | file=%s | SD=%s\r\n"
           "writeFails=%lu | remounts=%lu | dropped=%lu | queueFree=%u/%u\r\n%s"
           "Pins: CS=13 SCK=14 MOSI=23 MISO=27 (HSPI), writer task on Core 0\r\n=========================\r\n",
           st[sdQueue != NULL ? (sdLogState & 3) : 0], sdLoggingEnabled ? "ON" : "OFF", sdQueue != NULL ? sdLogPath : "-",
           sdStateText(), (unsigned long)sdWriteFails, (unsigned long)sdResumeCount, (unsigned long)sdDroppedRows,
           sdQueue != NULL ? (unsigned)uxQueueSpacesAvailable(sdQueue) : 0u, (unsigned)SD_QUEUE_SIZE,
           sdQueue == NULL ? "Logger not running: insert a card, then send 'set sdlog on' (engine stopped).\r\n" : "");
  if (n > 0) Serial.write((const uint8_t*)b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
}

// ---------------- Output apply ----------------
static int outLastPumpUs = -1, outLastStartUs = -1;   // last ESC values written (-1 = rewrite)
static bool supBtnForced = false;   // applyOutputs() switched commands off for a pending supervisor button cut

void invalidateOutputCache() { outLastPumpUs = -1; outLastStartUs = -1; }

void applyOutputs() {
  if (supTrip || supBtnCut) {
    // Supervisor forced fuel/igniter off; never re-energise before loop() has handled the trip / button press
    if (supBtnCut && (fuelOn() || ignCmd)) supBtnForced = true;
    pumpTargetUs = ESC_SAFE_US; pumpUs = ESC_SAFE_US;
    ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  }
  if (tripFuelOn() || ignCmd) outputsEverOn = true;   // ESC calibration (valves closed) is not fuel
  pumpUs = constrain(pumpUs, ESC_MIN_US, ESC_MAX_US);
  startUs = constrain(startUs, ESC_MIN_US, ESC_MAX_US);

  if (pumpUs != outLastPumpUs) { escWriteUs(PIN_ESC_PUMP, LEDC_CH_PUMP, pumpUs, escPumpPeriodUs); outLastPumpUs = pumpUs; }
  if (startUs != outLastStartUs) { escWriteUs(PIN_ESC_START, LEDC_CH_START, startUs, escStartPeriodUs); outLastStartUs = startUs; }

  // GPIO levels rewritten every call (cheap; repairs any external/other-core write)
  digitalWrite(PIN_IGN,     (ignCmd == IGN_ACTIVE_HIGH) ? HIGH : LOW);
  digitalWrite(PIN_VALVE_1, (valve1Cmd == VALVE_ACTIVE_HIGH) ? HIGH : LOW);
  digitalWrite(PIN_VALVE_2, (valve2Cmd == VALVE_ACTIVE_HIGH) ? HIGH : LOW);

  // The supervisor (other core) raises its flag before it writes the outputs. A cut that arrived after the look at the
  // flags above: its outputs off again here, so they end off whatever the order of the two cores' writes was.
  if (supTrip || supBtnCut) {
    digitalWrite(PIN_VALVE_1, LOW); digitalWrite(PIN_VALVE_2, LOW); digitalWrite(PIN_IGN, LOW);
    escWriteUs(PIN_ESC_PUMP, LEDC_CH_PUMP, ESC_SAFE_US, escPumpPeriodUs);
  }
}

void startEstopHold() { estopHoldActive = true; estopHoldStartMs = millis(); }

// The engine may be hot: EGT valid above PURGE_COOL_C, or EGT invalid and the history does not rule heat out (fuel or
// igniter energised since boot, a valid EGT >= PURGE_COOL_C seen since boot, or a reset other than power-on).
static bool thermalHistory() { return outputsEverOn || egtSeenHot || esp_reset_reason() != ESP_RST_POWERON; }
bool thermalReason() {
  egtRefresh();
  if (egt.ok && !isnan(egt.c)) return egt.c > PURGE_COOL_C;
  return thermalHistory();
}

// Purge timer on (keeps the starter setting); ended by updatePurge() at COOL_DONE / COOL_TIMEOUT
static void purgeArm() {
  if (purgeActive) return;
  purgeActive = true; purgeEgtSeen = false; purgeCoolTiming = false; purgeStartMs = millis();
}

// cause: "CMD" (estop/coolstop), "BUTTON" or the trip code "E02".."E07". Prints exactly one EV line; the SD row
// adds the cause and the outputs as they were before the cut.
void emergencyStop(const char* cause) {
  const int pumpWas = pumpUs;
  const bool ignWas = ignCmd, v1Was = valve1Cmd, v2Was = valve2Cmd;
  egtRefresh();   // purge decision on the current EGT validity
  // Fuel + igniter off at once (no ramp)
  setPumpTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US;
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  if (escCalActive) startUs = ESC_SAFE_US;   // calibration drove the starter ESC directly
  escCalActive = false;
  applyOutputs();
  startEstopHold();

  // Cooling purge. Thermal reason (thermalReason()): purge; a running starter below the purge speed is raised to it.
  // No thermal reason: nothing is started; a running starter keeps its setting - after an automatic cause (trip, link
  // loss) with the purge timer, so COOL_DONE / COOL_TIMEOUT stop it; after the operator's estop / button press without.
  // E03: the EGT value itself is in doubt (also a provisional one) - decided as EGT invalid.
  const bool e03 = strcmp(cause, "E03") == 0;
  const bool thermal = e03 ? thermalHistory() : thermalReason(), running = startTargetUs > ESC_SAFE_US;
  const bool purge = thermal || (running && strcmp(cause, "CMD") != 0 && strcmp(cause, "BUTTON") != 0);
  char ev[32];
  if (running) {
    const bool raise = thermal && startTargetUs < PURGE_STARTER_US;
    if (raise) setStartTargetUs(PURGE_STARTER_US);
    snprintf(ev, sizeof(ev), "EV:A03|START=%d", raise ? PURGE_STARTER_US : startUs);
  } else if (thermal) {
    setStartTargetUs(PURGE_STARTER_US);
    if (!e03 && egt.ok && !isnan(egt.c)) snprintf(ev, sizeof(ev), "EV:A03|EGT=%.1f", (double)egt.c);
    else snprintf(ev, sizeof(ev), "EV:A03|EGT=ERR");
  } else {
    snprintf(ev, sizeof(ev), "EV:A04");
  }
  if (purge) purgeArm();
  applyOutputs();
  Serial.printf("%s\r\n", ev);   // one write
  char row[96];
  snprintf(row, sizeof(row), "%s|CAUSE=%s|PUMP=%d|IGN=%d|V1=%d|V2=%d", ev, cause, pumpWas, (int)ignWas, (int)v1Was, (int)v2Was);
  sdLogPrio(row);
}

// cause: "CMD", "BUTTON" or "OTA". The caller prints EV:A05 (OTA does not).
void allOff(const char* cause) {
  char row[96];
  snprintf(row, sizeof(row), "ALL_OFF|CAUSE=%s|PUMP=%d|START=%d|IGN=%d|V1=%d|V2=%d", cause, pumpUs, startUs, (int)ignCmd,
           (int)valve1Cmd, (int)valve2Cmd);
  setPumpTargetUs(ESC_SAFE_US); setStartTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US; startUs = ESC_SAFE_US;   // at once, no ramp
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  escCalActive = false;
  purgeActive = false;
  applyOutputs();
  startEstopHold();
  sdLogPrio(row);
}

// ALL-OFF with its EV:A05 line; while the engine may be hot one warning line follows (nothing cools it now)
void allOffReport(const char* cause) {
  allOff(cause);
  TX_LIT("EV:A05\r\n");
  if (thermalReason() && txRoom(128)) {
    char t[12] = "ERR", b[128];
    if (egt.ok && !isnan(egt.c)) snprintf(t, sizeof(t), "%.1f", (double)egt.c);
    const int n = snprintf(b, sizeof(b), "-> WARNING: engine may be hot (EGT=%s) and nothing is cooling it - send estop to start the cooling purge.\r\n", t);
    Serial.write((const uint8_t*)b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
  }
}

// Automatic trip: cut fuel (estop semantics + purge), latch the first cause, report once.
// A different cause while a trip is latched (fuel is already off): one EV:TRIP2|E0n line + SD row per code and latch
// episode, TRIP= unchanged, no side effect except: link loss (E04) arms the purge timer of a running starter.
static uint8_t trip2Logged = 0;   // bit n: E0n already reported as EV:TRIP2 in this latch episode
// sdMore: extra fields for the SD row only (the ERR line keeps its format)
void tripEngine(uint8_t code, const char* detail, const char* sdMore) {
  if (tripCode != 0 && code != tripCode) {
    if (code == 4 && startTargetUs > ESC_SAFE_US) purgeArm();   // link lost: an unattended starter is bounded
    const uint8_t bit = (uint8_t)(1u << (code & 7u));
    if (!(trip2Logged & bit)) {
      trip2Logged |= bit;
      char ev[16], row[112];
      snprintf(ev, sizeof(ev), "EV:TRIP2|E%02u", (unsigned)code);
      snprintf(row, sizeof(row), "%s|%s", ev, detail);
      Serial.println(ev);
      sdLogPrio(row);
    }
    return;
  }
  if (tripCode == 0) { tripCode = code; trip2Logged = 0; }
  char cause[8];
  snprintf(cause, sizeof(cause), "E%02u", (unsigned)code);
  emergencyStop(cause);
  char line[96];
  const int n = snprintf(line, sizeof(line), "ERR:E%02u|%s", (unsigned)code, detail);
  Serial.println(line);
  if (sdMore[0] && n > 0 && (size_t)n < sizeof(line) - 1) snprintf(line + n, sizeof(line) - (size_t)n, "|%s", sdMore);
  sdLogPrio(line);
  sendWebStatus();
}

// Ends the automatic purge: EGT valid and < 80 C for 5 s, or the time limit.
void updatePurge() {
  if (!purgeActive) return;
  if (fuelOn()) {
    // Operator restarted fuel: never stop the starter under fuel; hand it over
    purgeActive = false;
    Serial.println("PURGE: handed over to operator (fuel on).");
    sdLogEvent("PURGE_HANDOVER");
    return;
  }
  uint32_t now = millis();
  bool valid = egt.ok && !isnan(egt.c);
  if (valid) purgeEgtSeen = true;
  const char* endEv = NULL;
  char buf[40];
  if (valid && egt.c < PURGE_COOL_C) {
    if (!purgeCoolTiming) { purgeCoolTiming = true; purgeCoolSinceMs = now; }
    else if (now - purgeCoolSinceMs >= PURGE_COOL_HOLD_MS) {
      snprintf(buf, sizeof(buf), "EV:A06|COOL_DONE|EGT=%.1f", (double)egt.c);
      endEv = buf;
    }
  } else {
    purgeCoolTiming = false;
  }
  if (!endEv && now - purgeStartMs >= (purgeEgtSeen ? PURGE_MAX_MS : PURGE_MAX_NO_EGT_MS)) endEv = "EV:A06|COOL_TIMEOUT";
  if (endEv) {
    purgeActive = false;
    setStartTargetUs(ESC_SAFE_US);
    Serial.println(endEv);
    sdLogEvent(endEv);
    sendWebStatus();
  }
}

// Refusal reply: ERR:REFUSED|<REASON>|<command words without arguments>
void refuse(const char* reason, const char* kw) {
  char b[64];
  const int n = snprintf(b, sizeof(b), "ERR:REFUSED|%s|%s\r\n", reason, kw);
  Serial.write((const uint8_t*)b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
  snprintf(b, sizeof(b), "REFUSED %s %s", reason, kw);
  sdLogRefusal(b);
}

// Commands that add fuel/ignition are refused while a trip is latched or during the estop hold.
bool refuseEnergise(const char* kw) {
#if ECU_ENABLE_ARDUINO_OTA
  if (otaBusy) { refuse("OTA_BUSY", kw); return true; }   // network upload: loop() keeps every output off
#endif
  if (tripCode != 0) { refuse("TRIP_LATCHED", kw); return true; }
  if (estopHoldNow()) { refuse("ESTOP_HOLD", kw); return true; }
  return false;
}
// A5: fuel + ignition never start into a stationary engine. Rotation = the starter output drives the shaft or a
// trusted VALID RPM > 1000 (an untrusted or ambiguous signal is no proof).
bool refuseNoRotation(const char* kw) {
  if (startUs > ESC_SAFE_US || rpmV2.rotationProven()) return false;
  refuse("NO_ROTATION", kw);
  return true;
}
// Fuel commands also need a valid EGT reading.
bool refuseEgtInvalid(const char* kw) {
  egtRefresh();
  if (!egt.ok) { refuse("EGT_INVALID", kw); return true; }
  return false;
}
// Config / blocking commands are refused while anything runs (flash writes and long calls stall the loop).
bool refuseLive(const char* kw) {
  if (engineLive()) { refuse("ENGINE_LIVE", kw); return true; }
  return false;
}
// While ESC calibration runs every other output command is refused (a STOP command cancels it).
bool refuseDuringCal(const char* kw) {
  if (escCalActive) { refuse("ENGINE_LIVE", kw); return true; }
  return false;
}

// ESC throttle-range calibration: both ESCs 2000 us for up to 5 s, then 1000 us. Valves closed, igniter off.
void escCalBegin() {
  escCalActive = true; escCalStartMs = millis();
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  pumpUs = ESC_MAX_US; startUs = ESC_MAX_US;
  applyOutputs();
  Serial.println("WARNING: ESC CAL drives BOTH ESCs (pump + starter) to 2000us full throttle for 5 s. Valves closed, igniter off. Any stop command cancels.");
  Serial.println("ESC CAL: MAX 2000us. Auto-drop to MIN after 5s.");
  sdLogEvent("ESCCAL START");
}

void escCalEnd(const char* msg) {
  escCalActive = false;
  setPumpTargetUs(ESC_SAFE_US); setStartTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US; startUs = ESC_SAFE_US;
  applyOutputs();
  if (txRoom(48)) Serial.println(msg);
  sdLogEvent("ESCCAL END");
}

void updateEscCal() {
  if (!escCalActive) return;
  if (millis() - escCalStartMs >= ESC_CAL_MAX_HOLD_MS) { escCalEnd("ESC CAL: dropped to MIN 1000us (done)."); return; }
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  pumpUs = ESC_MAX_US; startUs = ESC_MAX_US;
}

// ---------------- Hard safety: panic / restart hooks, supervisor, task WDT ----------------
static_assert(IGN_ACTIVE_HIGH && VALVE_ACTIVE_HIGH, "safe-state register code assumes active-high igniter/valves");
#define ECU_BIT_LO(p) ((p) < 32 ? (1UL << ((p) & 31)) : 0UL)
#define ECU_BIT_HI(p) ((p) >= 32 ? (1UL << (((p) - 32) & 31)) : 0UL)
#define ECU_SAFE_MASK(SEL) (SEL(PIN_VALVE_1) | SEL(PIN_VALVE_2) | SEL(PIN_IGN) | SEL(PIN_ESC_PUMP) | SEL(PIN_ESC_START))

// Register-level: drive valves/igniter/ESC lines low and detach the ESC pads from LEDC.
// Only register writes + ROM calls: usable from the panic handler and before any driver is set up.
static void IRAM_ATTR ecuOutputsSafeRegs() {
  REG_WRITE(GPIO_OUT_W1TC_REG, ECU_SAFE_MASK(ECU_BIT_LO));
  REG_WRITE(GPIO_OUT1_W1TC_REG, ECU_SAFE_MASK(ECU_BIT_HI));
  esp_rom_gpio_connect_out_signal(PIN_ESC_PUMP,  SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(PIN_ESC_START, SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(PIN_VALVE_1,   SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(PIN_VALVE_2,   SIG_GPIO_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(PIN_IGN,       SIG_GPIO_OUT_IDX, false, false);
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void IRAM_ATTR ecuPanicSafe(arduino_panic_info_t*, void*) { ecuOutputsSafeRegs(); }
#endif
static void IRAM_ATTR ecuShutdownSafe() { ecuOutputsSafeRegs(); }

// Supervisor button sample: LOW only when all 4 reads are LOW (a short pulse cannot fake a press). Read instants in us;
// uneven, so that a spike train whose period (nearly) divides an even spacing cannot put a spike on every read.
static const uint8_t SUP_BTN_READ_US[4] = {0, 60, 99, 177};
static bool supButtonLow() {
  for (int i = 0; i < 4; i++) {
    if (i) delayMicroseconds(SUP_BTN_READ_US[i] - SUP_BTN_READ_US[i - 1]);
    if (digitalRead(PIN_BUTTON) != LOW) return false;
  }
  return true;
}

// esp_timer callback (CPU0): only GPIO/LEDC writes and flags; loop() does the rest. Cuts fuel/igniter when loop() stops
// beating, or on the E-stop button: two consecutive LOW samples, 50 ms apart, whatever loop() does (a button LOW since
// boot needs a release first). loop() reports the button cut once per press.
static void supervisorTick(void*) {
  if (supButtonLow()) { if (supBtnLow >= 0 && supBtnLow < 2) supBtnLow++; } else { supBtnLow = 0; supBtnHigh = true; }
  uint32_t beat = loopBeatMs;                       // read before millis(): difference never negative
  const uint32_t now = millis();
  int32_t age = (int32_t)(now - beat);
  const bool stall = age > (int32_t)SUP_STALL_MS;
  if (!stall && supBtnLow < 2) return;
  if (!fuelOn() && !ignCmd) return;
  // Flag first, outputs second: a flag is always set when the outputs are written (applyOutputs() relies on this order)
  if (stall && !supBtnCut) {                       // after a button cut the button press is the one report
    if (!supTrip) supStallMs = (uint32_t)age;
    supTrip = true;
  } else if (!stall && !supTrip) {
    if (!supBtnCut) { supBtnCutMs = now; supBtnHigh = false; }
    supBtnCut = true;
  }
  digitalWrite(PIN_VALVE_1, LOW); digitalWrite(PIN_VALVE_2, LOW); digitalWrite(PIN_IGN, LOW);
  escWriteUs(PIN_ESC_PUMP, LEDC_CH_PUMP, ESC_SAFE_US, escPumpPeriodUs);   // starter untouched (cooling)
}

static esp_timer_handle_t supTimer = NULL;
void startSupervisor() {
  esp_timer_create_args_t a = {};
  a.callback = supervisorTick;
  a.name = "ecu_sup";
  loopBeatMs = millis();
  if (esp_timer_create(&a, &supTimer) != ESP_OK || esp_timer_start_periodic(supTimer, SUP_PERIOD_US) != ESP_OK) {
    Serial.println("SUPERVISOR: start FAILED");
  }
}

void startLoopWdt() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t c = {};
  c.timeout_ms = LOOP_WDT_MS;
  c.idle_core_mask = 0;          // watch only the loop task (a slow SD card on CPU0 must not reboot a running engine)
  c.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&c) != ESP_OK) esp_task_wdt_init(&c);
#else
  esp_task_wdt_init(LOOP_WDT_MS / 1000, true);
  TaskHandle_t idle0 = xTaskGetIdleTaskHandleForCPU(0);
  if (idle0) esp_task_wdt_delete(idle0);
#endif
  enableLoopWDT();
  loopWdtOn = true;
}

// setup() delay that keeps the loop beat and the EGT reading fresh (EGT valid ~0.25 s after boot)
void setupDelay(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) { loopBeatMs = millis(); updateEgt(); delay(10); }
  loopBeatMs = millis();
}

const char* resetReasonName() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXT";
    case ESP_RST_SW:        return "SW";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "OTHER";
  }
}

// ---------------- Serial console ----------------
// Strict decimal integer: optional sign and 1..9 digits, nothing else.
bool parseIntStrict(const char* s, long& out) {
  if (s == NULL) return false;
  bool neg = (*s == '-');
  if (*s == '-' || *s == '+') s++;
  if (*s == '\0') return false;
  long v = 0; int nd = 0;
  for (; *s; s++) {
    if (*s < '0' || *s > '9' || ++nd > 9) return false;
    v = v * 10 + (*s - '0');
  }
  out = neg ? -v : v;
  return true;
}

// cmd is exactly kw, or kw + ' ' + argument (arg = argument, trimmed)
bool cmdArg(const String& cmd, const char* kw, String& arg) {
  size_t n = strlen(kw);
  if (!cmd.startsWith(kw)) return false;
  if (cmd.length() == n) { arg = ""; return true; }
  if (cmd[n] != ' ') return false;
  arg = cmd.substring(n + 1); arg.trim();
  return true;
}

bool argIntInRange(const String& arg, long lo, long hi, long& out) {
  long v;
  if (!parseIntStrict(arg.c_str(), v) || v < lo || v > hi) return false;
  out = v;
  return true;
}

// Strict decimal number: the whole token must be a finite number (no "nan"/"inf"/hex/trailing garbage).
bool parseFloatStrict(const char* s, float& out) {
  if (s == NULL || *s == '\0') return false;
  for (const char* q = s; *q; q++) {
    char c = *q;
    if (!((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E')) return false;
  }
  char* end = NULL;
  float v = strtof(s, &end);
  if (end == s || *end != '\0' || !isfinite(v)) return false;
  out = v;
  return true;
}

// Argument after <prefix>, strict, within [lo, hi].
bool argFloatInRange(const String& cmd, const char* prefix, float lo, float hi, float& out) {
  String a = cmd.substring(strlen(prefix)); a.trim();
  float v;
  if (!parseFloatStrict(a.c_str(), v) || v < lo || v > hi) return false;
  out = v;
  return true;
}

static const char HELP_TEXT[] =
    "===== ECU Manual V1 - commands (VER " ECU_FW_VERSION ", PROTO 2) =====\r\n"
    "starter <1000..2000>|off | pump <1000..2000>|off | ign on|off | valve1 on|off | valve2 on|off\r\n"
    "estop | coolstop          -> fuel + igniter off, cooling purge while hot\r\n"
    "alloff | stop | off | shutdown -> every output off at once incl. starter, NO cooling purge (estop purges)\r\n"
    "ack                       -> clear the latched trip (fuel off)\r\n"
    "status | showcfg | getcfg | sdstatus | sdtest | wifi status\r\n"
    "rpmdetail | rpmdetail on|off | rpmreset\r\n"
    "set ppr 1|2 | set rpmedge rising|falling\r\n"
    "set rpmfilter <20..250>    -> RPM minimum pulse width (us), clamped by maxrpm/ppr\r\n"
    "set pegtmax|egtmax <300..1200> | set maxrpm <5000..250000>\r\n"
    "set startset|pumpset <1000..2000> | set startstep|pumpstep <1..100>\r\n"
    "set linktimeout <0|1000..10000> -> ms without hb before E04 (0 = off)\r\n"
    "set pumpramp on|off | set starterramp on|off | set sdlog on|off\r\n"
    "esccal start | esccal cancel -> both ESCs 2000 us for 5 s, then 1000 us\r\n"
    "savecfg -> NVS + export /ECUCFG.TXT (no WiFi password) | loadcfg -> import /ECUCFG.TXT to RAM + NVS\r\n"
    "set wifi <ssid> <password> | set wifi \"<ssid>\" <password> | set wifi off | wifi scan\r\n"
    "ota check [force] | ota confirm [force] (30 s window; force skips the EGT check) | ota cancel | set ota url <url>\r\n"
#if ECU_ENABLE_ARDUINO_OTA
    "set ota on|off -> ArduinoOTA network upload (bench build, password)\r\n"
#endif
    "hb -> dashboard heartbeat (no reply; the first one arms the link watchdog)\r\n"
    "Refused while the engine runs: set ppr|rpmfilter|rpmedge|wifi|ota|sdlog, wifi scan, ota check|confirm,\r\n"
    "  savecfg, loadcfg, esccal start, rpmreset, rpmdetail on\r\n";

// The help text is long: printed only when it fits the free TX ring and leaves the ERR:/EV: reserve free.
void printHelp() {
  if (!txRoom(sizeof(HELP_TEXT) + 16)) { TX_LIT("help: serial output busy - send help again.\r\n"); return; }
  Serial.write((const uint8_t*)HELP_TEXT, sizeof(HELP_TEXT) - 1);
}

// ---------------- Telemetry lines ----------------
// Built in tline and sent with one Serial.write (a print from another task cannot split a line). loop task only.
struct LineBuf {
  char b[640];
  size_t n = 0;
  __attribute__((format(printf, 2, 3))) void add(const char* fmt, ...) {
    if (n >= sizeof(b) - 1) return;
    va_list ap;
    va_start(ap, fmt);
    const int k = vsnprintf(b + n, sizeof(b) - n, fmt, ap);
    va_end(ap);
    if (k > 0) n = (n + (size_t)k < sizeof(b)) ? n + (size_t)k : sizeof(b) - 1;
  }
  void send() { Serial.write((const uint8_t*)b, n); n = 0; }
};
static LineBuf tline;

// EGT=<c>C or ERR(<fault>) | dEGT=<C/s> (0.0 when invalid or no gradient) [| PEGT=<c> (= EGT without gradient) or -]
static void addEgtFields(bool pegt) {
  LineBuf& t = tline;
  egtRefresh();
  if (egt.ok) t.add("EGT=%.1fC", (double)egt.c); else t.add("EGT=ERR(%s)", egtGuard.faultText());
  t.add(" | dEGT=%.1f", isfinite(egt.gradientCps) ? (double)egt.gradientCps : 0.0);
  if (!pegt) return;
  if (egt.ok && isfinite(egt.cProjected3s)) t.add(" | PEGT=%.1f", (double)egt.cProjected3s); else t.add(" | PEGT=-");
}

// RPM= validated (STALE: held, LOST/NONE: 0) | FRPM= smoothed | RRPM= raw edge rate | SIG= | RNOISE=, then the outputs
static void addRpmOutputFields() {
  LineBuf& t = tline;
  t.add(" | RPM=%ld | FRPM=%ld | RRPM=%ld | SIG=%s | RNOISE=%s", rpmL(rpmV2.rpm()), rpmL(rpmV2.rpmSmoothed()),
        rpmL(rpmV2.rpmRaw()), rpmV2.sigName(), rpmV2.noiseName());
  t.add(" | PUMP=%dus | START=%dus | IGN=%d | V1=%d | V2=%d | SD=%s", pumpUs, startUs, (int)ignCmd, (int)valve1Cmd,
        (int)valve2Cmd, sdStateText());
}

static void addWifiField() {
  LineBuf& t = tline;
  if (WiFi.status() == WL_CONNECTED) {
    const IPAddress ip = WiFi.localIP();
    t.add(" | WIFI=%u.%u.%u.%u", (unsigned)ip[0], (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3]);
  } else {
    t.add(" | WIFI=%s", wifiConnecting ? "CONNECTING" : "OFF");
  }
}

bool sendWebStatus() {
  if (!txRoom(sizeof(tline.b))) return false;   // skipped while TX is busy (the next one follows)
  LineBuf& t = tline;
  t.n = 0;
  t.add("WEB_DATA|");
  addEgtFields(true);
  addRpmOutputFields();
  t.add(" | ALEARN=0/0 | PRAMP=%d | SRAMP=%d", (int)pumpRampEnabled, (int)starterRampEnabled);   // ALEARN: old dashboards
  if (otaUpdatePending) {
    const uint32_t s = (millis() - otaNoticeStartMs) / 1000, w = OTA_PENDING_MS / 1000;
    t.add(" | OTA=PENDING_%luS", (unsigned long)(s >= w ? 0 : w - s));
  } else {
#if ECU_ENABLE_ARDUINO_OTA
    t.add(" | OTA=%s", otaEnabled ? (otaBusy ? "BUSY" : "READY") : "OFF");
#else
    t.add(" | OTA=OFF");
#endif
  }
  addWifiField();
  t.add(" | VER=" ECU_FW_VERSION " | PROTO=2 | TRIP=%s | LINK=%s | PURGE=%d | LIVE=%d | RQ=%u | REDGE=%lu | LOOP=%lu\r\n",
        tripName(), linkStateName(), (int)purgeActive, (int)engineLive(), (unsigned)rpmV2.quality(),
        (unsigned long)rpmV2.edgesPerSec(), (unsigned long)loopMaxMs);
  t.send();
  return true;
}

// Copy for a CONFIG_DATA field: '|' (field separator) and non-printable characters become '?'
static void cfgFieldCopy(char* out, size_t cap, const char* s) {
  size_t i = 0;
  for (; s[i] && i + 1 < cap; i++) {
    unsigned char c = (unsigned char)s[i];
    out[i] = (c == '|' || c < 32 || c > 126) ? '?' : (char)c;
  }
  out[i] = '\0';
}

// One line, one write
void sendWebConfig() {
  char ssid[sizeof(wifiSsid)], url[sizeof(otaUrl)], line[512];
  cfgFieldCopy(ssid, sizeof(ssid), wifiSsid);
  cfgFieldCopy(url, sizeof(url), otaUrl);
  const int n = snprintf(line, sizeof(line),
           "CONFIG_DATA|START_SET=%d | PUMP_SET=%d | START_STEP=%d | PUMP_STEP=%d | PEGT_MAX=%.1f | EGT_MAX=%.1f | MAX_RPM=%.0f"
           " | WIFI_SSID=%s | OTA_URL=%s | PPR=%u | RPM_FILTER=%lu | RPM_EDGE=%s | LINK_TO=%lu | PROTO=2 | BUILD=%s\r\n",
           startSetUs, pumpSetUs, startStepUs, pumpStepUs, (double)pegtLimit, (double)egtMaxLimit, (double)maxRpmLimit,
           ssid, url, (unsigned)rpmV2.ppr(), (unsigned long)rpmV2.minPulseUs(), rpmEdgeName(), (unsigned long)linkTimeoutMs,
           buildId);
  if (n > 0) Serial.write((const uint8_t*)line, (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1);
}

// "status": the WEB_DATA fields EGT..SD (no PEGT) + trip, link, purge, live, WiFi and build
void printStatus() {
  LineBuf& t = tline;
  t.n = 0;
  addEgtFields(false);
  addRpmOutputFields();
  t.add(" | TRIP=%s | LINK=%s | PURGE=%d | LIVE=%d", tripName(), linkStateName(), (int)purgeActive, (int)engineLive());
  addWifiField();
  t.add(" | BUILD=%s | txmin=%d | rxdrop=%lu\r\n", buildId, txMinFree, (unsigned long)rxBusyTotal);
  t.send();
}

static const char* rpmStateName() {
  switch (rpmV2.state()) {
    case RpmV2::VALID: return "VALID";
    case RpmV2::STALE: return "STALE";
    case RpmV2::LOST_NOISY: return "LOST_NOISY";
    default: return "NO_SIGNAL";
  }
}

// Diagnostic line (one write): validity, both pulse trains, rates, floors, counters since rpmreset / rpmdetail on.
void printRpmDetail() {
  char b[560];
  snprintf(b, sizeof(b),
           "RPM_DETAIL= state=%s SIG=%s RNOISE=%s shape=%s RPM=%ld FRPM=%ld RRPM=%ld | trainA=%ld trainB=%ld e06=%ld fast=%ld"
           " | trusted=%d ambig=%d rotation=%d qualified=%d lastValid=%ld w07=%d | Q=%u%% edges/s=%lu pulses/s=%lu short/s=%lu"
           " per=%luus relFloor=%luus | filter=%luus (req %luus%s) ppr=%u edge=%s | edges=%lu pulses=%lu short=%lu"
           " storm=%lu irqMasked=%d svcGapMax=%luus\r\n",
           rpmStateName(), rpmV2.sigName(), rpmV2.noiseName(), rpmV2.shapeName(), rpmL(rpmV2.rpm()),
           rpmL(rpmV2.rpmSmoothed()), rpmL(rpmV2.rpmRaw()), rpmL(rpmV2.rpmCfgFloor()), rpmL(rpmV2.rpmRelFloor()),
           rpmL(rpmV2.e06Rpm()), rpmL(rpmV2.fastRpm()), (int)rpmV2.trusted(), (int)rpmV2.ambiguous(),
           (int)rpmV2.rotationProven(), (int)rpmV2.engineQualified(), rpmL(rpmV2.lastValidRpm()), (int)rpmV2.w07Active(),
           (unsigned)rpmV2.quality(), (unsigned long)rpmV2.edgesPerSec(), (unsigned long)rpmV2.pulsesPerSec(),
           (unsigned long)rpmV2.shortRunsPerSec(), (unsigned long)rpmV2.medianPeriodUs(), (unsigned long)rpmV2.floorUs(),
           (unsigned long)rpmV2.minPulseUs(), (unsigned long)rpmV2.requestedMinPulseUs(),
           rpmV2.minPulseClamped() ? ", clamped by limit/ppr" : "", (unsigned)rpmV2.ppr(), rpmV2.risingEdge() ? "RISING" : "FALLING",
           (unsigned long)rpmV2.edgeCount(), (unsigned long)rpmV2.pulseCount(), (unsigned long)rpmV2.shortRunCount(),
           (unsigned long)rpmV2.stormCount(), (int)rpmV2.irqMasked(), (unsigned long)rpmSvcGapMaxUs);
  if (txRoom(strlen(b))) Serial.print(b);
}

void showCfg() {
  char ssid[sizeof(wifiSsid)], b[900];
  cfgFieldCopy(ssid, sizeof(ssid), wifiSsid);
  const int n = snprintf(b, sizeof(b),
           "===== SETUP (NVS = boot config; savecfg = NVS + SD export, loadcfg = SD import) =====\r\n"
           "pegtmax=%.1f C | egtmax=%.1f C | maxrpm=%.0f | linktimeout=%lu ms\r\n"
           "startset=%d us | pumpset=%d us | startstep=%d us | pumpstep=%d us | pumpramp=%d | starterramp=%d\r\n"
           "ppr=%d\r\nrpmfilter=%lu us (effective %lu%s\r\nrpmedge=%s\r\nwifi ssid=%s | ota url=%s\r\n"
           "ESC period pump/start=%.1f/%.1f us\r\nSD=%s | BUILD=%s | VER=" ECU_FW_VERSION " | NVS %s\r\n=================\r\n",
           (double)pegtLimit, (double)egtMaxLimit, (double)maxRpmLimit, (unsigned long)linkTimeoutMs,
           startSetUs, pumpSetUs, startStepUs, pumpStepUs, (int)pumpRampEnabled, (int)starterRampEnabled,
           (int)pulsesPerRev, (unsigned long)rpmMinPulseUs, (unsigned long)rpmV2.minPulseUs(),
           rpmV2.minPulseClamped() ? " us, clamped by maxrpm/ppr)" : " us)", rpmEdgeName(), ssid[0] ? ssid : "-",
           otaUrl[0] ? otaUrl : "-", escPumpPeriodUs, escStartPeriodUs, sdStateText(), buildId,
           cfgDirty ? "write pending (engine live)" : "up to date");
  if (n > 0) Serial.write((const uint8_t*)b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
}

void handleCommand(String cmd) {
  cmdWasUnknown = false;
  cmd.trim();
  String raw = cmd;      // original case: arguments of "set wifi" and "set ota url|host"
  cmd.toLowerCase();     // keywords are case-insensitive
  if (!cmd.length()) return;

  // Any STOP command ends an ESC calibration first (both ESCs back to 1000 us at once)
  bool calCancelled = false;
  if (escCalActive && isStopText(cmd.c_str(), cmd.length())) { escCalEnd("ESC CAL cancelled."); calCancelled = true; }

  String a;   // argument of a matched "<keyword> <argument>" command
  if (cmd == "help") { printHelp(); return; }
  if (cmd == "status") { printStatus(); return; }
  if (cmd == "showcfg" || cmd == "cfg") { showCfg(); return; }
  if (cmd == "getcfg") { sendWebConfig(); return; }
  if (cmd == "rpmdetail") { printRpmDetail(); return; }
  if (cmd == "rpmdetail on") { if (refuseLive("rpmdetail on")) return; rpmDetailMode = true; rpmResetStats(); Serial.println("RPM detail ON."); return; }
  if (cmd == "rpmdetail off") { rpmDetailMode = false; Serial.println("RPM detail OFF."); return; }
  if (cmd == "rpmreset") { if (refuseLive("rpmreset")) return; rpmResetStats(); Serial.println("RPM stats reset."); return; }

  // RPM sensor setup: refused while live. configChanged() -> validateConfig() -> rpmApplyConfig(): a ppr/edge change
  // resets the measurement, a filter change keeps it.
  if (cmdArg(cmd, "set rpmfilter", a)) {
    if (refuseLive("set rpmfilter")) return;
    long f;
    if (!argIntInRange(a, RPM_FILTER_MIN_US, RPM_FILTER_MAX_US, f)) { refuse("RANGE", "set rpmfilter"); return; }
    rpmMinPulseUs = (uint32_t)f;
    configChanged("set"); Serial.print("rpmFilterUs="); Serial.println(f); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set rpmedge", a)) {
    if (refuseLive("set rpmedge")) return;
    if (a == "rising") rpmEdgeMode = RISING;
    else if (a == "falling") rpmEdgeMode = FALLING;
    else { Serial.println("ERROR: set rpmedge rising|falling"); return; }
    configChanged("set");
    Serial.print("rpmEdge="); Serial.println(rpmEdgeName()); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set ppr", a)) {
    if (refuseLive("set ppr")) return;
    long p;
    if (!argIntInRange(a, 1, 2, p)) { refuse("RANGE", "set ppr"); return; }
    pulsesPerRev = (uint8_t)p; configChanged("set"); Serial.println("OK"); sendWebConfig(); return;
  }
  // Limit / step setters: allowed while live (RAM at once, NVS write deferred until the engine is not live)
  if (cmdArg(cmd, "set startset", a)) {
    long v;
    if (!argIntInRange(a, ESC_MIN_US, ESC_MAX_US, v)) { refuse("RANGE", "set startset"); return; }
    startSetUs = (int)v;
    configChanged("set"); Serial.print("startSetUs="); Serial.println(startSetUs); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set pumpset", a)) {
    long v;
    if (!argIntInRange(a, ESC_MIN_US, ESC_MAX_US, v)) { refuse("RANGE", "set pumpset"); return; }
    pumpSetUs = (int)v;
    configChanged("set"); Serial.print("pumpSetUs="); Serial.println(pumpSetUs); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set startstep", a)) {
    long v;
    if (!argIntInRange(a, 1, 100, v)) { refuse("RANGE", "set startstep"); return; }
    startStepUs = (int)v;
    configChanged("set"); Serial.print("startStepUs="); Serial.println(startStepUs); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set pumpstep", a)) {
    long v;
    if (!argIntInRange(a, 1, 100, v)) { refuse("RANGE", "set pumpstep"); return; }
    pumpStepUs = (int)v;
    configChanged("set"); Serial.print("pumpStepUs="); Serial.println(pumpStepUs); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set linktimeout", a)) {
    long v;
    if (!parseIntStrict(a.c_str(), v) || !linkTimeoutValid(v)) { refuse("RANGE", "set linktimeout"); return; }
    linkTimeoutMs = (uint32_t)v;
    configChanged("set"); Serial.print("linkTimeoutMs="); Serial.println(linkTimeoutMs);
    if (linkTimeoutMs == 0 && linkArmed) linkDisarm();
    sendWebConfig(); return;
  }
  if (cmd.startsWith("set pegtmax ") || cmd == "set pegtmax") {
    float v;
    if (!argFloatInRange(cmd, "set pegtmax", 300.0f, 1200.0f, v)) { refuse("RANGE", "set pegtmax"); return; }
    pegtLimit = v;
    configChanged("set");
    Serial.print("pegtLimit="); Serial.println(pegtLimit, 1); sendWebConfig(); return;
  }
  if (cmd.startsWith("set egtmax ") || cmd == "set egtmax") {
    float v;
    if (!argFloatInRange(cmd, "set egtmax", 300.0f, 1200.0f, v)) { refuse("RANGE", "set egtmax"); return; }
    egtMaxLimit = v;
    configChanged("set");
    Serial.print("egtMaxLimit="); Serial.println(egtMaxLimit, 1); sendWebConfig(); return;
  }
  if (cmd.startsWith("set maxrpm ") || cmd == "set maxrpm") {
    float v;
    if (!argFloatInRange(cmd, "set maxrpm", 5000.0f, 250000.0f, v)) { refuse("RANGE", "set maxrpm"); return; }
    maxRpmLimit = v;
    configChanged("set");
    Serial.print("maxRpmLimit="); Serial.println(maxRpmLimit, 0); sendWebConfig(); return;
  }
  if (cmd == "set rpmcal on" || cmd == "set rpmcal off") { Serial.println("RPM CAL: no-op (RPM v2)"); return; }

  if ((cmd == "set pumpramp on" || cmd == "set pumpramp off" || cmd == "set starterramp on" || cmd == "set starterramp off") &&
      refuseDuringCal(cmd.c_str())) return;
  if (cmd == "set pumpramp on") { pumpRampEnabled = true; Serial.println("PUMP RAMP ON"); sendWebStatus(); return; }
  if (cmd == "set pumpramp off") { pumpRampEnabled = false; pumpUs = pumpTargetUs; Serial.println("PUMP RAMP OFF"); sendWebStatus(); return; }
  if (cmd == "set starterramp on") { starterRampEnabled = true; Serial.println("STARTER RAMP ON"); sendWebStatus(); return; }
  if (cmd == "set starterramp off") { starterRampEnabled = false; startUs = startTargetUs; Serial.println("STARTER RAMP OFF"); sendWebStatus(); return; }

  if (cmd == "sdstatus") { printSdStatus(); return; }
  if (cmd == "sdtest") { Serial.println(sdLogEvent("SD_TEST_MARK") ? "SD test mark logged." : "SD test: not logged (SD log off, not running or queue full)."); return; }
  if ((cmd == "set sdlog on" || cmd == "set sdlog off") && refuseLive(cmd.c_str())) return;
  if (cmd == "set sdlog on") {
    sdLoggingEnabled = true; Serial.println("SD log ON");
    if (sdQueue == NULL) initSdLogging(); else sdLogEvent("SD_LOG_ON");   // no card at boot: start the logger now
    return;
  }
  if (cmd == "set sdlog off") { sdLogEvent("SD_LOG_OFF"); sdLoggingEnabled = false; Serial.println("SD log OFF"); return; }

  // set wifi <ssid> <password> | set wifi "<ssid with spaces>" <password> | set wifi off. Arguments keep their case.
  if (cmdArg(cmd, "set wifi", a)) {
    if (refuseLive("set wifi")) return;
    if (a == "off" || a == "disconnect") {
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      wifiConnecting = false;
      wifiSsid[0] = '\0'; wifiPass[0] = '\0';
      configChanged("set");
      Serial.println("WIFI: Disconnected & saved.");
      sendWebStatus();
      return;
    }
    String args = raw.substring(9); args.trim();
    String ssid, pass;
    if (args.length() && args[0] == '"') {
      int q = args.indexOf('"', 1);
      if (q < 0) { refuse("RANGE", "set wifi"); return; }
      ssid = args.substring(1, q);
      pass = args.substring(q + 1);
    } else {
      int sp = args.indexOf(' ');
      ssid = (sp < 0) ? args : args.substring(0, sp);
      pass = (sp < 0) ? String("") : args.substring(sp + 1);
    }
    unsigned int k = 0;
    while (k < pass.length() && pass[k] == ' ') k++;
    if (k) pass = pass.substring(k);   // password = rest of the line, verbatim
    if (ssid.length() == 0 || ssid.length() >= sizeof(wifiSsid) || pass.length() >= sizeof(wifiPass)) { refuse("RANGE", "set wifi"); return; }
    ssid.toCharArray(wifiSsid, sizeof(wifiSsid));
    pass.toCharArray(wifiPass, sizeof(wifiPass));
    configChanged("set");
    connectWifi();
    sendWebStatus();
    return;
  }
  if (cmd == "wifi status") {
    Serial.print("WIFI: ");
    if (WiFi.status() == WL_CONNECTED) {
      Serial.print("CONNECTED | IP="); Serial.print(WiFi.localIP());
      Serial.print(" | RSSI="); Serial.print(WiFi.RSSI()); Serial.println(" dBm");
    } else {
      Serial.println(wifiConnecting ? "CONNECTING..." : "DISCONNECTED");
    }
    return;
  }
  if (cmd == "wifi scan" || cmd == "scan wifi") {
    if (refuseLive("wifi scan")) return;
    Serial.println("WIFI: Starting async scan...");
    WiFi.mode(WIFI_STA);
    WiFi.scanNetworks(true);
    wifiScanRequested = true;
    wifiScanStartMs = millis();
    return;
  }

  // ota check / ota confirm [force]: both block loop() for seconds. Refused while live; with the EGT invalid or above
  // 100 C refused unless "force" (the operator may need the cooling purge meanwhile).
  const bool otaChk = cmd == "ota check" || cmd == "set ota check" || cmd == "check ota" || cmd == "ota check force" || cmd == "set ota check force";
  if (otaChk || cmd == "ota confirm" || cmd == "set ota confirm" || cmd == "ota confirm force" || cmd == "set ota confirm force") {
    const char* kw = otaChk ? "ota check" : "ota confirm";
    if (refuseLive(kw)) return;
    if (!cmd.endsWith(" force")) {   // "force" skips only the EGT check, never the live check
      egtRefresh();
      if (!egt.ok) { refuse("EGT_INVALID", kw); return; }
      if (egt.c > 100.0f) { refuse("ENGINE_HOT", kw); return; }
    }
    if (otaChk) { otaSay("Manual check requested by user..."); checkHttpOta(false); return; }
    otaCancelOnUrlChange();
    if (!otaUrl[0]) { otaResult("EV:OTA_ERR|NO_URL", "OTA URL empty (set ota url <url>)."); return; }
    if (!otaUpdatePending) { otaSay("No update pending to confirm."); return; }
    otaUpdatePending = false;
    otaSay("User CONFIRMED! Starting update...");
    performHttpOtaUpdate();
    return;
  }
  if (cmd == "ota cancel" || cmd == "set ota cancel") {
    if (otaUpdatePending) {
      otaUpdatePending = false;
      Serial.println("HTTP OTA: CANCELED by user.");
      Serial.println("EV:OTA_CANCELED");
      sendWebStatus();
    } else {
      Serial.println("HTTP OTA: No update pending.");
    }
    return;
  }
  if (cmd == "set ota on" || cmd == "set ota off") {   // ArduinoOTA network upload (bench mode)
#if ECU_ENABLE_ARDUINO_OTA
    if (cmd == "set ota off") {
      otaWantOn = false;
      Serial.println(otaBusy ? "OTA: upload in progress - listener stops after it." : "OTA: Disabled.");
      return;
    }
    if (refuseLive("set ota on")) return;
    if (WiFi.status() != WL_CONNECTED) { Serial.println("OTA: Cannot enable - WiFi not connected."); return; }
    startArduinoOta();
    Serial.println("OTA: Enabled (password protected, uploads accepted only while nothing runs).");
#else
    refuse("DISABLED", "set ota");
#endif
    return;
  }
  if (cmd.startsWith("set ota host ") || cmd.startsWith("set ota url ")) {
    const char* kw = cmd.startsWith("set ota host ") ? "set ota host" : "set ota url";
    if (refuseLive(kw)) return;
    String h = raw.substring(strlen(kw) + 1);   // original case
    h.trim();
    if (h.length() >= sizeof(otaUrl)) { refuse("RANGE", kw); return; }
    if (h.length() > 0) {
      h.toCharArray(otaUrl, sizeof(otaUrl));
      otaCancelOnUrlChange();                   // a pending update was found at the old URL
      configChanged("set");
      Serial.println("HTTP OTA: Host URL set to -> " + String(otaUrl));
      sendWebConfig();
    }
    return;
  }

  if (cmd.startsWith("starter ")) {
    // Never refused by latch/hold (cooling air). Any starter command takes over from the automatic purge.
    String arg = cmd.substring(String("starter ").length()); arg.trim();
    if (arg == "off") { purgeActive = false; setStartTargetUs(ESC_SAFE_US); applyOutputs(); sdLogEvent("STARTER OFF"); if (txRoom(13)) TX_LIT("STARTER OFF\r\n"); return; }
    long v;
    if (!argIntInRange(arg, ESC_MIN_US, ESC_MAX_US, v)) { refuse("RANGE", "starter"); return; }
    if (refuseDuringCal("starter")) return;
    int us = (int)v;
#if ECU_ENABLE_ARDUINO_OTA
    if (us > ESC_SAFE_US && otaBusy) { refuse("OTA_BUSY", "starter"); return; }
#endif
    purgeActive = false;
    setStartTargetUs(us); applyOutputs();
    char ev[24]; snprintf(ev, sizeof(ev), "STARTER %d", us); sdLogEvent(ev);
    Serial.print("STARTER="); Serial.println(us); return;
  }
  if (cmd.startsWith("pump ")) {
    String arg = cmd.substring(String("pump ").length()); arg.trim();
    if (arg == "off") {
      setPumpTargetUs(ESC_SAFE_US);
      pumpUs = ESC_SAFE_US; // Ngắt Bơm ngay lập tức
      bool wasValveOpen = valve1Cmd || valve2Cmd;
      valve1Cmd = false; valve2Cmd = false;
      applyOutputs();
      sdLogEvent("PUMP OFF");
      if (wasValveOpen) TX_LIT("EV:A01\r\n");
      else if (txRoom(10)) TX_LIT("PUMP OFF\r\n");
      sendWebStatus();
      return;
    }
    long v;
    if (!argIntInRange(arg, ESC_MIN_US, ESC_MAX_US, v)) { refuse("RANGE", "pump"); return; }
    int us = (int)v;
    if (refuseDuringCal("pump")) { sendWebStatus(); return; }
    if (us > ESC_SAFE_US && refuseEnergise("pump")) { sendWebStatus(); return; }
    // EGT not valid: no added fuel (lowering a running pump stays allowed)
    if (us > ESC_SAFE_US && us > pumpTargetUs && refuseEgtInvalid("pump")) { sendWebStatus(); return; }

    // KHÓA AN TOÀN: Không cho bật Bơm nếu cả 2 van nhiên liệu đang đóng
    if (us > ESC_SAFE_US && !valve1Cmd && !valve2Cmd) {
      Serial.println("ERR:E01");
      sdLogEvent("ERR:E01|PUMP_NO_VALVE");
      sendWebStatus();
      return;
    }
    // A5: starting the pump with the igniter on needs rotation (a running pump may always be changed)
    if (us > ESC_SAFE_US && pumpTargetUs <= ESC_SAFE_US && ignCmd && refuseNoRotation("pump")) { sendWebStatus(); return; }

    setPumpTargetUs(us);
    bool a01 = false;
    if (pumpTargetUs <= ESC_SAFE_US) {
      pumpUs = ESC_SAFE_US;
      a01 = valve1Cmd || valve2Cmd;
      valve1Cmd = false; valve2Cmd = false;
    }
    applyOutputs();
    if (a01) TX_LIT("EV:A01\r\n");
    char ev[24]; snprintf(ev, sizeof(ev), "PUMP %d", us); sdLogEvent(ev);
    const int k = snprintf(ev, sizeof(ev), "PUMP=%d\r\n", us);
    if (txRoom((size_t)k)) Serial.write((const uint8_t*)ev, (size_t)k);
    return;
  }
  if (cmd == "ign on")  {
    if (refuseDuringCal("ign on") || refuseEnergise("ign on")) { sendWebStatus(); return; }
    // A5: igniter on while fuel flows (pump target > 1000 and a valve open) needs rotation
    if (pumpTargetUs > ESC_SAFE_US && (valve1Cmd || valve2Cmd) && refuseNoRotation("ign on")) { sendWebStatus(); return; }
    ignCmd = true;  applyOutputs(); sdLogEvent("IGN ON");  Serial.println("IGN ON");  return;
  }
  if (cmd == "ign off") { ignCmd = false; applyOutputs(); sdLogEvent("IGN OFF"); if (txRoom(9)) TX_LIT("IGN OFF\r\n"); return; }
  if (cmd == "valve1 on")  { if (refuseDuringCal("valve1 on") || refuseEnergise("valve1 on") || refuseEgtInvalid("valve1 on")) { sendWebStatus(); return; } valve1Cmd = true;  applyOutputs(); sdLogEvent("VALVE1 ON");  Serial.println("VALVE1 ON");  return; }
  if (cmd == "valve1 off" || cmd == "valve2 off") {   // outputs first, then log / print
    const bool one = cmd[5] == '1';
    if (one) valve1Cmd = false; else valve2Cmd = false;
    const bool a02 = !valve1Cmd && !valve2Cmd && pumpTargetUs > ESC_SAFE_US;   // last valve closed: pump off too
    if (a02) { setPumpTargetUs(ESC_SAFE_US); pumpUs = ESC_SAFE_US; }
    applyOutputs();
    sdLogEvent(one ? "VALVE1 OFF" : "VALVE2 OFF");
    if (a02) TX_LIT("EV:A02\r\n");
    else if (txRoom(12)) Serial.write((const uint8_t*)(one ? "VALVE1 OFF\r\n" : "VALVE2 OFF\r\n"), 12);
    sendWebStatus(); return;
  }
  if (cmd == "valve2 on")  { if (refuseDuringCal("valve2 on") || refuseEnergise("valve2 on") || refuseEgtInvalid("valve2 on")) { sendWebStatus(); return; } valve2Cmd = true;  applyOutputs(); sdLogEvent("VALVE2 ON");  Serial.println("VALVE2 ON");  return; }

  if (cmd == "esccal start") {
    if (refuseEnergise("esccal start") || refuseLive("esccal start")) return;
    escCalBegin(); return;
  }
  if (cmd == "esccal cancel" || cmd == "esccal off") {
    if (!calCancelled && txRoom(22)) TX_LIT("ESC CAL: not active.\r\n");   // when active it was cancelled above
    return;
  }

  if (cmd == "estop" || cmd == "coolstop") {
    emergencyStop("CMD"); return;   // prints the single EV:A03|.. / EV:A04 line
  }
  if (cmd == "alloff" || cmd == "stop" || cmd == "off" || cmd == "shutdown") {
    allOffReport("CMD"); return;
  }
  if (cmd == "ack") {
    if (fuelOn()) { refuse("ENGINE_LIVE", "ack"); return; }
    char ev[16];
    if (tripCode) snprintf(ev, sizeof(ev), "EV:ACK|E%02u", (unsigned)tripCode);
    else snprintf(ev, sizeof(ev), "EV:ACK|NONE");
    tripCode = 0; trip2Logged = 0;
    rpmV2.clearTrips();
    Serial.println(ev);
    sdLogPrio(ev);
    sendWebStatus();
    return;
  }
  if (cmd == "savecfg") { 
    if (refuseLive("savecfg")) return;
    if (saveConfigToSd()) {
      sendWebStatus();
    }
    return; 
  }
  if (cmd == "loadcfg") { 
    if (refuseLive("loadcfg")) return;
    if (loadConfigFromSd()) { 
      saveConfigToNvs();   // explicit import: SD -> RAM + NVS (never sets an output); RPM module updated by validateConfig
      Serial.println("Config reloaded."); 
      sendWebConfig();     // Gửi CONFIG_DATA để cập nhật Text Box
      sendWebStatus();     // Gửi WEB_DATA để UI đồng bộ thanh trượt
    } else {
      Serial.println("Config reload failed!");
    }
    return; 
  }
  cmdWasUnknown = true;
  TX_LIT("Unknown command. Type help\r\n");
}

// ---------------- setup / loop ----------------
static const uint32_t STATUS_PRINT_MS = 250;
uint32_t lastStatusPrintMs = 0;

void initButtonState();

void setup() {
  // Outputs safe FIRST, before any Serial/SD/NVS/WiFi work: a CPU-only reset (panic, WDT, esp_restart)
  // keeps GPIO levels and the LEDC pulse trains running.
  ecuOutputsSafeRegs();
  pinMode(PIN_IGN, OUTPUT);       digitalWrite(PIN_IGN, LOW);
  pinMode(PIN_VALVE_1, OUTPUT);   digitalWrite(PIN_VALVE_1, LOW);
  pinMode(PIN_VALVE_2, OUTPUT);   digitalWrite(PIN_VALVE_2, LOW);
  pinMode(PIN_ESC_PUMP, OUTPUT);  digitalWrite(PIN_ESC_PUMP, LOW);
  pinMode(PIN_ESC_START, OUTPUT); digitalWrite(PIN_ESC_START, LOW);
  escPumpPeriodUs  = escAttach(PIN_ESC_PUMP, LEDC_CH_PUMP);
  escWriteUs(PIN_ESC_PUMP, LEDC_CH_PUMP, ESC_ARM_US, escPumpPeriodUs);
  escStartPeriodUs = escAttach(PIN_ESC_START, LEDC_CH_START);
  escWriteUs(PIN_ESC_START, LEDC_CH_START, ESC_ARM_US, escStartPeriodUs);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  set_arduino_panic_handler(ecuPanicSafe, NULL);
#endif
  esp_register_shutdown_handler(ecuShutdownSafe);
  egtPinsInit();

#if ECU_DISABLE_BROWNOUT && defined(RTC_CNTL_BROWN_OUT_REG)
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
#endif

  Serial.setRxBufferSize(1024);   // before begin(): lines sent during a blocking call are kept (then treated as stale)
  Serial.setTxBufferSize(4096);   // before begin(): replies are queued, not waited for (RPM service <= 10 ms apart)
  Serial.begin(115200);
  WiFi.persistent(false);         // the Wi-Fi driver never stores SSID/password in its own flash area
  setupDelay(400);

  pinMode(PIN_LED, OUTPUT);     digitalWrite(PIN_LED, LOW); // Heartbeat LED
  pinMode(PIN_BUTTON, INPUT_PULLUP);                        // User Button (Active LOW)
  pinMode(PIN_RPM, INPUT);

  gpio_install_isr_service(0); // Cài đặt ISR service trước để tránh lỗi khi gọi attachInterrupt nhiều lần

  loadConfigFromNvs(); // NVS is the only config source at boot (/ECUCFG.TXT only via "loadcfg")
  initSdLogging();     // mounts the card
  rpmApplyConfig();    // also without a stored config; then CHANGE always (the edge setting is the module's)
  attachInterrupt(digitalPinToInterrupt(PIN_RPM), rpmIsr, CHANGE);

  // ESCs see 1000 us since the first lines of setup(); keep the arming time
  setupDelay(4000);

  // Outputs back to all-safe after the arming time (no estop hold at boot)
  setPumpTargetUs(ESC_SAFE_US); setStartTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US; startUs = ESC_SAFE_US;
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  applyOutputs();

  {   // BUILD id: MD5 of the running image, read once (outputs are safe; the core caches it for the OTA check)
    String md5 = ESP.getSketchMD5();
    if (md5.length() >= 8) { memcpy(buildId, md5.c_str(), 8); buildId[8] = '\0'; }
  }
  Serial.println("ECU Manual V1 booted (Serial-only, fully manual) - VERSION " ECU_FW_VERSION);
  tline.n = 0; tline.add("Boot "); addEgtFields(false); tline.add("\r\n"); tline.send();

  if (strlen(wifiSsid) > 0) {
    connectWifi();
  }

  char boot[80];
  snprintf(boot, sizeof(boot), "EV:BOOT|RST=%s|VER=%s|PROTO=2|BUILD=%s", resetReasonName(), ECU_FW_VERSION, buildId);
  Serial.println(boot);
  sdLogPrio(boot);

  initButtonState();
  rxSetupDone();
  startLoopWdt();
  startSupervisor();   // last: loop beat is fresh from here on
}
unsigned long lastStatusTime = 0;
unsigned long lastHeartbeatMs = 0;
bool ledState = false;

// Button (GPIO22, active LOW): debounced press = estop at once; held >= 3 s = alloff. Never confirms an OTA.
static const uint32_t BTN_DEBOUNCE_MS = 30;
static const uint32_t BTN_HOLD_MS = 3000;
static bool btnRawLast = HIGH, btnStable = HIGH, btnHoldDone = true;
static uint32_t btnRawChangeMs = 0, btnPressMs = 0;
static bool btnSupPress = false;   // the press of the last supervisor report, no release seen since (loop or supervisor)

// A button already held at boot is not a press (avoids a purge start from a stuck button).
void initButtonState() {
  btnRawLast = btnStable = digitalRead(PIN_BUTTON);
  btnRawChangeMs = millis();
  btnHoldDone = true;
}

static void buttonEstop() {
  supBtnForced = false;   // this report covers a switch-off that a pending supervisor cut forced earlier in this pass
  emergencyStop("BUTTON");
  if (txRoom(104)) TX_LIT("-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot). Hold 3 s = ALL OFF incl. starter, NO purge.\r\n");
  sendWebStatus();
}

void updateButton() {
  uint32_t now = millis();
  bool raw = digitalRead(PIN_BUTTON);
  if (raw != btnRawLast) { btnRawLast = raw; btnRawChangeMs = now; }
  if (raw == HIGH || supBtnHigh) btnSupPress = false;   // released: the next press is a new one

  if (raw != btnStable && now - btnRawChangeMs >= BTN_DEBOUNCE_MS) {
    btnStable = raw;
    if (btnStable == LOW) {
      btnPressMs = now; btnHoldDone = false;
      if (btnSupPress) btnPressMs = supBtnCutMs;   // the press the supervisor reported: no second report, hold from its cut
      else buttonEstop();
    }
  }

  if (btnStable == LOW && raw == LOW && !btnHoldDone && now - btnPressMs >= BTN_HOLD_MS) {
    btnHoldDone = true;
    allOffReport("BUTTON");
    sendWebStatus();
  }
}

// The supervisor cut fuel/igniter on a button press: one normal E-STOP report per press, and one more for each cut of
// something energised again while the button stays pressed. Debounced state and 3 s hold stay with updateButton().
static void buttonSupervisorCut() {
  const bool forced = supBtnForced;   // this pending cut switched something off in applyOutputs()
  supBtnForced = false;
  // this press already reported (by updateButton() or here) and nothing energised since its report
  if ((btnStable == LOW || btnSupPress) && !forced && !fuelOn() && !ignCmd) return;
  buttonEstop();
  btnSupPress = true;
}

// "wifi scan" result: one line in one write, "WIFISCAN: <ssid>,<rssi>,<OPEN|SEC>|..." (as many networks as fit tline).
// SSID bytes '%', '|', ',', < 0x20 and > 0x7e are sent as %XX (upper-case hex): a network name cannot start a protocol
// line or break the list. Written only with TX room (the scan result is kept until then).
static void updateWifiScan() {
  const int res = WiFi.scanComplete();
  if (res < 0 && millis() - wifiScanStartMs <= 10000) return;   // still scanning
  LineBuf& t = tline;
  t.n = 0; t.add("WIFISCAN: ");
  for (int i = 0; i < res; ++i) {
    char e[112]; size_t k = 0;
    const String ssid = WiFi.SSID(i);
    for (unsigned int j = 0; j < ssid.length() && j < 32; j++) {
      const uint8_t c = (uint8_t)ssid[j];
      if (c == '%' || c == '|' || c == ',' || c < 0x20 || c > 0x7e) k += (size_t)snprintf(e + k, sizeof(e) - k, "%%%02X", c);
      else e[k++] = (char)c;
    }
    k += (size_t)snprintf(e + k, sizeof(e) - k, ",%d,%s", (int)WiFi.RSSI(i), WiFi.encryptionType(i) == 0 ? "OPEN" : "SEC");
    if (t.n + k + 3 >= sizeof(t.b)) break;   // keep the line within the buffer
    if (i) t.b[t.n++] = '|';
    memcpy(t.b + t.n, e, k); t.n += k;
  }
  if (res <= 0) t.add("NONE");
  t.add("\r\n");
  if (!txRoom(t.n)) { t.n = 0; return; }   // tried again next pass
  t.send();
  wifiScanRequested = false;
  WiFi.scanDelete();
}

void loop() {
  {
    uint32_t now = millis();
    uint32_t prevBeat = loopBeatMs;
    loopBeatMs = now;
    uint32_t period = now - prevBeat;
    if (period > loopMaxMs) loopMaxMs = period;
    if (supTrip) {
      // Supervisor already cut fuel/igniter during the stall: complete the estop and latch E05
      invalidateOutputCache();
      uint32_t stall = supStallMs;
      if (period > stall) stall = period;
      char d[32];
      snprintf(d, sizeof(d), "SUPERVISOR|MS=%lu", (unsigned long)stall);
      tripEngine(5, d);
      supTrip = false;
    }
    if (supBtnCut) { invalidateOutputCache(); buttonSupervisorCut(); supBtnCut = false; }
    estopHoldNow();
  }
  rpmService();
  processSerialRx();
  updateLink();
  updateButton();

  if (wifiScanRequested) updateWifiScan();

  updateWifiConnect();
  static bool wifiUp = false;
  const bool up = WiFi.status() == WL_CONNECTED;
  if (up && !wifiUp) {                       // every transition to connected (also a late association)
    wifiConnecting = false;
    char b[48]; const IPAddress ip = WiFi.localIP();
    const int n = snprintf(b, sizeof(b), "WIFI: Connected! Local IP: %u.%u.%u.%u\r\n", ip[0], ip[1], ip[2], ip[3]);
    if (txRoom((size_t)n)) Serial.write((const uint8_t*)b, (size_t)n);
    sendWebStatus();
  }
  wifiUp = up;
  if (up && !otaBootCheckDone) {             // once per boot, only cold and stopped (blocking network call), never deferred
    otaBootCheckDone = true;
    egtRefresh();
    const esp_reset_reason_t rr = esp_reset_reason();
    const char* why = engineLive() ? "engine live" : !egt.ok ? "EGT invalid" : egt.c > 100.0f ? "EGT > 100 C"
                    : (rr != ESP_RST_POWERON && rr != ESP_RST_SW) ? "abnormal reset" : NULL;
    if (!otaUrl[0]) otaSay("no OTA URL set - automatic check skipped.");
    else if (why) { char b[96]; snprintf(b, sizeof(b), "automatic check skipped (%s) - send ota check when cold.", why); otaSay(b); }
    else { otaSay("automatic check after WiFi connect..."); checkHttpOta(true); }
  }

  updateOtaNotice();
#if ECU_ENABLE_ARDUINO_OTA
  updateArduinoOta();
#endif

  updateEscCal();

  rpmService();
  updateEgt();
  updatePurge();
  updateRamps(); // Tính toán xung PWM mượt theo S-Curve & Exponential
  applyOutputs(); 
  updateSdTelemetry();
  updateConfigSave();   // deferred NVS write, only while the engine is not live

  // --- Heartbeat LED ---
  uint32_t ledPeriod = otaUpdatePending ? 100 : 500; // Blink fast (100ms) when waiting for OTA confirmation
  if (millis() - lastHeartbeatMs >= ledPeriod) {
    lastHeartbeatMs = millis();
    ledState = !ledState;
    digitalWrite(PIN_LED, ledState ? HIGH : LOW);
  }

  if (millis() - lastStatusPrintMs >= STATUS_PRINT_MS) {
    lastStatusPrintMs = millis();
    if (rpmDetailMode) printRpmDetail();
  }
  if (millis() - lastStatusTime > 500 && sendWebStatus()) {   // skipped while TX is busy: retried next pass
    lastStatusTime = millis();
    loopMaxMs = 0;
  }
}