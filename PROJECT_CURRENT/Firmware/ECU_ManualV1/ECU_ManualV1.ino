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
#define ECU_FW_VERSION "8.0"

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

// Forward declarations & Global variables needed across functions
extern bool sdMounted;
extern void allOff();
extern void sendWebStatus();
extern void sdLogEvent(const char* evt);
extern void sdLogEvent(const String& msg);
extern int pumpUs;
extern int startUs;
extern const char* rpmEdgeName();
extern char otaUrl[192];
extern SemaphoreHandle_t sdMutex;
void emergencyStop();
void applyOutputs();
void tripEngine(uint8_t code, const char* detail);
bool fuelOn();
bool tripFuelOn();
bool engineLive();
bool parseFloatStrict(const char* s, float& out);
bool parseIntStrict(const char* s, long& out);
void validateConfig(const char* src);
void sendWebConfig();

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

enum RpmNoiseLevel : uint8_t { RPM_CLEAN, RPM_WARN, RPM_NOISY, RPM_REST_NOISE, RPM_NO_SIGNAL };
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
void IRAM_ATTR rpmISR();
void attachRpmInterrupt();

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

// ---------------- RPM measurement ----------------
static const uint32_t RPM_SAMPLE_MS         = 100;
static const uint32_t RPM_SIGNAL_TIMEOUT_MS = 1000;

volatile uint32_t rpmMinPulseUs = 450; // Chặn xung rác > 133,000 RPM giả (khuyến nghị chẩn đoán AI)
int rpmEdgeMode = RISING;

volatile uint32_t isrLastRawEdgeUs = 0;
volatile uint32_t isrLastAcceptedPulseUs = 0;
volatile uint32_t isrLastPeriodUs = 0;
volatile uint32_t isrRawEdges = 0;
volatile uint32_t isrAcceptedPulses = 0;
volatile uint32_t isrRejectedEdges = 0;
volatile uint32_t isrAcceptedIntervals = 0;
volatile uint32_t isrMinDtUs = 0xFFFFFFFFUL;
volatile uint32_t isrMaxDtUs = 0;
volatile uint64_t isrSumDtUs = 0;
volatile uint64_t isrSumDtSqUs = 0;
volatile uint32_t isrHist[7] = {0, 0, 0, 0, 0, 0, 0};
volatile uint8_t  isrHistIdx = 0;

struct RpmState {
  float rpm = 0.0f, rpmStage1 = 0.0f, rpmWindow = 0.0f, rpmPeriod = 0.0f, rpmFiltered = 0.0f, rawRawRpm = 0.0f;
  float prevRawRpmCandidate = 0.0f;  // Rate Limiter: lưu RPM thô chu kỳ trước
  float avgIntervalUs = 0.0f, jitterPct = 0.0f, rejectPct = 0.0f, rpmDiffPct = 0.0f;
  bool signalRecent = false, restGuardActive = false, restPulseNoise = false;
  uint32_t acceptedWindow = 0, rawEdges = 0, rejectedEdges = 0, validIntervals = 0;
  uint32_t lastPeriodUs = 0, minIntervalUs = 0, maxIntervalUs = 0, filterUs = 0;
  uint32_t lastComputedMs = 0, lastComputedUs = 0;
  int pinLevel = 0;
  RpmNoiseLevel noise = RPM_NO_SIGNAL;
} rpmData;

uint8_t  pulsesPerRev = 1;
bool     rpmDetailMode = false;
bool     rpmCalMode = false;

// ---------------- Adaptive PWM→RPM Learning ----------------
// Tự học mối quan hệ giữa xung PWM gửi cho Starter và RPM thực tế.
// Khi tín hiệu sạch (CLEAN/WARN): ghi nhớ cặp (startUs, RPM).
// Khi nhiễu cao: dùng dữ liệu đã học để reject RPM bất hợp lý.
static const int PWM_BIN_WIDTH = 50;       // Mỗi bin rộng 50µs
static const int PWM_BIN_COUNT = 20;       // 20 bins: 1000-1050, 1050-1100, ..., 1950-2000
static const uint16_t PWM_BIN_MIN_TRUST = 10;  // Cần tối thiểu 10 sample mới tin

struct PwmRpmBin {
  float rpmEstimate = 0.0f;   // RPM trung bình đã học
  uint16_t sampleCount = 0;   // Số lần sample (tối đa 10000)
};

PwmRpmBin starterRpmMap[PWM_BIN_COUNT];
uint8_t   starterLearnedBins = 0;  // Đếm số bin đã học đủ (hiển thị trên Web)

int pwmToBinIndex(int us) {
  int idx = (us - ESC_MIN_US) / PWM_BIN_WIDTH;
  if (idx < 0) return 0;
  if (idx >= PWM_BIN_COUNT) return PWM_BIN_COUNT - 1;
  return idx;
}

void learnStarterRpm(int starterPwmUs, float measuredRpm) {
  int idx = pwmToBinIndex(starterPwmUs);

  // === RÀNG BUỘC ĐƠN ĐIỆU (Monotonicity): Không học nếu vi phạm vật lý ===
  // PWM cao hơn PHẢI cho RPM cao hơn. Nếu RPM đo được thấp hơn 80% của bin PWM thấp hơn → nhiễu.
  float rpmFloor = getMonotonicFloor(idx);
  if (rpmFloor > 0.0f && measuredRpm < rpmFloor * 0.80f) {
    return; // Từ chối học giá trị vi phạm đơn điệu
  }

  PwmRpmBin &bin = starterRpmMap[idx];
  if (bin.sampleCount == 0) {
    bin.rpmEstimate = measuredRpm;
  } else {
    // EMA chậm (alpha=0.03): học ổn định, không bị nhiễu nhẹ kéo lệch
    bin.rpmEstimate = 0.03f * measuredRpm + 0.97f * bin.rpmEstimate;
  }
  bool wasTrusted = (bin.sampleCount >= PWM_BIN_MIN_TRUST);
  if (bin.sampleCount < 10000) bin.sampleCount++;
  // Chỉ cập nhật counter khi bin vừa vượt ngưỡng tin cậy (tránh loop 20 bin mỗi lần)
  if (!wasTrusted && bin.sampleCount >= PWM_BIN_MIN_TRUST) starterLearnedBins++;
}

// Lấy RPM sàn từ định luật đơn điệu: RPM tối thiểu ở bin hiện tại = max RPM của tất cả bin thấp hơn
float getMonotonicFloor(int binIdx) {
  float floor = 0.0f;
  for (int i = 0; i < binIdx; i++) {
    if (starterRpmMap[i].sampleCount >= PWM_BIN_MIN_TRUST) {
      if (starterRpmMap[i].rpmEstimate > floor) floor = starterRpmMap[i].rpmEstimate;
    }
  }
  return floor;
}

// Lấy RPM kỳ vọng cho một mức PWM, có nội suy từ bin lân cận
float getExpectedStarterRpm(int starterPwmUs) {
  int idx = pwmToBinIndex(starterPwmUs);
  PwmRpmBin &bin = starterRpmMap[idx];
  if (bin.sampleCount >= PWM_BIN_MIN_TRUST) return bin.rpmEstimate;

  // Nội suy từ bin lân cận gần nhất
  // Tìm bin bên trái có dữ liệu
  int leftIdx = -1;
  for (int i = idx - 1; i >= 0; i--) {
    if (starterRpmMap[i].sampleCount >= PWM_BIN_MIN_TRUST) { leftIdx = i; break; }
  }
  // Tìm bin bên phải có dữ liệu
  int rightIdx = -1;
  for (int i = idx + 1; i < PWM_BIN_COUNT; i++) {
    if (starterRpmMap[i].sampleCount >= PWM_BIN_MIN_TRUST) { rightIdx = i; break; }
  }

  if (leftIdx >= 0 && rightIdx >= 0) {
    // Nội suy tuyến tính giữa 2 bin
    float t = (float)(idx - leftIdx) / (float)(rightIdx - leftIdx);
    return starterRpmMap[leftIdx].rpmEstimate + t * (starterRpmMap[rightIdx].rpmEstimate - starterRpmMap[leftIdx].rpmEstimate);
  } else if (leftIdx >= 0) {
    // Nếu chỉ có dữ liệu bên trái, extrapolate tuyến tính dựa trên hệ số mặc định (30 RPM / us)
    float baseRpm = starterRpmMap[leftIdx].rpmEstimate;
    int baseUs = ESC_MIN_US + leftIdx * PWM_BIN_WIDTH;
    return baseRpm + (starterPwmUs - baseUs) * 30.0f;
  } else if (rightIdx >= 0) {
    float baseRpm = starterRpmMap[rightIdx].rpmEstimate;
    int baseUs = ESC_MIN_US + rightIdx * PWM_BIN_WIDTH;
    float ext = baseRpm - (baseUs - starterPwmUs) * 30.0f;
    return (ext > 0.0f) ? ext : 0.0f;
  }
  
  // Chưa có dữ liệu nào: Sử dụng mô hình lý thuyết (Linear map: 1000us = 0 -> 2000us = ~30000)
  float theoreticRpm = (starterPwmUs - 1000) * 30.0f;
  return (theoreticRpm > 0.0f) ? theoreticRpm : 0.0f;
}

void resetLearnedRpmMap() {
  for (int i = 0; i < PWM_BIN_COUNT; i++) {
    starterRpmMap[i].rpmEstimate = 0.0f;
    starterRpmMap[i].sampleCount = 0;
  }
  starterLearnedBins = 0;
}

void printLearnedRpmMap() {
  Serial.println("===== ADAPTIVE PWM->RPM MAP =====");
  Serial.print("Bins learned: "); Serial.print(starterLearnedBins); Serial.print("/"); Serial.println(PWM_BIN_COUNT);
  for (int i = 0; i < PWM_BIN_COUNT; i++) {
    int lo = ESC_MIN_US + i * PWM_BIN_WIDTH;
    int hi = lo + PWM_BIN_WIDTH;
    Serial.print("  ["); Serial.print(lo); Serial.print("-"); Serial.print(hi); Serial.print("us] ");
    if (starterRpmMap[i].sampleCount >= PWM_BIN_MIN_TRUST) {
      Serial.print("RPM="); Serial.print(starterRpmMap[i].rpmEstimate, 0);
      Serial.print(" (n="); Serial.print(starterRpmMap[i].sampleCount); Serial.print(")");
    } else if (starterRpmMap[i].sampleCount > 0) {
      Serial.print("learning... ("); Serial.print(starterRpmMap[i].sampleCount); Serial.print("/"); Serial.print(PWM_BIN_MIN_TRUST); Serial.print(")");
    } else {
      Serial.print("--");
    }
    Serial.println();
  }
  Serial.println("=================================");
}

const char* rpmNoiseName(RpmNoiseLevel n) {
  switch (n) {
    case RPM_CLEAN: return "CLEAN";
    case RPM_WARN: return "WARN";
    case RPM_NOISY: return "NOISY";
    case RPM_REST_NOISE: return "REST_NOISE";
    case RPM_NO_SIGNAL: return "NO_SIGNAL";
    default: return "UNKNOWN";
  }
}
const char* rpmEdgeName() { return (rpmEdgeMode == FALLING) ? "FALLING" : "RISING"; }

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

// Supervisor (esp_timer task, CPU0): cuts fuel/igniter when loop() stops beating while they are on
volatile uint32_t loopBeatMs = 0;
volatile bool supTrip = false;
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

bool allOutputsOff() {
  return startUs <= ESC_SAFE_US && pumpUs <= ESC_SAFE_US && !ignCmd && !valve1Cmd && !valve2Cmd;
}

bool rpmAtRestGuardCondition() {
  if (rpmCalMode) return false;
  if (!allOutputsOff()) return false;
  // Chỉ kích hoạt Rest Guard khi tất cả output OFF VÀ động cơ đã dừng hẳn (< 500 RPM)
  // Giúp động cơ tự quay/coasting không bị ngắt RPM về 0 đột ngột khi vừa tắt Đề
  if (rpmData.rpmFiltered > 500.0f || rpmData.rpm > 500.0f) return false;
  return true;
}

RpmNoiseLevel classifyRpmNoise(bool recent, uint32_t raw, uint32_t accepted, uint32_t rejected,
                               float rejectPct, float jitterPct, float rpmDiffPct, uint32_t intervals) {
  if (!recent && raw == 0) return RPM_NO_SIGNAL;
  if (raw > 1 && accepted == 0) return RPM_NOISY;
  
  // Nếu tín hiệu lọt qua mask RẤT ỔN ĐỊNH (jitter thấp), chứng tỏ Mask đã lọc thành công nhiễu đồng bộ (vd: từ chổi than).
  // Không phạt xuống NOISY/WARN khi jitter thấp và chu kỳ ổn định.
  bool maskSuccessful = (intervals >= 3 && jitterPct < 15.0f && rpmDiffPct < 15.0f);

  if (!maskSuccessful && (rejected >= 4 || rejectPct > 35.0f || (intervals >= 5 && jitterPct > 30.0f) || rpmDiffPct > 30.0f)) {
    return RPM_NOISY;
  }
  if (!maskSuccessful && (rejected > 1 || rejectPct > 15.0f || (intervals >= 3 && jitterPct > 15.0f) || rpmDiffPct > 15.0f)) {
    return RPM_WARN;
  }
  return RPM_CLEAN;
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
static uint32_t rxLastByteMs = 0, rxLastPollMs = 0;
static int rxStaleBytes = 0;        // pending UART bytes that arrived during a blocking operation
static bool csSeen = false;         // checksum mode: a valid CRC line was seen at csLastMs
static uint32_t csLastMs = 0;
bool cmdWasUnknown = false;         // set by handleCommand()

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

// prefix + line; a WiFi password ("wifi <ssid> <password>") is printed as "****"
static void rxEcho(const char* prefix, const char* s, size_t n) {
  char out[RX_MAX_LINE + 8];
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
    if (k < m || unterminated) memcpy(out + j, " ****", 6);
    break;
  }
  Serial.print(prefix); Serial.println(out);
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
  if (!accepted) { rxEcho("-> [RX NOISE DROPPED]: ", s, n); return false; }
  if (stale && !isStop) { rxEcho("-> [RX STALE DROPPED]: ", s, n); return false; }
  size_t cmdLen = crcOk ? textLen : (isStop ? stopLen : n);
  rxEcho(crcOk ? "-> [RX OK]: " : "-> [RX Received]: ", s, cmdLen);
  s[cmdLen] = '\0';
  handleCommand(String(isStop ? stopCmd : s));
  return !cmdWasUnknown;
}

static void rxResetLine() { rxLen = 0; rxOverflow = false; rxSawCtl = false; rxLineStale = false; rxSegLen = 0; rxSegOver = false; }

// Bytes pending now (and a partial line) arrived while the loop was blocked: only STOP commands may run from them.
void rxMarkStale() {
  rxStaleBytes = Serial.available();
  if (rxLen || rxOverflow || rxSawCtl) rxLineStale = true;
}
// End of setup(): whatever arrived during the boot is stale; polling starts now.
void rxSetupDone() { rxMarkStale(); rxLastPollMs = millis(); }

static void rxLine() {
  uint32_t t0 = millis();
  bool stale = rxLineStale, done = false;
  if (rxOverflow) Serial.println("-> [RX OVERFLOW DROPPED]");
  else if (rxLen) done = rxDispatch(rxBuf, rxLen, stale, false);
  // A garbage prefix ending in a non-printable byte must not swallow a STOP command
  if (!done && rxSawCtl && rxSegLen && !rxSegOver) rxDispatch(rxSeg, rxSegLen, stale, true);
  rxResetLine();
  if (millis() - t0 > RX_STALE_GAP_MS) rxStaleBytes = Serial.available();   // buffered while the command blocked
}

void processSerialRx() {
  if (csSeen && millis() - csLastMs >= RX_CSUM_MODE_MS) csSeen = false;   // expired (also keeps it wrap-safe)
  if (millis() - rxLastPollMs > RX_STALE_GAP_MS) rxMarkStale();
  if ((rxLen || rxOverflow || rxSawCtl) && !Serial.available() && millis() - rxLastByteMs > RX_PARTIAL_MS) rxResetLine();

  while (Serial.available()) {
    int b = Serial.read();
    if (b < 0) break;
    rxLastByteMs = millis();
    if (rxStaleBytes > 0) { rxStaleBytes--; rxLineStale = true; }
    if (b == '\n') { rxLine(); continue; }
    if (b == '\r') continue;
    if (b < 32 || b > 126) { rxSawCtl = true; rxSegLen = 0; rxSegOver = false; continue; }
    if (rxLen < RX_MAX_LINE) rxBuf[rxLen++] = (char)b; else rxOverflow = true;
    if (rxSegLen < sizeof(rxSeg) - 1) rxSeg[rxSegLen++] = (char)b; else rxSegOver = true;
  }
  rxLastPollMs = millis();
}

void attachRpmInterrupt() {
  attachInterrupt(digitalPinToInterrupt(PIN_RPM), rpmISR, rpmEdgeMode);
}

void IRAM_ATTR rpmISR() {
  uint32_t nowUs = micros();
  if (nowUs == 0) nowUs = 1;
  isrRawEdges++;
  if (isrLastRawEdgeUs == 0) { isrLastRawEdgeUs = nowUs; return; }
  uint32_t dtRawUs = nowUs - isrLastRawEdgeUs;
  isrLastRawEdgeUs = nowUs;
  uint32_t filterUs = rpmMinPulseUs;
  if (dtRawUs < filterUs) { isrRejectedEdges++; return; }
  if (isrLastAcceptedPulseUs != 0) {
    uint32_t dtAcceptedUs = nowUs - isrLastAcceptedPulseUs;
    uint32_t maskUs = filterUs;
    if (isrLastPeriodUs > 0 && isrLastPeriodUs <= 100000UL) {
      uint32_t dynMaskUs = (isrLastPeriodUs * 48UL) / 100UL; // Mặt nạ động 48% cho phép gia tốc lên tới 2x mà không rớt xung
      if (dynMaskUs > 50000UL) dynMaskUs = 50000UL;
      if (dynMaskUs > maskUs) maskUs = dynMaskUs;
    }
    if (dtAcceptedUs < maskUs) { isrRejectedEdges++; return; }
    
    // Median Filter 7 phần tử — loại bỏ các chùm gai nhiễu liên tiếp (burst noise)
    if (isrHist[0] == 0) {
      for (uint8_t i = 0; i < 7; i++) isrHist[i] = dtAcceptedUs;
    } else {
      isrHist[isrHistIdx] = dtAcceptedUs;
      isrHistIdx = (isrHistIdx + 1) % 7;
    }
    // Sắp xếp tìm trung vị 7 phần tử tối ưu trong IRAM
    uint32_t s[7];
    for (uint8_t i = 0; i < 7; i++) s[i] = isrHist[i];
    for (uint8_t i = 1; i < 7; i++) {
      uint32_t key = s[i];
      int8_t j = i - 1;
      while (j >= 0 && s[j] > key) {
        s[j + 1] = s[j];
        j--;
      }
      s[j + 1] = key;
    }
    uint32_t medianUs = s[3]; // Phần tử trung vị chính xác (median)

    isrLastPeriodUs = medianUs; // Dùng median thay vì dtAcceptedUs để không bị lock-out mask khi rớt 1 xung
    isrAcceptedIntervals++;
    isrSumDtUs += medianUs; // Cộng median thay vì raw để tính trung bình tuyệt đối tĩnh
    isrSumDtSqUs += (uint64_t)medianUs * (uint64_t)medianUs;
    if (medianUs < isrMinDtUs) isrMinDtUs = medianUs;
    if (medianUs > isrMaxDtUs) isrMaxDtUs = medianUs;
  }
  isrLastAcceptedPulseUs = nowUs;
  isrAcceptedPulses++;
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

void resetRpmStats() {
  noInterrupts();
  isrLastRawEdgeUs = 0; isrLastAcceptedPulseUs = 0; isrLastPeriodUs = 0;
  isrRawEdges = 0; isrAcceptedPulses = 0; isrRejectedEdges = 0; isrAcceptedIntervals = 0;
  isrSumDtUs = 0; isrSumDtSqUs = 0; isrMinDtUs = 0xFFFFFFFFUL; isrMaxDtUs = 0;
  for (uint8_t i = 0; i < 7; i++) isrHist[i] = 0; isrHistIdx = 0;
  interrupts();
  rpmData = RpmState();
  Serial.println("RPM stats reset.");
}

void updateRpm() {
  uint32_t nowMs = millis();
  if (nowMs - rpmData.lastComputedMs < RPM_SAMPLE_MS) return;

  uint32_t accepted, raw, rejected, validN, minDt, maxDt, lastPulseUs, lastPeriodUs, filterUs;
  uint64_t sumDt, sumDtSq;
  noInterrupts();
  accepted = isrAcceptedPulses; raw = isrRawEdges; rejected = isrRejectedEdges;
  validN = isrAcceptedIntervals; sumDt = isrSumDtUs; sumDtSq = isrSumDtSqUs;
  minDt = isrMinDtUs; maxDt = isrMaxDtUs; lastPulseUs = isrLastAcceptedPulseUs;
  lastPeriodUs = isrLastPeriodUs; filterUs = rpmMinPulseUs;
  isrAcceptedPulses = 0; isrRawEdges = 0; isrRejectedEdges = 0; isrAcceptedIntervals = 0;
  isrSumDtUs = 0; isrSumDtSqUs = 0; isrMinDtUs = 0xFFFFFFFFUL; isrMaxDtUs = 0;
  interrupts();

  uint32_t nowUs = micros();
  if (nowUs == 0) nowUs = 1;
  uint32_t windowUs = (rpmData.lastComputedUs == 0) ? (RPM_SAMPLE_MS * 1000UL) : (nowUs - rpmData.lastComputedUs);
  rpmData.lastComputedUs = nowUs;
  rpmData.lastComputedMs = nowMs;

  rpmData.acceptedWindow = accepted; rpmData.rawEdges = raw; rpmData.rejectedEdges = rejected;
  rpmData.validIntervals = validN; rpmData.lastPeriodUs = lastPeriodUs;
  rpmData.minIntervalUs = (minDt == 0xFFFFFFFFUL) ? 0 : minDt;
  rpmData.maxIntervalUs = maxDt; rpmData.filterUs = filterUs;
  rpmData.pinLevel = digitalRead(PIN_RPM);

  rpmData.restGuardActive = rpmAtRestGuardCondition();
  rpmData.signalRecent = lastPulseUs != 0 && ((uint32_t)(nowUs - lastPulseUs) <= RPM_SIGNAL_TIMEOUT_MS * 1000UL);
  rpmData.restPulseNoise = rpmData.restGuardActive && (raw > 0 || accepted > 0 || rpmData.signalRecent);

  rpmData.rejectPct = (raw > 0) ? ((float)rejected * 100.0f / (float)raw) : 0.0f;
  rpmData.rawRawRpm = (raw > 0 && windowUs > 0) ?
                      ((float)raw * 60000000.0f / ((float)windowUs * (float)pulsesPerRev)) : 0.0f;
  rpmData.rpmWindow = (accepted > 0 && windowUs > 0) ?
                      ((float)accepted * 60000000.0f / ((float)windowUs * (float)pulsesPerRev)) : 0.0f;
  rpmData.rpmPeriod = 0.0f;
  if (rpmData.signalRecent && lastPeriodUs > 0)
    rpmData.rpmPeriod = 60000000.0f / ((float)lastPeriodUs * (float)pulsesPerRev);

  if (validN > 0) {
    rpmData.avgIntervalUs = (float)sumDt / (float)validN;
    double meanUs = (double)sumDt / (double)validN;
    double meanSqUs = (double)sumDtSq / (double)validN;
    double variance = meanSqUs - meanUs * meanUs;
    if (variance < 0.0) variance = 0.0;
    float stddevUs = sqrtf((float)variance);
    rpmData.jitterPct = (rpmData.avgIntervalUs > 0.0f) ? (stddevUs * 100.0f / rpmData.avgIntervalUs) : 0.0f;
  } else if (!rpmData.signalRecent) {
    rpmData.avgIntervalUs = 0.0f; rpmData.jitterPct = 0.0f;
  }

  rpmData.rpmDiffPct = 0.0f;
  if (rpmData.rpmWindow > 0.0f && rpmData.rpmPeriod > 0.0f) {
    float base = max(rpmData.rpmWindow, rpmData.rpmPeriod);
    rpmData.rpmDiffPct = fabsf(rpmData.rpmWindow - rpmData.rpmPeriod) * 100.0f / base;
  }

  if (rpmData.restPulseNoise) {
    rpmData.rpm = 0.0f; rpmData.rpmFiltered = 0.0f; rpmData.signalRecent = false; rpmData.noise = RPM_REST_NOISE;
  } else {
    rpmData.noise = classifyRpmNoise(rpmData.signalRecent, raw, accepted, rejected,
                                     rpmData.rejectPct, rpmData.jitterPct, rpmData.rpmDiffPct, validN);
    
    // Theo dõi giai đoạn chuyển tiếp khi vừa ngắt Mô-tơ Đề (2 giây đầu sau khi tắt Đề)
    static uint32_t lastStarterActiveMs = 0;
    if (startUs > ESC_SAFE_US) {
      lastStarterActiveMs = nowMs;
    }
    bool inStarterTransition = (nowMs - lastStarterActiveMs < 2000);

    // Dynamic Outlier Guard: Ngưỡng trần linh hoạt theo RPM hiện tại thay vì nhảy vọt 160k
    float maxAllowedRpm;
    if (rpmData.rpmFiltered < 5000.0f) {
      maxAllowedRpm = (startUs > ESC_SAFE_US || inStarterTransition) ? 15000.0f : 20000.0f;
    } else if (rpmData.rpmFiltered < 25000.0f) {
      maxAllowedRpm = max(30000.0f, rpmData.rpmFiltered * 1.8f);
    } else {
      maxAllowedRpm = max(50000.0f, min(160000.0f, rpmData.rpmFiltered * 1.6f));
    }

    // Tính RPM trung bình vi-mô từ tổng thời gian các xung hợp lệ trong 100ms (Microsecond Average RPM)
    float rawRpmCandidate = 0.0f;
    if (validN > 0 && rpmData.avgIntervalUs > 0.0f) {
      rawRpmCandidate = 60000000.0f / (rpmData.avgIntervalUs * (float)pulsesPerRev);
    } else if (rpmData.signalRecent && rpmData.rpmPeriod > 0.0f) {
      rawRpmCandidate = rpmData.rpmPeriod;
    } else if (accepted > 0) {
      rawRpmCandidate = rpmData.rpmWindow;
    }

    if (rawRpmCandidate > maxAllowedRpm) {
      rawRpmCandidate = (rpmData.rpmWindow > 0.0f && rpmData.rpmWindow <= maxAllowedRpm) ? rpmData.rpmWindow : 0.0f;
    }

    // --- RATE LIMITER: Giới hạn tốc độ thay đổi RPM (slew rate) ---
    // Turbine jet không thể tăng/giảm quá nhanh khi quay không tải.
    // Khi đang đốt dầu (pumpUs > ESC_SAFE_US || egt.c > 80°C), gia tốc spool-up thực tế của turbine có thể lên tới 35,000 RPM/s (3500 RPM/100ms)
    bool activeCombustion = (pumpUs > ESC_SAFE_US || (egt.ok && egt.c > 80.0f));
    if (rpmData.prevRawRpmCandidate > 0.0f && rawRpmCandidate > 0.0f) {
      float maxSlew = (inStarterTransition || (startUs > ESC_SAFE_US && !activeCombustion)) ? 1200.0f : ((rpmData.prevRawRpmCandidate < 30000.0f) ? 3500.0f : 12000.0f);
      float delta = rawRpmCandidate - rpmData.prevRawRpmCandidate;
      if (delta > maxSlew) rawRpmCandidate = rpmData.prevRawRpmCandidate + maxSlew;
      else if (delta < -maxSlew) rawRpmCandidate = rpmData.prevRawRpmCandidate - maxSlew;
    }
    rpmData.prevRawRpmCandidate = rawRpmCandidate;

    // --- ADAPTIVE PWM-AWARE FILTER: Lọc dựa trên mô hình vật lý ---
    // Nếu starter đang chạy hoặc mới ngắt Đề: dùng dữ liệu đã học để loại bỏ RPM bất hợp lý
    // CHÚ Ý: Khi động cơ đang đốt dầu (activeCombustion), tuabin sinh công kéo tua tăng nhanh hơn motor đề,
    // KHÔNG được kẹp trần hi theo motor đề để tuabin tự do spool-up lên Idle!
    if (startUs > ESC_SAFE_US || inStarterTransition) {
      int currentBinIdx = (startUs > ESC_SAFE_US) ? pwmToBinIndex(startUs) : pwmToBinIndex(1100);

      // PHASE 1 - HỌC: Chỉ học khi chạy Đề thuần túy (CHƯA bơm nhiên liệu và CHƯA nóng buồng đốt)
      bool stableForLearning = (rpmData.noise <= RPM_WARN) || (rpmData.noise == RPM_NOISY && rpmData.jitterPct < 20.0f && rpmData.validIntervals >= 2);
      
      if (startUs > ESC_SAFE_US && !activeCombustion && stableForLearning && rawRpmCandidate > 100.0f) {
        learnStarterRpm(startUs, rawRpmCandidate);
      }

      // PHASE 2 - LỌC: Ràng buộc đơn điệu (Monotonicity Floor)
      float rpmFloor = getMonotonicFloor(currentBinIdx);
      if (rpmFloor > 0.0f && rawRpmCandidate > 0.0f && rawRpmCandidate < rpmFloor * 0.80f) {
        float snapTarget = (getExpectedStarterRpm(startUs) > 0.0f) ? getExpectedStarterRpm(startUs) : rpmFloor;
        rawRpmCandidate = snapTarget;
        rpmData.prevRawRpmCandidate = snapTarget;
      }

      // PHASE 3 - LỌC: Tolerance window từ dữ liệu đã học
      float expectedRpm = getExpectedStarterRpm(startUs);
      if (expectedRpm > 0.0f) {
        uint16_t n = starterRpmMap[currentBinIdx].sampleCount;
        float tolerance = (n < PWM_BIN_MIN_TRUST) ? 0.50f : max(0.25f, 0.50f - (float)(n - PWM_BIN_MIN_TRUST) * 0.001f);
        float lo = expectedRpm * (1.0f - tolerance);
        float hi = expectedRpm * (1.0f + tolerance);
        if (rpmFloor > 0.0f && lo < rpmFloor * 0.80f) lo = rpmFloor * 0.80f;
        
        if (!activeCombustion) {
          // Khi chỉ quay bằng motor đề: Kẹp cả trần trên và sàn dưới, hoặc nếu bị ghim 0 do nhiễu
          if (rawRpmCandidate < lo || rawRpmCandidate > hi || rawRpmCandidate == 0.0f) {
            rawRpmCandidate = expectedRpm;
            rpmData.prevRawRpmCandidate = expectedRpm;
          }
        } else {
          // Khi đang đốt dầu sinh công: Chỉ kẹp sàn dưới chống rớt ảo, CHO PHÉP vượt trần hi để spool-up
          if (rawRpmCandidate < lo * 0.75f || rawRpmCandidate == 0.0f) {
            rawRpmCandidate = expectedRpm;
            rpmData.prevRawRpmCandidate = expectedRpm;
          }
        }
      }
    }

    // --- CASCADED DUAL-EMA bậc 2: Lọc 2 tầng nối tiếp ---
    // Hệ số lọc tối ưu: Triệt tiêu gai nhiễu tức thời đồng thời loại bỏ độ trễ pha khi giảm/tăng tua nhanh
    float alpha1, alpha2, alphaTrigger;
    if (startUs > ESC_SAFE_US || inStarterTransition) {
      alpha1 = 0.32f; alpha2 = 0.55f; alphaTrigger = 0.45f; // Đề / chuyển tiếp: Lọc êm, bám tua nhanh trong 150ms
    } else if (rpmData.noise >= RPM_WARN || rpmData.rpmFiltered < 25000.0f) {
      alpha1 = 0.40f; alpha2 = 0.65f; alphaTrigger = 0.50f; // Tự quay dải thấp / nhiễu: Lọc vừa
    } else {
      alpha1 = 0.60f; alpha2 = 0.80f; alphaTrigger = 0.65f; // Tự quay dải cao & sạch: Lọc tức thời
    }

    if (rpmData.rpmStage1 == 0.0f && rawRpmCandidate > 0.0f) {
      rpmData.rpmStage1 = rawRpmCandidate;
      rpmData.rpm = rawRpmCandidate;
    } else {
      rpmData.rpmStage1 = (alpha1 * rawRpmCandidate) + ((1.0f - alpha1) * rpmData.rpmStage1);
      rpmData.rpm = (alpha2 * rpmData.rpmStage1) + ((1.0f - alpha2) * rpmData.rpm);
    }
    if (rawRpmCandidate == 0.0f && rpmData.rpm < 50.0f) {
      rpmData.rpmStage1 = 0.0f;
      rpmData.rpm = 0.0f;
    }

    // --- BIẾN RPM LỌC NHIỄU AN TOÀN CHO TRIGGER (rpmFiltered) ---
    float rawTriggerTarget = (rpmData.rpm <= maxAllowedRpm) ? rpmData.rpm : 0.0f;

    if (rpmData.rpmFiltered == 0.0f && rawTriggerTarget > 0.0f) {
      rpmData.rpmFiltered = rawTriggerTarget;
    } else {
      rpmData.rpmFiltered = (alphaTrigger * rawTriggerTarget) + ((1.0f - alphaTrigger) * rpmData.rpmFiltered);
    }
    if (rawTriggerTarget == 0.0f || rpmData.rpm == 0.0f) {
      rpmData.rpmFiltered = 0.0f;
    }

    // --- BẢO VỆ OVERREV (RPM > maxRpmLimit) ---
    if (pumpUs > ESC_SAFE_US && rpmData.rpmFiltered > maxRpmLimit) {
      char d[48];
      snprintf(d, sizeof(d), "RPM=%.0f|LIMIT=%.0f", (double)rpmData.rpmFiltered, (double)maxRpmLimit);
      tripEngine(6, d);
    }
  }
}

// Every loop: a frame every EGT_READ_PERIOD_MS (E02 is judged on that sample), E03 on every pass.
void updateEgt() {
  if (millis() - egt.lastReadMs >= EGT_READ_PERIOD_MS) {
    egt.lastReadMs = millis();
    uint32_t raw = egtReadRaw(egtSetClk, egtSetCs, egtReadDo, egtDelayUs);
    uint8_t ev = egtGuard.update(raw, egt.lastReadMs, fuelOn(), egtMaxLimit, pegtLimit);
    egtRefresh();
    if (ev & EgtGuard::EV_E02) {   // egt.* already holds the sample that tripped
      char d[48];
      snprintf(d, sizeof(d), "PEGT=%.1f|EGT=%.1f", (double)egt.cProjected3s, (double)egt.c);
      tripEngine(2, d);
    }
  }
  egtRefresh();
  if (egtGuard.e03(millis(), tripFuelOn())) {
    char d[64];
    snprintf(d, sizeof(d), "EGT_INVALID|FAULT=%s", egtGuard.faultText());
    tripEngine(3, d);
  }
}

// ---------------- SD config (Chuyển sang HSPI để không đụng VSPI của MAX31855) ----------------
SPIClass sdSPI(HSPI);
bool sdOk = false, sdMounted = false;
static const char* CONFIG_PATH = "/ECUCFG.TXT";

bool mountSd(bool force = false) {
  if (sdMounted && sdOk && !force) return true;

  sdOk = false;
  sdMounted = false;

  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);

  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  delay(20);

  // Thử 4MHz trước, nếu không được thử 1MHz
  if (!SD.begin(PIN_SD_CS, sdSPI, 4000000)) {
    if (!SD.begin(PIN_SD_CS, sdSPI, 1000000)) {
      Serial.println("SD: begin() FAIL.");
      return false;
    }
  }

  if (SD.cardType() == CARD_NONE) {
    Serial.println("SD: no card inserted.");
    return false;
  }

  sdOk = true;
  sdMounted = true;
  Serial.println("SD: Mounted OK.");
  return true;
}

// ---------------- ESP32 Preferences / NVS Config Persistence ----------------
// NVS is the only config loaded at boot. /ECUCFG.TXT is an export (savecfg) / explicit import (loadcfg) file.
Preferences preferences;

char wifiSsid[33] = "";
char wifiPass[64] = "";
bool wifiConnecting = false;
bool wifiScanRequested = false;
unsigned long wifiScanStartMs = 0;

void connectWifi() {
  if (strlen(wifiSsid) == 0) {
    Serial.println("WIFI: Cannot connect - SSID empty.");
    return;
  }
  Serial.printf("WIFI: Connecting to '%s'...\n", wifiSsid);
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSsid, wifiPass);
  wifiConnecting = true;
}

// Config ranges / defaults. validateConfig() runs after the NVS load, the SD import and every setter.
static const float    CFG_DEF_PEGT_C = 740.0f, CFG_DEF_EGTMAX_C = 800.0f, CFG_DEF_MAXRPM = 160000.0f;
static const uint32_t RPM_FILTER_MIN_US = 20, RPM_FILTER_MAX_US = 5000, RPM_FILTER_DEF_US = 450;
static const int      CFG_DEF_SET_US = 1200, CFG_DEF_STEP_US = 10;
static const uint32_t LINK_TO_DEF_MS = 3000, LINK_TO_MIN_MS = 1000, LINK_TO_MAX_MS = 10000;

bool linkTimeoutValid(long v) { return v == 0 || (v >= (long)LINK_TO_MIN_MS && v <= (long)LINK_TO_MAX_MS); }
static bool cfgFloatOk(float v, float lo, float hi) { return isfinite(v) && v >= lo && v <= hi; }
static void cfgNotice(const char* src, const char* key, const char* what, double v = NAN) {
  Serial.print("CFG("); Serial.print(src); Serial.print("): "); Serial.print(key); Serial.print(" "); Serial.print(what);
  if (isfinite(v)) { Serial.print(" "); Serial.print(v, 0); }
  Serial.println();
}

void validateConfig(const char* src) {
  if (!cfgFloatOk(pegtLimit, 300.0f, 1200.0f))      { pegtLimit = CFG_DEF_PEGT_C;     cfgNotice(src, "pegtmax", "invalid -> default", CFG_DEF_PEGT_C); }
  if (!cfgFloatOk(egtMaxLimit, 300.0f, 1200.0f))    { egtMaxLimit = CFG_DEF_EGTMAX_C; cfgNotice(src, "egtmax", "invalid -> default", CFG_DEF_EGTMAX_C); }
  if (!cfgFloatOk(maxRpmLimit, 5000.0f, 250000.0f)) { maxRpmLimit = CFG_DEF_MAXRPM;   cfgNotice(src, "maxrpm", "invalid -> default", CFG_DEF_MAXRPM); }
  if (pulsesPerRev != 1 && pulsesPerRev != 2)       { pulsesPerRev = 1;               cfgNotice(src, "ppr", "invalid -> default", 1); }
  uint32_t f = rpmMinPulseUs;
  if (f == 0)                     { f = RPM_FILTER_DEF_US; cfgNotice(src, "rpmfilter", "invalid -> default", f); }
  else if (f < RPM_FILTER_MIN_US) { f = RPM_FILTER_MIN_US; cfgNotice(src, "rpmfilter", "out of range -> clamped to", f); }
  else if (f > RPM_FILTER_MAX_US) { f = RPM_FILTER_MAX_US; cfgNotice(src, "rpmfilter", "out of range -> clamped to", f); }
  if (f != rpmMinPulseUs) { noInterrupts(); rpmMinPulseUs = f; interrupts(); }
  if (rpmEdgeMode != RISING && rpmEdgeMode != FALLING) { rpmEdgeMode = RISING; cfgNotice(src, "rpmedge", "invalid -> default RISING"); }
  if (startSetUs < ESC_MIN_US || startSetUs > ESC_MAX_US) { startSetUs = CFG_DEF_SET_US; cfgNotice(src, "startset", "invalid -> default", CFG_DEF_SET_US); }
  if (pumpSetUs < ESC_MIN_US || pumpSetUs > ESC_MAX_US)   { pumpSetUs = CFG_DEF_SET_US;  cfgNotice(src, "pumpset", "invalid -> default", CFG_DEF_SET_US); }
  if (startStepUs < 1 || startStepUs > 100) { startStepUs = CFG_DEF_STEP_US; cfgNotice(src, "startstep", "invalid -> default", CFG_DEF_STEP_US); }
  if (pumpStepUs < 1 || pumpStepUs > 100)   { pumpStepUs = CFG_DEF_STEP_US;  cfgNotice(src, "pumpstep", "invalid -> default", CFG_DEF_STEP_US); }
  if (!linkTimeoutValid((long)linkTimeoutMs)) { linkTimeoutMs = LINK_TO_DEF_MS; cfgNotice(src, "linktimeout", "invalid -> default", LINK_TO_DEF_MS); }
  wifiSsid[sizeof(wifiSsid) - 1] = '\0'; wifiPass[sizeof(wifiPass) - 1] = '\0'; otaUrl[sizeof(otaUrl) - 1] = '\0';
  char* typo = strstr(otaUrl, "/Adru_ECU/");   // repository name typo of the old default URL (saved in NVS by older firmware)
  if (typo && strncmp(otaUrl, "https://raw.githubusercontent.com/", 34) == 0) {
    memcpy(typo + 1, "Ardu", 4); cfgNotice(src, "otaurl", "repository name Adru_ECU -> Ardu_ECU");
  }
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
  preferences.end();
  Serial.println("NVS: Config loaded from ESP32 Flash NVS.");
  validateConfig("NVS");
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
        else if (key == "rpmfilter") {
          uint32_t u = (okN && n > 0) ? (uint32_t)n : 0;
          noInterrupts(); rpmMinPulseUs = u; interrupts();
        }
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
        else if (key == "otaurl")      val.toCharArray(otaUrl, sizeof(otaUrl));
        else if (key == "pump" || key == "start") {
          Serial.print("LOADCFG: '"); Serial.print(key); Serial.println("=' ignored (a config file never sets an output).");
          continue;
        }
        else continue;

        applied++;
      }
      f.close();
      validateConfig("SD");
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
// HTTP(S) OTA: "ota check" (or once per boot when WiFi first connects while nothing runs) asks the server whether it has
// other firmware; "ota confirm" within 30 s flashes it. HTTPS is verified against the IDF root CA bundle, redirects are
// never followed (a login page is not firmware), every network step has a time-out.
extern const uint8_t ecuCaBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ecuCaBundleEnd[]   asm("_binary_x509_crt_bundle_end");
static const int32_t  OTA_CONNECT_MS = 3000;     // TCP connect
static const uint32_t OTA_TLS_S      = 8;        // TLS handshake (seconds)
static const uint16_t OTA_READ_MS    = 5000;     // waiting for response data
static const uint32_t OTA_PENDING_MS = 30000;    // confirmation window after a check found new firmware

char otaUrl[192] = "https://raw.githubusercontent.com/phamthemy3008/Ardu_ECU/main/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin";
bool otaBootCheckDone = false;
bool otaUpdatePending = false;
uint32_t otaNoticeStartMs = 0;

// One readable line + one EV line per check / update attempt
static void otaResult(const char* ev, const char* msg) {
  Serial.print("HTTP OTA: "); Serial.println(msg);
  Serial.println(ev);
  sdLogEvent(ev);
}

// WiFi up and a usable URL; returns 1 = https, 0 = http, -1 = not possible (already reported)
static int otaPrecheck() {
  if (WiFi.status() != WL_CONNECTED) { otaResult("EV:OTA_ERR|NO_WIFI", "WiFi not connected."); return -1; }
  if (otaUrl[0] == '\0') { otaResult("EV:OTA_ERR|NO_URL", "OTA URL empty (set ota url <url>)."); return -1; }
  if (strncmp(otaUrl, "https://", 8) == 0) return 1;
  if (strncmp(otaUrl, "http://", 7) == 0) {
    Serial.println("HTTP OTA: WARNING - plain http:// URL, the server cannot be authenticated. Prefer https://");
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
void checkHttpOta() {
  otaUpdatePending = false;                    // the newest answer decides
  int scheme = otaPrecheck();
  if (scheme < 0) return;
  Serial.print("HTTP OTA: checking "); Serial.println(otaUrl);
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
    } else {
      bool verified = md5.length() > 0;
      if (verified) snprintf(msg, sizeof(msg), "NEW firmware on the server (%d bytes, MD5 %s). Send 'ota confirm' within 30 s "
                             "(engine stopped, EGT valid and <= 100 C).", len, md5.c_str());
      else snprintf(msg, sizeof(msg), "NEW firmware on the server (%d bytes) - UNVERIFIED: no x-MD5 from the server. "
                    "Send 'ota confirm' within 30 s (engine stopped, EGT valid and <= 100 C).", len);
      otaResult(verified ? "EV:OTA_NEW_VER" : "EV:OTA_NEW_VER|UNVERIFIED", msg);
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
    case HTTP_UE_BIN_VERIFY_HEADER_FAILED: return "NOT_FIRMWARE";   // first byte is not the ESP image magic (e.g. a web page)
    case HTTP_UE_SERVER_FAULTY_MD5:        return "BAD_MD5";
    case UPDATE_ERROR_MD5:                 return "MD5_MISMATCH";
    case HTTP_UE_SERVER_NOT_REPORT_SIZE:   return "NO_SIZE";
    case HTTP_UE_TOO_LESS_SPACE:           return "TOO_BIG";
    case HTTP_UE_SERVER_FILE_NOT_FOUND:    return "HTTP_404";
    case HTTP_UE_SERVER_FORBIDDEN:         return "HTTP_403";
    case HTTP_UE_SERVER_WRONG_HTTP_CODE:   return "HTTP_CODE";
    default: break;
  }
  return (e < 0 && e > -100) ? "NETWORK" : "FLASH";
}

// Called by "ota confirm" (engine not live). The library enforces the server's x-MD5 and the image checks; the running
// firmware stays unchanged unless the whole image was written and verified.
void performHttpOtaUpdate() {
  int scheme = otaPrecheck();
  if (scheme < 0) return;
  allOff();
  Serial.print("HTTP OTA: outputs safe - downloading and flashing "); Serial.println(otaUrl);
  t_httpUpdate_return ret;
  int err;
  bool redirected;
  String errText;
  {
    LoopWdtPause wdtPause;
    WiFiClientSecure tls; WiFiClient plain;    // declared before http: destroyed after it
    HTTPClient http;
    HTTPUpdate upd(OTA_READ_MS);
    http.setConnectTimeout(OTA_CONNECT_MS);
    if (!http.begin(otaClient(scheme == 1, tls, plain), otaUrl)) { otaResult("EV:OTA_ERR|BAD_URL", "cannot parse the OTA URL."); return; }
    upd.rebootOnUpdate(false);
    upd.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    ret = upd.update(http);
    err = upd.getLastError();
    errText = upd.getLastErrorString();
    redirected = http.getLocation().length() > 0;
  }
  if (ret == HTTP_UPDATE_OK) {
    Serial.println("HTTP OTA: SUCCESS - new firmware written and verified. Rebooting...");
    sdLogEvent("OTA_UPDATED");
    delay(200);                                // let the SD task write the event
    ESP.restart();                             // shutdown hook forces every output low
    return;
  }
  if (ret == HTTP_UPDATE_NO_UPDATES) { otaResult("EV:OTA_NO_NEW_VER", "server says the running firmware is current - nothing flashed."); return; }
  char msg[160], ev[40];
  snprintf(msg, sizeof(msg), "update FAILED (%d: %.80s) - running firmware unchanged.", err, errText.c_str());
  snprintf(ev, sizeof(ev), "EV:OTA_ERR|%s", otaUpdateErrToken(err, redirected));
  otaResult(ev, msg);
}

void updateOtaNotice() {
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
    if (engineLive()) allOff();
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

// ---------------- SD Telemetry & Event Logging (Async Core 0 Task) ----------------
bool sdLoggingEnabled = true;
char sdLogPath[32] = "/ECU000.CSV";
static uint32_t lastSdTelemetryMs = 0;
static const uint32_t SD_LOG_PERIOD_MS = 500; // Ghi Telemetry 2Hz (500ms/mẫu)
static uint32_t sdWriteFailCount = 0;
static uint32_t sdConsecFail = 0;
static const uint32_t SD_MAX_CONSEC_FAIL = 5;

static QueueHandle_t sdQueue = NULL;
SemaphoreHandle_t sdMutex = NULL;
static TaskHandle_t sdTaskHandle = NULL;
static const uint8_t SD_QUEUE_SIZE = 32;

struct SdLogMsg {
  char line[256];
};

void sdTaskWorker(void *pvParameters) {
  SdLogMsg msg;
  for (;;) {
    if (xQueueReceive(sdQueue, &msg, portMAX_DELAY) == pdTRUE) {
      if (!sdOk || !sdLoggingEnabled) continue;

      if (sdMutex && xSemaphoreTake(sdMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        File f = SD.open(sdLogPath, FILE_APPEND);
        if (!f) {
          sdWriteFailCount++;
          sdConsecFail++;
          if (sdWriteFailCount == 1 || sdWriteFailCount % 10 == 0) {
            Serial.print("SD LOG WRITE FAIL count="); Serial.println(sdWriteFailCount);
          }
          if (sdConsecFail >= SD_MAX_CONSEC_FAIL) {
            sdOk = false;
            Serial.println("SD LOG: DISABLED (repeated write failures - card removed or corrupt).");
          }
        } else {
          size_t n = f.println(msg.line);
          f.close();
          if (n == 0) {
            sdWriteFailCount++;
            sdConsecFail++;
          } else {
            sdConsecFail = 0;
          }
        }
        xSemaphoreGive(sdMutex);
      }
    }
  }
}

String sdFloat(float v, int decimals) {
  if (isnan(v) || isinf(v)) return "";
  return String(v, decimals);
}

String sdCsvQuote(String s) {
  s.replace("\"", "\"\"");
  return String("\"") + s + "\"";
}

String sdCsvLine(const char* type, const String& eventText) {
  String line;
  line.reserve(256);
  line += String(millis()); line += ",";
  line += type; line += ",";
  line += sdFloat(egt.ok ? egt.c : NAN, 1); line += ",";
  line += sdFloat(egt.ok ? egt.gradientCps : NAN, 1); line += ",";
  line += sdFloat(rpmData.rpm, 0); line += ",";
  line += sdFloat(rpmData.rpmFiltered, 0); line += ",";
  line += sdFloat(rpmData.rawRawRpm, 0); line += ",";
  line += String(pumpUs); line += ",";
  line += String(startUs); line += ",";
  line += (ignCmd ? "1" : "0"); line += ",";
  line += (valve1Cmd ? "1" : "0"); line += ",";
  line += (valve2Cmd ? "1" : "0"); line += ",";
  line += sdCsvQuote(eventText);
  return line;
}

void sdAppendLine(const String& line) {
  if (!sdOk || !sdLoggingEnabled || sdQueue == NULL) return;

  SdLogMsg msg;
  snprintf(msg.line, sizeof(msg.line), "%s", line.c_str());
  
  // Non-blocking send from Core 1 to Core 0 queue
  xQueueSend(sdQueue, &msg, 0);
}

void sdLogEvent(const char* msg) {
  if (!sdOk || !sdLoggingEnabled || msg == NULL) return;
  sdAppendLine(sdCsvLine("EVENT", String(msg)));
}

void sdLogEvent(const String& msg) {
  if (!sdOk || !sdLoggingEnabled) return;
  sdAppendLine(sdCsvLine("EVENT", msg));
}

void flushSdEventQueue() {
  // FreeRTOS queue handles buffered processing asynchronously on Core 0
}

void updateSdTelemetry() {
  if (!sdOk || !sdLoggingEnabled) return;

  uint32_t now = millis();
  if (now - lastSdTelemetryMs < SD_LOG_PERIOD_MS) return;
  lastSdTelemetryMs = now;

  sdAppendLine(sdCsvLine("DATA", ""));
}

void initSdLogging() {
  if (!sdLoggingEnabled) {
    Serial.println("SD LOG: disabled by config.");
    return;
  }

  if (sdMutex == NULL) {
    sdMutex = xSemaphoreCreateMutex();
  }

  if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
    bool mounted = mountSd();
    if (!mounted) {
      Serial.println("SD LOG: card not available. ECU continues without SD logging.");
      xSemaphoreGive(sdMutex);
      return;
    }

    sdWriteFailCount = 0;
    sdConsecFail = 0;

    bool slotsFull = false;
    for (uint16_t i = 0; i < 1000; i++) {
      snprintf(sdLogPath, sizeof(sdLogPath), "/ECU%03u.CSV", i);
      if (!SD.exists(sdLogPath)) break;
      if (i == 999) {
        slotsFull = true;
        Serial.println("SD LOG: WARNING - all 1000 slots full! Appending to ECU999.CSV.");
      }
    }
    xSemaphoreGive(sdMutex);

    if (sdQueue == NULL) {
      sdQueue = xQueueCreate(SD_QUEUE_SIZE, sizeof(SdLogMsg));
    }

    if (sdTaskHandle == NULL) {
      // Pin SD Logging task to Core 0 (xCoreID = 0)
      xTaskCreatePinnedToCore(
        sdTaskWorker,
        "sdTask",
        4096,
        NULL,
        1,            // Priority 1
        &sdTaskHandle,
        0             // Core 0
      );
    }

    if (!slotsFull) {
      sdAppendLine("ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event");
    }
    sdLogEvent(slotsFull ? "BOOT SD_LOG_READY (slots full)" : "BOOT SD_LOG_READY");

    Serial.print("SD LOG: OK (Async Core 0) file="); Serial.println(sdLogPath);
  }
}

void printSdStatus() {
  Serial.println("===== SD LOG STATUS =====");
  Serial.print("sdOk="); Serial.println(sdOk ? "OK" : "FAIL/NOT_INIT");
  Serial.print("sdLoggingEnabled="); Serial.println(sdLoggingEnabled ? "ON" : "OFF");
  Serial.print("sdLogPath="); Serial.println(sdLogPath);
  Serial.print("sdWriteFailCount="); Serial.println(sdWriteFailCount);
  Serial.print("sdQueueSpaces="); Serial.println(sdQueue ? uxQueueSpacesAvailable(sdQueue) : 0);
  Serial.println("Task: Core 0 (Async FreeRTOS)");
  Serial.println("Pins: CS=13 SCK=14 MOSI=23 MISO=27 (HSPI)");
  Serial.println("=========================");
}

// ---------------- Output apply ----------------
static int outLastPumpUs = -1, outLastStartUs = -1;   // last ESC values written (-1 = rewrite)

void invalidateOutputCache() { outLastPumpUs = -1; outLastStartUs = -1; }

void applyOutputs() {
  if (supTrip) {
    // Supervisor forced fuel/igniter off; never re-energise before loop() has handled the trip
    pumpTargetUs = ESC_SAFE_US; pumpUs = ESC_SAFE_US;
    ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  }
  pumpUs = constrain(pumpUs, ESC_MIN_US, ESC_MAX_US);
  startUs = constrain(startUs, ESC_MIN_US, ESC_MAX_US);

  if (pumpUs != outLastPumpUs) { escWriteUs(PIN_ESC_PUMP, LEDC_CH_PUMP, pumpUs, escPumpPeriodUs); outLastPumpUs = pumpUs; }
  if (startUs != outLastStartUs) { escWriteUs(PIN_ESC_START, LEDC_CH_START, startUs, escStartPeriodUs); outLastStartUs = startUs; }

  // GPIO levels rewritten every call (cheap; repairs any external/other-core write)
  digitalWrite(PIN_IGN,     (ignCmd == IGN_ACTIVE_HIGH) ? HIGH : LOW);
  digitalWrite(PIN_VALVE_1, (valve1Cmd == VALVE_ACTIVE_HIGH) ? HIGH : LOW);
  digitalWrite(PIN_VALVE_2, (valve2Cmd == VALVE_ACTIVE_HIGH) ? HIGH : LOW);
}

void startEstopHold() { estopHoldActive = true; estopHoldStartMs = millis(); }

void emergencyStop() {
  egtRefresh();   // purge decision on the current EGT validity
  // Fuel + igniter off at once (no ramp)
  setPumpTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US;
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  if (escCalActive) startUs = ESC_SAFE_US;   // calibration drove the starter ESC directly
  escCalActive = false;
  applyOutputs();
  startEstopHold();
  sdLogEvent("EV:A03_ESTOP");

  // Cooling purge, fail-closed: purge unless EGT is valid and <= 80 C. A running starter is left as it is.
  bool purge = true;
  if (startTargetUs > ESC_SAFE_US) {
    Serial.print("EV:A03|START="); Serial.println(startUs);
  } else if (!egt.ok || isnan(egt.c) || egt.c > PURGE_COOL_C) {
    setStartTargetUs(PURGE_STARTER_US);
    Serial.print("EV:A03|EGT=");
    if (egt.ok && !isnan(egt.c)) Serial.println(egt.c, 1); else Serial.println("ERR");
  } else {
    purge = false;
    Serial.println("EV:A04");
  }
  if (purge && !purgeActive) {
    purgeActive = true; purgeEgtSeen = false; purgeCoolTiming = false; purgeStartMs = millis();
  }
  applyOutputs();
}

void allOff() {
  setPumpTargetUs(ESC_SAFE_US); setStartTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US; startUs = ESC_SAFE_US; // Ngắt lập tức không qua Ramp
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  escCalActive = false;
  purgeActive = false;
  applyOutputs();
  startEstopHold();
  sdLogEvent("EV:A05_ALL_OFF");
}

// Automatic trip: cut fuel (estop semantics + purge), latch the first cause, report once.
void tripEngine(uint8_t code, const char* detail) {
  if (tripCode == 0) tripCode = code;
  emergencyStop();
  char line[96];
  snprintf(line, sizeof(line), "ERR:E%02u|%s", (unsigned)code, detail);
  Serial.println(line);
  sdLogEvent(line);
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
  Serial.print("ERR:REFUSED|"); Serial.print(reason); Serial.print("|"); Serial.println(kw);
  char ev[64];
  snprintf(ev, sizeof(ev), "REFUSED %s %s", reason, kw);
  sdLogEvent(ev);
}

// Commands that add fuel/ignition are refused while a trip is latched or during the estop hold.
bool refuseEnergise(const char* kw) {
  if (tripCode != 0) { refuse("TRIP_LATCHED", kw); return true; }
  if (estopHoldNow()) { refuse("ESTOP_HOLD", kw); return true; }
  return false;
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
  Serial.println(msg);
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

// esp_timer callback (CPU0): only GPIO/LEDC writes and a flag; loop() does the rest.
static void supervisorTick(void*) {
  uint32_t beat = loopBeatMs;                       // read before millis(): difference never negative
  int32_t age = (int32_t)(millis() - beat);
  if (age <= (int32_t)SUP_STALL_MS) return;
  if (!fuelOn() && !ignCmd) return;
  digitalWrite(PIN_VALVE_1, LOW); digitalWrite(PIN_VALVE_2, LOW); digitalWrite(PIN_IGN, LOW);
  escWriteUs(PIN_ESC_PUMP, LEDC_CH_PUMP, ESC_SAFE_US, escPumpPeriodUs);   // starter untouched (cooling)
  if (!supTrip) supStallMs = (uint32_t)age;
  supTrip = true;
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

void printHelp() {
  Serial.println("===== ECU Manual V1 - commands =====");
  Serial.println("help | status | showcfg");
  Serial.println("rpmdetail | rpmdetail on/off | rpmreset");
  Serial.println("set rpmfilter <20..5000>   -> RPM glitch filter (us)");
  Serial.println("set rpmedge rising|falling -> RPM interrupt edge");
  Serial.println("set ppr 1|2                -> pulses per revolution");
  Serial.println("set rpmcal on/off          -> disable/restore rest-guard for hand-spin calibration");
  Serial.println("starter <1000..2000> | starter off  -> hold starter ESC PWM");
  Serial.println("pump <1000..2000>    | pump off     -> hold pump ESC PWM");
  Serial.println("ign on | ign off            -> igniter/glow");
  Serial.println("valve1 on|off | valve2 on|off");
  Serial.println("esccal start | esccal cancel -> ESC throttle-range calib");
  Serial.println("estop                       -> emergency stop (fuel/ign off, starter purges)");
  Serial.println("alloff | stop               -> all outputs to safe (total shutdown)");
  Serial.println("savecfg | loadcfg           -> save/reload sensor setup to SD");
  Serial.println("sdstatus | sdtest           -> check SD status / write test mark");
  Serial.println("set sdlog on|off            -> enable/disable SD telemetry logging");
}

// EGT=<c>C or ERR(<fault>) | dEGT=<C/s> (0.0 when invalid or no gradient) | PEGT=<c> (= EGT without gradient) or "-"
void printEgtFields() {
  egtRefresh();
  Serial.print("EGT=");
  if (egt.ok) { Serial.print(egt.c, 1); Serial.print("C"); } else { Serial.print("ERR("); Serial.print(egtGuard.faultText()); Serial.print(")"); }
  Serial.print(" | dEGT="); Serial.print(isnan(egt.gradientCps) ? 0.0f : egt.gradientCps, 1);
}

void sendWebStatus() {
  Serial.print("WEB_DATA|");
  printEgtFields();
  Serial.print(" | PEGT="); if (egt.ok) { Serial.print(egt.cProjected3s, 1); } else { Serial.print("-"); }
  Serial.print(" | RPM="); Serial.print(rpmData.rpm, 0);
  Serial.print(" | FRPM="); Serial.print(rpmData.rpmFiltered, 0);
  Serial.print(" | RRPM="); Serial.print(rpmData.rawRawRpm, 0);
  Serial.print(" | SIG="); Serial.print(rpmData.signalRecent ? "OK" : (rpmData.noise == RPM_REST_NOISE ? "REST" : "LOST"));
  Serial.print(" | RNOISE="); Serial.print(rpmNoiseName(rpmData.noise));
  Serial.print(" | PUMP="); Serial.print(pumpUs); Serial.print("us");
  Serial.print(" | START="); Serial.print(startUs); Serial.print("us");
  Serial.print(" | IGN="); Serial.print(ignCmd ? 1 : 0);
  Serial.print(" | V1="); Serial.print(valve1Cmd ? 1 : 0);
  Serial.print(" | V2="); Serial.print(valve2Cmd ? 1 : 0);
  Serial.print(" | SD="); Serial.print(sdOk ? "OK" : "-");
  if (rpmCalMode) Serial.print(" | RPMCAL");
  Serial.print(" | ALEARN="); Serial.print(starterLearnedBins); Serial.print("/"); Serial.print(PWM_BIN_COUNT);
  Serial.print(" | PRAMP="); Serial.print(pumpRampEnabled ? 1 : 0);
  Serial.print(" | SRAMP="); Serial.print(starterRampEnabled ? 1 : 0);
  if (otaUpdatePending) {
    int remainSec = 30 - ((millis() - otaNoticeStartMs) / 1000);
    if (remainSec < 0) remainSec = 0;
    Serial.print(" | OTA=PENDING_"); Serial.print(remainSec); Serial.print("S");
  } else {
#if ECU_ENABLE_ARDUINO_OTA
    Serial.print(" | OTA="); Serial.print(otaEnabled ? (otaBusy ? "BUSY" : "READY") : "OFF");
#else
    Serial.print(" | OTA=OFF");
#endif
  }
  Serial.print(" | WIFI=");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print(WiFi.localIP());
  } else if (wifiConnecting) {
    Serial.print("CONNECTING");
  } else {
    Serial.print("OFF");
  }
  Serial.print(" | VER=" ECU_FW_VERSION);
  Serial.print(" | PROTO=2 | TRIP=");
  if (tripCode) { Serial.print("E0"); Serial.print((int)tripCode); } else { Serial.print("NONE"); }
  Serial.print(" | LINK="); Serial.print(linkStateName());
  Serial.print(" | PURGE="); Serial.print(purgeActive ? 1 : 0);
  Serial.print(" | LIVE="); Serial.print(engineLive() ? 1 : 0);
  Serial.print(" | RQ=0 | REDGE=0");
  Serial.print(" | LOOP="); Serial.print(loopMaxMs);
  Serial.println();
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

// One line, one write (another core's print cannot split it)
void sendWebConfig() {
  char ssid[sizeof(wifiSsid)], url[sizeof(otaUrl)], line[512];
  cfgFieldCopy(ssid, sizeof(ssid), wifiSsid);
  cfgFieldCopy(url, sizeof(url), otaUrl);
  snprintf(line, sizeof(line),
           "CONFIG_DATA|START_SET=%d | PUMP_SET=%d | START_STEP=%d | PUMP_STEP=%d | PEGT_MAX=%.1f | EGT_MAX=%.1f | MAX_RPM=%.0f"
           " | WIFI_SSID=%s | OTA_URL=%s | PPR=%u | RPM_FILTER=%lu | RPM_EDGE=%s | LINK_TO=%lu | PROTO=2\r\n",
           startSetUs, pumpSetUs, startStepUs, pumpStepUs, (double)pegtLimit, (double)egtMaxLimit, (double)maxRpmLimit,
           ssid, url, (unsigned)pulsesPerRev, (unsigned long)rpmMinPulseUs, rpmEdgeName(), (unsigned long)linkTimeoutMs);
  Serial.print(line);
}
void printStatus() {
  printEgtFields();
  Serial.print(" | RPM="); Serial.print(rpmData.rpm, 0);
  Serial.print(" | FRPM="); Serial.print(rpmData.rpmFiltered, 0);
  Serial.print(" | RRPM="); Serial.print(rpmData.rawRawRpm, 0);
  Serial.print(" | SIG="); Serial.print(rpmData.signalRecent ? "OK" : (rpmData.noise == RPM_REST_NOISE ? "REST" : "LOST"));
  Serial.print(" | RNOISE="); Serial.print(rpmNoiseName(rpmData.noise));
  Serial.print(" | PUMP="); Serial.print(pumpUs); Serial.print("us");
  Serial.print(" | START="); Serial.print(startUs); Serial.print("us");
  Serial.print(" | IGN="); Serial.print(ignCmd ? 1 : 0);
  Serial.print(" | V1="); Serial.print(valve1Cmd ? 1 : 0);
  Serial.print(" | V2="); Serial.print(valve2Cmd ? 1 : 0);
  Serial.print(" | SD="); Serial.print(sdOk ? "OK" : "-");
  if (rpmCalMode) Serial.print(" | RPMCAL");
  Serial.println();
}

void printRpmDetail() {
  Serial.print("RPM_DETAIL= RPM="); Serial.print(rpmData.rpm, 0);
  Serial.print(" fRPM="); Serial.print(rpmData.rpmFiltered, 0);
  Serial.print(" RPMw="); Serial.print(rpmData.rpmWindow, 0);
  Serial.print(" RPMp="); Serial.print(rpmData.rpmPeriod, 0);
  Serial.print(" | pin="); Serial.print(rpmData.pinLevel);
  Serial.print(" acc="); Serial.print(rpmData.acceptedWindow);
  Serial.print(" raw="); Serial.print(rpmData.rawEdges);
  Serial.print(" rej="); Serial.print(rpmData.rejectedEdges);
  Serial.print(" rej%="); Serial.print(rpmData.rejectPct, 1);
  Serial.print(" | per="); Serial.print(rpmData.lastPeriodUs); Serial.print("us");
  Serial.print(" min="); Serial.print(rpmData.minIntervalUs); Serial.print("us");
  Serial.print(" max="); Serial.print(rpmData.maxIntervalUs); Serial.print("us");
  Serial.print(" avg="); Serial.print(rpmData.avgIntervalUs, 1); Serial.print("us");
  Serial.print(" | JIT="); Serial.print(rpmData.jitterPct, 1); Serial.print("%");
  Serial.print(" DIFF="); Serial.print(rpmData.rpmDiffPct, 1); Serial.print("%");
  Serial.print(" | filt="); Serial.print(rpmData.filterUs); Serial.print("us");
  Serial.print(" edge="); Serial.print(rpmEdgeName());
  Serial.print(" RNOISE="); Serial.print(rpmNoiseName(rpmData.noise));
  Serial.println();
}

void showCfg() {
  Serial.println("===== SETUP =====");
  Serial.print("ppr="); Serial.println((int)pulsesPerRev);
  Serial.print("rpmfilter="); Serial.print((uint32_t)rpmMinPulseUs); Serial.println(" us");
  Serial.print("rpmedge="); Serial.println(rpmEdgeName());
  Serial.print("ESC period pump/start="); Serial.print(escPumpPeriodUs, 1); Serial.print("/"); Serial.print(escStartPeriodUs, 1); Serial.println(" us");
  Serial.print("SD="); Serial.println(sdOk ? "OK" : "FAIL/NONE");
  Serial.println("=================");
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
  if (cmd == "rpmdetail") { updateRpm(); printRpmDetail(); return; }
  if (cmd == "rpmdetail on") { if (refuseLive("rpmdetail on")) return; rpmDetailMode = true; resetRpmStats(); Serial.println("RPM detail ON."); return; }
  if (cmd == "rpmdetail off") { rpmDetailMode = false; Serial.println("RPM detail OFF."); return; }
  if (cmd == "rpmreset") { if (refuseLive("rpmreset")) return; resetRpmStats(); return; }
  if (cmd == "rpmlearn reset") { resetLearnedRpmMap(); Serial.println("RPM learning table reset."); return; }
  if (cmd == "rpmlearn") { printLearnedRpmMap(); return; }

  // RPM sensor setup: refused while live (resets the RPM statistics)
  if (cmdArg(cmd, "set rpmfilter", a)) {
    if (refuseLive("set rpmfilter")) return;
    long f;
    if (!argIntInRange(a, RPM_FILTER_MIN_US, RPM_FILTER_MAX_US, f)) { refuse("RANGE", "set rpmfilter"); return; }
    noInterrupts(); rpmMinPulseUs = (uint32_t)f; interrupts();
    resetRpmStats(); configChanged("set"); Serial.print("rpmFilterUs="); Serial.println(f); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set rpmedge", a)) {
    if (refuseLive("set rpmedge")) return;
    if (a == "rising") rpmEdgeMode = RISING;
    else if (a == "falling") rpmEdgeMode = FALLING;
    else { Serial.println("ERROR: set rpmedge rising|falling"); return; }
    resetRpmStats(); attachRpmInterrupt(); configChanged("set");
    Serial.print("rpmEdge="); Serial.println(rpmEdgeName()); sendWebConfig(); return;
  }
  if (cmdArg(cmd, "set ppr", a)) {
    if (refuseLive("set ppr")) return;
    long p;
    if (!argIntInRange(a, 1, 2, p)) { refuse("RANGE", "set ppr"); return; }
    pulsesPerRev = (uint8_t)p; resetRpmStats(); configChanged("set"); Serial.println("OK"); sendWebConfig(); return;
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
  if (cmd == "set rpmcal on") { rpmCalMode = true; resetRpmStats(); Serial.println("RPM CAL ON."); return; }
  if (cmd == "set rpmcal off") { rpmCalMode = false; resetRpmStats(); Serial.println("RPM CAL OFF."); return; }

  if ((cmd == "set pumpramp on" || cmd == "set pumpramp off" || cmd == "set starterramp on" || cmd == "set starterramp off") &&
      refuseDuringCal(cmd.c_str())) return;
  if (cmd == "set pumpramp on") { pumpRampEnabled = true; Serial.println("PUMP RAMP ON"); sendWebStatus(); return; }
  if (cmd == "set pumpramp off") { pumpRampEnabled = false; pumpUs = pumpTargetUs; Serial.println("PUMP RAMP OFF"); sendWebStatus(); return; }
  if (cmd == "set starterramp on") { starterRampEnabled = true; Serial.println("STARTER RAMP ON"); sendWebStatus(); return; }
  if (cmd == "set starterramp off") { starterRampEnabled = false; startUs = startTargetUs; Serial.println("STARTER RAMP OFF"); sendWebStatus(); return; }

  if (cmd == "sdstatus") { printSdStatus(); return; }
  if (cmd == "sdtest") { sdLogEvent("SD_TEST_MARK"); flushSdEventQueue(); Serial.println("SD test mark logged."); return; }
  if ((cmd == "set sdlog on" || cmd == "set sdlog off") && refuseLive(cmd.c_str())) return;
  if (cmd == "set sdlog on")  { sdLoggingEnabled = true;  sdLogEvent("SD_LOG_ON");  Serial.println("SD log ON");  return; }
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

  if (cmd == "ota check" || cmd == "set ota check" || cmd == "check ota") {
    if (refuseLive("ota check")) return;
    Serial.println("HTTP OTA: Manual check requested by user...");
    checkHttpOta();
    return;
  }
  if (cmd == "ota confirm" || cmd == "set ota confirm" || cmd == "ota confirm force" || cmd == "set ota confirm force") {
    if (refuseLive("ota confirm")) return;
    if (!cmd.endsWith(" force")) {   // "force" skips only the EGT check, never the live check
      egtRefresh();
      if (!egt.ok) { refuse("EGT_INVALID", "ota confirm"); return; }
      if (egt.c > 100.0f) { refuse("ENGINE_HOT", "ota confirm"); return; }
    }
    if (!otaUpdatePending) {
      Serial.println("HTTP OTA: No update pending to confirm.");
      return;
    }
    otaUpdatePending = false;
    Serial.println("HTTP OTA: User CONFIRMED! Starting update...");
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
      if (otaUpdatePending) {                   // the pending update was found at the old URL
        otaUpdatePending = false;
        Serial.println("HTTP OTA: pending update canceled (URL changed).");
        Serial.println("EV:OTA_CANCELED");
      }
      configChanged("set");
      Serial.println("HTTP OTA: Host URL set to -> " + String(otaUrl));
      sendWebConfig();
    }
    return;
  }

  if (cmd.startsWith("starter ")) {
    // Never refused by latch/hold (cooling air). Any starter command takes over from the automatic purge.
    String arg = cmd.substring(String("starter ").length()); arg.trim();
    if (arg == "off") { purgeActive = false; setStartTargetUs(ESC_SAFE_US); applyOutputs(); sdLogEvent("STARTER OFF"); Serial.println("STARTER OFF"); return; }
    long v;
    if (!argIntInRange(arg, ESC_MIN_US, ESC_MAX_US, v)) { refuse("RANGE", "starter"); return; }
    if (refuseDuringCal("starter")) return;
    int us = (int)v;
    purgeActive = false;
    setStartTargetUs(us); applyOutputs();
    sdLogEvent(String("STARTER ") + us);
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
      if (wasValveOpen) Serial.println("EV:A01");
      else Serial.println("PUMP OFF");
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
      sendWebStatus();
      return;
    }

    setPumpTargetUs(us);
    if (pumpTargetUs <= ESC_SAFE_US) {
      pumpUs = ESC_SAFE_US;
      bool wasValveOpen = valve1Cmd || valve2Cmd;
      valve1Cmd = false; valve2Cmd = false;
      if (wasValveOpen) Serial.println("EV:A01");
    }
    applyOutputs();
    sdLogEvent(String("PUMP ") + us);
    Serial.print("PUMP="); Serial.println(us); return;
  }
  if (cmd == "ign on")  { if (refuseDuringCal("ign on") || refuseEnergise("ign on")) { sendWebStatus(); return; } ignCmd = true;  applyOutputs(); sdLogEvent("IGN ON");  Serial.println("IGN ON");  return; }
  if (cmd == "ign off") { ignCmd = false; applyOutputs(); sdLogEvent("IGN OFF"); Serial.println("IGN OFF"); return; }
  if (cmd == "valve1 on")  { if (refuseDuringCal("valve1 on") || refuseEnergise("valve1 on") || refuseEgtInvalid("valve1 on")) { sendWebStatus(); return; } valve1Cmd = true;  applyOutputs(); sdLogEvent("VALVE1 ON");  Serial.println("VALVE1 ON");  return; }
  if (cmd == "valve1 off") { 
    valve1Cmd = false; 
    sdLogEvent("VALVE1 OFF");
    if (!valve1Cmd && !valve2Cmd && pumpTargetUs > ESC_SAFE_US) {
      setPumpTargetUs(ESC_SAFE_US);
      pumpUs = ESC_SAFE_US;
      Serial.println("EV:A02");
    } else {
      Serial.println("VALVE1 OFF"); 
    }
    applyOutputs(); sendWebStatus(); return; 
  }
  if (cmd == "valve2 on")  { if (refuseDuringCal("valve2 on") || refuseEnergise("valve2 on") || refuseEgtInvalid("valve2 on")) { sendWebStatus(); return; } valve2Cmd = true;  applyOutputs(); sdLogEvent("VALVE2 ON");  Serial.println("VALVE2 ON");  return; }
  if (cmd == "valve2 off") { 
    valve2Cmd = false; 
    sdLogEvent("VALVE2 OFF");
    if (!valve1Cmd && !valve2Cmd && pumpTargetUs > ESC_SAFE_US) {
      setPumpTargetUs(ESC_SAFE_US);
      pumpUs = ESC_SAFE_US;
      Serial.println("EV:A02");
    } else {
      Serial.println("VALVE2 OFF"); 
    }
    applyOutputs(); sendWebStatus(); return; 
  }

  if (cmd == "esccal start") {
    if (refuseEnergise("esccal start") || refuseLive("esccal start")) return;
    escCalBegin(); return;
  }
  if (cmd == "esccal cancel" || cmd == "esccal off") {
    if (!calCancelled) Serial.println("ESC CAL: not active.");   // when active it was cancelled above
    return;
  }

  if (cmd == "estop" || cmd == "coolstop") {
    emergencyStop(); return;   // emergencyStop() prints the single EV:A03|.. / EV:A04 line
  }
  if (cmd == "alloff" || cmd == "stop" || cmd == "off" || cmd == "shutdown") {
    allOff(); Serial.println("EV:A05"); return;
  }
  if (cmd == "ack") {
    if (fuelOn()) { refuse("ENGINE_LIVE", "ack"); return; }
    char ev[16];
    if (tripCode) snprintf(ev, sizeof(ev), "EV:ACK|E%02u", (unsigned)tripCode);
    else snprintf(ev, sizeof(ev), "EV:ACK|NONE");
    tripCode = 0;
    Serial.println(ev);
    sdLogEvent(ev);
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
      saveConfigToNvs();   // explicit import: SD -> RAM + NVS (never sets an output)
      resetRpmStats(); 
      attachRpmInterrupt(); 
      Serial.println("Config reloaded."); 
      sendWebConfig();     // Gửi CONFIG_DATA để cập nhật Text Box
      sendWebStatus();     // Gửi WEB_DATA để UI đồng bộ thanh trượt
    } else {
      Serial.println("Config reload failed!");
    }
    return; 
  }
  cmdWasUnknown = true;
  Serial.println("Unknown command. Type help");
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
  Serial.begin(115200);
  WiFi.persistent(false);         // the Wi-Fi driver never stores SSID/password in its own flash area
  setupDelay(400);

  pinMode(PIN_LED, OUTPUT);     digitalWrite(PIN_LED, LOW); // Heartbeat LED
  pinMode(PIN_BUTTON, INPUT_PULLUP);                        // User Button (Active LOW)
  pinMode(PIN_RPM, INPUT);

  gpio_install_isr_service(0); // Cài đặt ISR service trước để tránh lỗi khi gọi attachInterrupt nhiều lần

  mountSd();
  loadConfigFromNvs(); // NVS is the only config source at boot (/ECUCFG.TXT only via "loadcfg")
  initSdLogging();
  attachRpmInterrupt();

  // ESCs see 1000 us since the first lines of setup(); keep the arming time
  setupDelay(4000);

  // Outputs back to all-safe after the arming time (no estop hold at boot)
  setPumpTargetUs(ESC_SAFE_US); setStartTargetUs(ESC_SAFE_US);
  pumpUs = ESC_SAFE_US; startUs = ESC_SAFE_US;
  ignCmd = false; valve1Cmd = false; valve2Cmd = false;
  applyOutputs();

  Serial.println("ECU Manual V1 booted (Serial-only, fully manual) - VERSION " ECU_FW_VERSION);
  Serial.print("Boot "); printEgtFields(); Serial.println();

  if (strlen(wifiSsid) > 0) {
    connectWifi();
  }

  char boot[64];
  snprintf(boot, sizeof(boot), "EV:BOOT|RST=%s|VER=%s|PROTO=2", resetReasonName(), ECU_FW_VERSION);
  Serial.println(boot);
  sdLogEvent(boot);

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

// A button already held at boot is not a press (avoids a purge start from a stuck button).
void initButtonState() {
  btnRawLast = btnStable = digitalRead(PIN_BUTTON);
  btnRawChangeMs = millis();
  btnHoldDone = true;
}

void updateButton() {
  uint32_t now = millis();
  bool raw = digitalRead(PIN_BUTTON);
  if (raw != btnRawLast) { btnRawLast = raw; btnRawChangeMs = now; }

  if (raw != btnStable && now - btnRawChangeMs >= BTN_DEBOUNCE_MS) {
    btnStable = raw;
    if (btnStable == LOW) {
      btnPressMs = now; btnHoldDone = false;
      emergencyStop();
      Serial.println("-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot).");
      sendWebStatus();
    }
  }

  if (btnStable == LOW && !btnHoldDone && now - btnPressMs >= BTN_HOLD_MS) {
    btnHoldDone = true;
    allOff();
    Serial.println("EV:A05");
    sendWebStatus();
  }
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
    estopHoldNow();
  }
  processSerialRx();
  updateLink();
  updateButton();

  if (wifiScanRequested) {
    int scanRes = WiFi.scanComplete();
    if (scanRes >= 0) {
      wifiScanRequested = false;
      if (scanRes == 0) {
        Serial.println("WIFISCAN: NONE");
      } else {
        Serial.print("WIFISCAN: ");
        for (int i = 0; i < scanRes; ++i) {
          if (i > 0) Serial.print("|");
          Serial.print(WiFi.SSID(i));
          Serial.print(",");
          Serial.print(WiFi.RSSI(i));
          Serial.print(",");
          Serial.print(WiFi.encryptionType(i) == 0 ? "OPEN" : "SEC");
        }
        Serial.println();
      }
      WiFi.scanDelete();
    } else if (millis() - wifiScanStartMs > 10000) {
      wifiScanRequested = false;
      Serial.println("WIFISCAN: NONE");
      WiFi.scanDelete();
    }
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (wifiConnecting) {
      wifiConnecting = false;
      Serial.print("WIFI: Connected! Local IP: ");
      Serial.println(WiFi.localIP());
      sendWebStatus();
    }
    if (!otaBootCheckDone) {   // once per boot, never from a running engine (blocking network call)
      otaBootCheckDone = true;
      if (engineLive()) Serial.println("HTTP OTA: automatic check skipped (engine live) - send 'ota check' when stopped.");
      else { Serial.println("HTTP OTA: automatic check after WiFi connect..."); checkHttpOta(); }
    }
  }

  updateOtaNotice();
#if ECU_ENABLE_ARDUINO_OTA
  updateArduinoOta();
#endif

  updateEscCal();

  updateRpm();
  updateEgt();
  updatePurge();
  updateRamps(); // Tính toán xung PWM mượt theo S-Curve & Exponential
  applyOutputs(); 
  updateSdTelemetry();
  flushSdEventQueue(); 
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
  if (millis() - lastStatusTime > 500) {
    lastStatusTime = millis();
    sendWebStatus(); 
    loopMaxMs = 0;
  }
}