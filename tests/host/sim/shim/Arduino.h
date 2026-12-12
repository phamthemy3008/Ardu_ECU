// Host-side shim of the Arduino/ESP32 API - just enough to run ECU_ManualV1.ino unmodified.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdarg>
#include <cctype>
#include <strings.h>
#include <string>
#include <deque>
#include <map>
#include <vector>
#include <functional>
#include <algorithm>

typedef bool boolean;
typedef uint8_t byte;
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_STATE 0x103

#define HIGH 1
#define LOW 0
#define INPUT 0x01
#define OUTPUT 0x03
#define INPUT_PULLUP 0x05
#define RISING 0x01
#define FALLING 0x02
#define CHANGE 0x03
#define IRAM_ATTR
#define digitalPinToInterrupt(p) (p)
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
using std::min;
using std::max;
using std::isnan;
using std::isinf;
using std::isfinite;

// ---------------- ordered event log (boot-order / safety checks) ----------------
// kinds: gpio, pinmode, pwm, route_gpio, route_ledc, reg, serial, sd, nvs, wifi
struct SimEvt { uint64_t t_us; const char* kind; int pin; long value; };
extern std::vector<SimEvt> simEvt;
extern uint64_t sim_us;
inline void simEvtPush(const char* kind, int pin, long value) { simEvt.push_back({sim_us, kind, pin, value}); }

// ---------------- simulated time ----------------
extern uint64_t sim_us;
void sim_advance_us(uint64_t us);          // advances time and fires RPM pulses
inline uint32_t micros() { return (uint32_t)sim_us; }
inline uint32_t millis() { return (uint32_t)(sim_us / 1000ULL); }
inline void delay(uint32_t ms) { sim_advance_us((uint64_t)ms * 1000ULL); }
inline void delayMicroseconds(uint32_t us) { sim_advance_us(us); }
inline void noInterrupts() {}
inline void interrupts() {}

// ---------------- portMUX spinlock (single-threaded sim: the RPM ISR runs from sim_advance_us) ----------------
// simMuxViolations counts an ISR that starts while the loop holds the lock, unbalanced exits, and time advancing
// (= interrupts possible) inside a loop critical section.
typedef struct { int held; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {0}
extern int simMuxViolations, simLoopMuxHeld;
extern uint64_t simMuxEnters;
inline void simMuxEnter(portMUX_TYPE* m, bool isr) { if (m->held) simMuxViolations++; m->held = isr ? 2 : 1; simMuxEnters++; if (!isr) simLoopMuxHeld++; }
inline void simMuxExit(portMUX_TYPE* m, bool isr) { if (m->held != (isr ? 2 : 1)) simMuxViolations++; m->held = 0; if (!isr) simLoopMuxHeld--; }
#define portENTER_CRITICAL(m) simMuxEnter((m), false)
#define portEXIT_CRITICAL(m) simMuxExit((m), false)
#define portENTER_CRITICAL_ISR(m) simMuxEnter((m), true)
#define portEXIT_CRITICAL_ISR(m) simMuxExit((m), true)

// ---------------- String ----------------
inline uint64_t simStringCtors = 0;   // String objects constructed (heap work on the target): telemetry path check
class String {
 public:
  std::string s;
  String() { simStringCtors++; }
  String(const String& o) : s(o.s) { simStringCtors++; }
  String(String&& o) noexcept : s(std::move(o.s)) { simStringCtors++; }
  String& operator=(const String&) = default;
  String& operator=(String&&) = default;
  String(const char* c) : s(c ? c : "") { simStringCtors++; }
  String(const std::string& c) : s(c) { simStringCtors++; }
  String(char c) : s(1, c) { simStringCtors++; }
  String(int v) : s(std::to_string(v)) { simStringCtors++; }
  String(unsigned int v) : s(std::to_string(v)) { simStringCtors++; }
  String(long v) : s(std::to_string(v)) { simStringCtors++; }
  String(unsigned long v) : s(std::to_string(v)) { simStringCtors++; }
  String(float v, int dec = 2) { simStringCtors++; char b[64]; snprintf(b, sizeof(b), "%.*f", dec, (double)v); s = b; }
  String(double v, int dec = 2) { simStringCtors++; char b[64]; snprintf(b, sizeof(b), "%.*f", dec, v); s = b; }
  unsigned int length() const { return (unsigned int)s.size(); }
  const char* c_str() const { return s.c_str(); }
  char operator[](unsigned int i) const { return i < s.size() ? s[i] : 0; }
  String& operator+=(const String& o) { s += o.s; return *this; }
  String& operator+=(const char* o) { s += (o ? o : ""); return *this; }
  String& operator+=(char c) { s += c; return *this; }
  String& operator+=(int v) { s += std::to_string(v); return *this; }
  bool operator==(const String& o) const { return s == o.s; }
  bool operator==(const char* o) const { return s == (o ? o : ""); }
  bool operator!=(const char* o) const { return !(*this == o); }
  bool startsWith(const String& p) const { return s.compare(0, p.s.size(), p.s) == 0 && s.size() >= p.s.size(); }
  bool endsWith(const String& p) const { return s.size() >= p.s.size() && s.compare(s.size() - p.s.size(), p.s.size(), p.s) == 0; }
  int indexOf(char c) const { auto p = s.find(c); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(char c, unsigned int from) const { auto p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(char c) const { auto p = s.rfind(c); return p == std::string::npos ? -1 : (int)p; }
  String substring(unsigned int a) const { return a >= s.size() ? String("") : String(s.substr(a)); }
  String substring(unsigned int a, unsigned int b) const {
    if (a > b) std::swap(a, b);
    if (a >= s.size()) return String("");
    if (b > s.size()) b = s.size();
    return String(s.substr(a, b - a));
  }
  void trim() {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    s = s.substr(a, b - a);
  }
  void toLowerCase() { for (auto& c : s) c = (char)tolower((unsigned char)c); }
  // ESP32: long is 32-bit and newlib atol()==strtol() saturates at LONG_MAX/LONG_MIN -> emulate that on the 64-bit host
  long toInt() const { long long v = strtoll(s.c_str(), nullptr, 10); if (v > 2147483647LL) v = 2147483647LL; if (v < -2147483648LL) v = -2147483648LL; return (long)v; }
  float toFloat() const { return (float)atof(s.c_str()); }
  void toCharArray(char* buf, unsigned int size) const {
    if (!size || !buf) return;
    unsigned int n = std::min<unsigned int>(size - 1, (unsigned int)s.size());
    memcpy(buf, s.data(), n); buf[n] = 0;
  }
  void replace(const String& a, const String& b) {
    if (a.s.empty()) return;
    size_t pos = 0;
    while ((pos = s.find(a.s, pos)) != std::string::npos) { s.replace(pos, a.s.size(), b.s); pos += b.s.size(); }
  }
  void reserve(unsigned int) {}
};
inline String operator+(const String& a, const String& b) { return String(a.s + b.s); }
inline String operator+(const String& a, const char* b) { return String(a.s + (b ? b : "")); }
inline String operator+(const char* a, const String& b) { return String(std::string(a ? a : "") + b.s); }
inline String operator+(const String& a, int v) { return String(a.s + std::to_string(v)); }
inline String operator+(const String& a, char c) { return String(a.s + std::string(1, c)); }

// ---------------- IPAddress ----------------
struct IPAddress {
  uint8_t b[4] = {0, 0, 0, 0};
  IPAddress() {}
  IPAddress(uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3) { b[0] = a0; b[1] = a1; b[2] = a2; b[3] = a3; }
  uint8_t operator[](int i) const { return b[i]; }
};

// ---------------- Serial ----------------
// Optional scenario hook: runs at the start of every Serial.available() call (e.g. a supervisor tick inside
// processSerialRx(), before the pass reads its command line).
extern void (*simSerAvailHook)();
class HardwareSerial {
 public:
  std::deque<char> rx;
  std::string out;        // everything printed
  uint64_t txBytes = 0;
  bool echo = false;
  size_t rxBufSize = 256; bool begun = false; bool rxSizeSetBeforeBegin = false;
  void begin(unsigned long) { simEvtPush("serial", -1, 0); begun = true; }
  size_t setRxBufferSize(size_t n) { if (!begun) { rxBufSize = n; rxSizeSetBeforeBegin = true; } return begun ? 0 : n; }
  // TX: optional UART timing model (simTxUsPerByte > 0): bytes drain at that rate from a ring of txBufSize + 128 (FIFO);
  // a write blocks (simulated time advances, interrupts and timers run) only while the ring is full.
  size_t txBufSize = 0; bool txSizeSetBeforeBegin = false;
  size_t setTxBufferSize(size_t n) { if (!begun) { txBufSize = n > 128 ? n : 0; txSizeSetBeforeBegin = true; } return begun ? 0 : txBufSize; }
  int available() { if (simSerAvailHook) simSerAvailHook(); return (int)rx.size(); }
  int read() { if (rx.empty()) return -1; char c = rx.front(); rx.pop_front(); return (unsigned char)c; }
  void w(const std::string& t);   // one call = one UART write (one "serial" event with its size)
  size_t write(const uint8_t* b, size_t n) { w(std::string((const char*)b, n)); return n; }
  size_t write(uint8_t c) { w(std::string(1, (char)c)); return 1; }
  int availableForWrite();          // free TX ring bytes (harness UART model)
  size_t print(const char* c) { w(c ? c : ""); return 1; }
  size_t print(const String& c) { w(c.s); return 1; }
  size_t print(char c) { w(std::string(1, c)); return 1; }
  size_t print(int v) { w(std::to_string(v)); return 1; }
  size_t print(unsigned int v) { w(std::to_string(v)); return 1; }
  size_t print(long v) { w(std::to_string(v)); return 1; }
  size_t print(unsigned long v) { w(std::to_string(v)); return 1; }
  size_t print(unsigned char v) { w(std::to_string((unsigned)v)); return 1; }
  size_t print(double v, int dec = 2) { char b[64]; snprintf(b, sizeof(b), "%.*f", dec, v); w(b); return 1; }
  size_t print(const IPAddress& ip) { char b[32]; snprintf(b, sizeof(b), "%u.%u.%u.%u", ip.b[0], ip.b[1], ip.b[2], ip.b[3]); w(b); return 1; }
  size_t println() { w("\n"); return 1; }
  template <typename T> size_t println(const T& v) { print(v); w("\n"); return 1; }
  size_t println(double v, int dec) { print(v, dec); w("\n"); return 1; }
  size_t printf(const char* fmt, ...) {
    char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap); w(b); return 1;
  }
};
extern HardwareSerial Serial;

// ---------------- GPIO / LEDC ----------------
// Pad model: pinRoute[p] = 0 plain GPIO output (level pinState[p]), 1 = LEDC (pulse ledcDuty[p]).
// A CPU-only reset keeps both (the harness can pre-load an "energised" state before setup()).
struct PinEvent { uint64_t t_us; int pin; long value; const char* kind; };
extern std::vector<PinEvent> pinLog;
extern int pinState[64];
extern int pinInput[64];
extern int pinRoute[64];
extern uint32_t ledcDuty[64];
inline long dutyToUs(uint32_t d) { return lround((double)d * 20000.0 / 65535.0); }
// MAX31855 pin-level model (harness max31855_model.inc) owns the EGT pins: their edges (66 per read) are not logged.
void simEgtPinMode(uint8_t pin, uint8_t mode);
bool simEgtPinWrite(uint8_t pin, uint8_t v);   // true = EGT pin, handled by the model
bool simEgtPinRead(uint8_t pin, int& v);
inline void pinMode(uint8_t p, uint8_t m) {
  if (m == 0x03) { pinRoute[p] = 0; simEvtPush("route_gpio", p, 0); }   // gpio_config(OUTPUT) routes the pad to plain GPIO
  simEvtPush("pinmode", p, m);
  simEgtPinMode(p, m);
}
// Optional scenario hooks: simPinWriteHook runs after every GPIO write; simPwmWriteHook runs before a LEDC duty write
// takes effect (written false) and after it (written true); simPinReadHook gives an input level as a function of time
// (return -1: use pinInput[pin]).
extern void (*simPinWriteHook)(uint8_t pin, uint8_t v);
extern void (*simPwmWriteHook)(uint8_t pin, bool written);
extern int (*simPinReadHook)(uint8_t pin);
inline void digitalWrite(uint8_t pin, uint8_t v) {
  if (simEgtPinWrite(pin, v)) return;
  pinState[pin] = v; pinLog.push_back({sim_us, pin, v, "gpio"}); simEvtPush("gpio", pin, v);
  if (simPinWriteHook) simPinWriteHook(pin, v);
}
inline int digitalRead(uint8_t pin) {
  int v; if (simEgtPinRead(pin, v)) return v;
  if (simPinReadHook && (v = simPinReadHook(pin)) >= 0) return v;
  return pinInput[pin];
}
// real core 3.x ledcAttach() re-reads the channel duty register: after a CPU reset the old duty survives
inline bool ledcAttach(uint8_t pin, uint32_t, uint8_t) { pinRoute[pin] = 1; simEvtPush("route_ledc", pin, dutyToUs(ledcDuty[pin])); return true; }
inline uint32_t ledcReadFreq(uint8_t) { return 50; }
inline bool ledcWrite(uint8_t pin, uint32_t duty) {
  if (simPwmWriteHook) simPwmWriteHook(pin, false);
  ledcDuty[pin] = duty;
  long us = dutyToUs(duty);
  pinLog.push_back({sim_us, pin, us, "pwm_us"});
  simEvtPush("pwm", pin, us);
  if (simPwmWriteHook) simPwmWriteHook(pin, true);
  return true;
}
// what the pad emits: LEDC pulse width in us, or for plain GPIO 0 (LOW) / -1 (constant HIGH)
inline long padOut(int pin) { return pinRoute[pin] == 1 ? dutyToUs(ledcDuty[pin]) : (pinState[pin] ? -1 : 0); }
// ---------------- esp32-hal: loop task WDT, panic hook ----------------
extern bool simLoopWdtSubscribed;
extern int simLoopWdtEnableCalls, simLoopWdtDisableCalls;
extern uint64_t simTwdtLastFeedUs;
inline void enableLoopWDT() { simLoopWdtSubscribed = true; simLoopWdtEnableCalls++; simTwdtLastFeedUs = sim_us; }
inline void disableLoopWDT() { if (simLoopWdtSubscribed) { simLoopWdtSubscribed = false; simLoopWdtDisableCalls++; } }
typedef struct { int core; const char* reason; const void* pc; bool backtrace_corrupt; bool backtrace_continues;
                 unsigned int backtrace_len; unsigned int backtrace[60]; } arduino_panic_info_t;
typedef void (*arduino_panic_handler_t)(arduino_panic_info_t* info, void* arg);
extern arduino_panic_handler_t simPanicHandler;
extern void* simPanicArg;
inline void set_arduino_panic_handler(arduino_panic_handler_t h, void* a) { simPanicHandler = h; simPanicArg = a; }

typedef void (*voidFuncPtr)(void);
extern voidFuncPtr rpmIsrPtr;
extern int simRpmIrqMode, simRpmAttachCalls, simRpmAttachPin;
inline void attachInterrupt(uint8_t pin, voidFuncPtr f, int mode) { rpmIsrPtr = f; simRpmIrqMode = mode; simRpmAttachPin = pin; simRpmAttachCalls++; }
inline int gpio_install_isr_service(int) { return 0; }

// ---------------- FreeRTOS ----------------
typedef void* TaskHandle_t;
typedef void* QueueHandle_t;
typedef void* SemaphoreHandle_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY 0xFFFFFFFFUL
#define pdMS_TO_TICKS(x) (x)
extern std::vector<std::string> sdQueueLines;
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return (void*)1; }
inline int xSemaphoreTake(SemaphoreHandle_t, uint32_t) { return pdTRUE; }
inline int xSemaphoreGive(SemaphoreHandle_t) { return pdTRUE; }
// Queue model: bounded FIFO of item copies (never blocks). sdQueueLines records the text of every accepted send.
struct SimQueue { std::deque<std::string> q; size_t cap, item; };
inline QueueHandle_t xQueueCreate(int n, int sz) { return new SimQueue{{}, (size_t)n, (size_t)sz}; }
inline void vQueueDelete(QueueHandle_t h) { delete (SimQueue*)h; }
inline int xQueueSend(QueueHandle_t h, const void* item, uint32_t) {
  SimQueue* q = (SimQueue*)h;
  if (q->q.size() >= q->cap) return pdFALSE;
  q->q.push_back(std::string((const char*)item, q->item)); sdQueueLines.push_back(std::string((const char*)item)); return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t h, void* out, uint32_t) {
  SimQueue* q = (SimQueue*)h;
  if (q->q.empty()) return pdFALSE;
  memcpy(out, q->q.front().data(), q->item); q->q.pop_front(); return pdTRUE;
}
inline unsigned uxQueueSpacesAvailable(QueueHandle_t h) { SimQueue* q = (SimQueue*)h; return (unsigned)(q->cap - q->q.size()); }
inline int xTaskCreatePinnedToCore(void (*)(void*), const char*, int, void*, int, TaskHandle_t* h, int) { if (h) *h = (void*)3; return pdTRUE; }
inline void vTaskDelay(uint32_t) {}

// ---------------- ESP (EspClass subset used by the OTA code) ----------------
extern std::string simSketchMd5;          // what ESP.getSketchMD5() returns (lower-case hex like the core)
extern uint32_t simFreeSketchSpace;       // size of the next OTA slot
void simEspRestart();                     // harness: records the restart and runs the registered shutdown handler
void simOnSketchMd5();                    // harness: counts the calls, records whether an output was energised
class EspClass {
 public:
  String getSketchMD5() { simOnSketchMd5(); return String(simSketchMd5); }
  uint32_t getFreeSketchSpace() { return simFreeSketchSpace; }
  void restart() { simEspRestart(); }
};
extern EspClass ESP;
