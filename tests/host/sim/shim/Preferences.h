#pragma once
#include "Arduino.h"
extern std::map<std::string, std::string> nvsStore;
extern int nvsWrites;
class Preferences {
 public:
  bool begin(const char*, bool) { simEvtPush("nvs", -1, 0); return true; }
  void end() {}
  bool isKey(const char* k) { return nvsStore.count(k) > 0; }
  template <typename T> void put(const char* k, T v) { std::string s((const char*)&v, sizeof(T)); if (!nvsStore.count(k) || nvsStore[k] != s) { nvsStore[k] = s; nvsWrites++; } }
  template <typename T> T get(const char* k, T d) { if (!nvsStore.count(k)) return d; T v; memcpy(&v, nvsStore[k].data(), sizeof(T)); return v; }
  void putFloat(const char* k, float v) { put<float>(k, v); }
  void putUChar(const char* k, uint8_t v) { put<uint8_t>(k, v); }
  void putUInt(const char* k, uint32_t v) { put<uint32_t>(k, v); }
  void putUShort(const char* k, uint16_t v) { put<uint16_t>(k, v); }
  void putString(const char* k, const char* v) { std::string s(v); if (!nvsStore.count(k) || nvsStore[k] != s) { nvsStore[k] = s; nvsWrites++; } }
  float getFloat(const char* k, float d) { return get<float>(k, d); }
  uint8_t getUChar(const char* k, uint8_t d) { return get<uint8_t>(k, d); }
  uint32_t getUInt(const char* k, uint32_t d) { return get<uint32_t>(k, d); }
  uint16_t getUShort(const char* k, uint16_t d) { return get<uint16_t>(k, d); }
  String getString(const char* k, const char* d) { return nvsStore.count(k) ? String(nvsStore[k]) : String(d); }
};
