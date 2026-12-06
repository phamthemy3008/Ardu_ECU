#pragma once
#include "Arduino.h"
#include <set>
#define WIFI_STA 1
#define WIFI_OFF 0
#define WL_CONNECTED 3
#define WL_DISCONNECTED 6
class WiFiClass {
 public:
  int st = WL_DISCONNECTED;
  bool persistentFlag = true; bool persistentSetBeforeMode = false; int modeCalls = 0, beginCalls = 0, scanCalls = 0;
  std::string lastSsid, lastPass;
  void persistent(bool p) { persistentFlag = p; if (modeCalls == 0) persistentSetBeforeMode = !p; }
  void mode(int) { simEvtPush("wifi", -1, 0); modeCalls++; }
  void begin(const char* s, const char* p) { simEvtPush("wifi", -1, 1); beginCalls++; lastSsid = s ? s : ""; lastPass = p ? p : ""; }
  int status() { return st; }
  IPAddress ip = IPAddress(192, 168, 1, 77);
  IPAddress localIP() { return st == WL_CONNECTED ? ip : IPAddress(); }
  int RSSI() { return -50; }
  int RSSI(int) { return -50; }
  int disconnectCalls = 0; bool lastDisconnectWifiOff = false; unsigned long lastDisconnectTimeout = 0;
  // core 3.x: disconnect(wifioff, eraseap, timeoutLength); timeoutLength 0 = do not wait for the driver
  bool disconnect(bool wifioff = false, bool = false, unsigned long timeoutLength = 100) {
    disconnectCalls++; lastDisconnectWifiOff = wifioff; lastDisconnectTimeout = timeoutLength; st = WL_DISCONNECTED; return true;
  }
  int scanNetworks(bool = false) { scanCalls++; return -1; }
  int scanComplete() { return -1; }
  String SSID(int) { return String("x"); }
  int encryptionType(int) { return 0; }
  void scanDelete() {}
};
extern WiFiClass WiFi;

// Network clients. Every live client object is registered, so the HTTP shim can detect a use of a destroyed client
// (the old firmware destroyed its TLS client before the HTTPClient that still pointed at it).
inline std::set<const void*>& simLiveClients() { static std::set<const void*> s; return s; }
extern int simClientUseAfterFree;
class WiFiClient {
 public:
  WiFiClient() { simLiveClients().insert(this); }
  WiFiClient(const WiFiClient&) { simLiveClients().insert(this); }
  virtual ~WiFiClient() { simLiveClients().erase(this); }
  virtual int simKind() const { return 0; }   // 0 = plain TCP, 1 = TLS
  void stop() { if (!simLiveClients().count(this)) simClientUseAfterFree++; }
};
