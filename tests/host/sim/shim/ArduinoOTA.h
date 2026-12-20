#pragma once
#include "Arduino.h"
// Used only by the ECU_ENABLE_ARDUINO_OTA=1 build of the harness (harness_ota1)
#define U_FLASH 0
enum ota_error_t { OTA_AUTH_ERROR, OTA_BEGIN_ERROR, OTA_CONNECT_ERROR, OTA_RECEIVE_ERROR, OTA_END_ERROR };
class ArduinoOTAClass {
 public:
  std::function<void()> startCb, endCb;
  std::function<void(unsigned int, unsigned int)> progressCb;
  std::function<void(ota_error_t)> errorCb;
  std::string hostname, password;
  int beginCalls = 0, endCalls = 0, handleCalls = 0;
  bool listening = false;
  std::function<void()> handleHook;       // runs inside handle() (e.g. an invitation -> callbacks)
  void setHostname(const char* h) { hostname = h ? h : ""; }
  void setPassword(const char* p) { password = p ? p : ""; }
  void onStart(std::function<void()> f) { startCb = f; }
  void onEnd(std::function<void()> f) { endCb = f; }
  void onProgress(std::function<void(unsigned int, unsigned int)> f) { progressCb = f; }
  void onError(std::function<void(ota_error_t)> f) { errorCb = f; }
  void begin() { beginCalls++; listening = true; }
  void end() { endCalls++; listening = false; }
  void handle() { handleCalls++; if (handleHook) handleHook(); }
  int getCommand() { return U_FLASH; }
};
extern ArduinoOTAClass ArduinoOTA;
