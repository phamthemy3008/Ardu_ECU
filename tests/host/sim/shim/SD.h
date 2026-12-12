#pragma once
#include "Arduino.h"
#include "SPI.h"
#define CARD_NONE 0
#define CARD_SD 2
#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"
extern std::map<std::string, std::string> sdFiles;   // in-memory card
extern bool sdCardPresent;      // card in the slot
extern bool simSdWriteFail;     // card present but every open-for-write fails (corrupt / write-protected)
extern int simSdExistsCalls, simSdBeginCalls, simSdEndCalls;
inline void (*simSdExistsHook)(const char* path) = nullptr;   // called on every SD.exists()
class File {
 public:
  std::string path; bool ok = false; bool writing = false; size_t pos = 0;
  File() {}
  operator bool() const { return ok; }
  int available() { return ok ? (int)(sdFiles[path].size() - pos) : 0; }
  size_t size() { return ok ? sdFiles[path].size() : 0; }
  String readStringUntil(char t) {
    std::string& d = sdFiles[path]; std::string r;
    while (pos < d.size()) { char c = d[pos++]; if (c == t) break; r += c; }
    return String(r);
  }
  // a card pulled while the file is open: nothing is written, 0 returned (like a failed FAT write)
  size_t wr(const std::string& t) { if (!ok || !writing || !sdCardPresent || simSdWriteFail) return 0; sdFiles[path] += t; return t.size(); }
  size_t print(const char* c) { return wr(c); }
  size_t print(const String& c) { return wr(c.s); }
  size_t print(int v) { return wr(std::to_string(v)); }
  size_t print(unsigned int v) { return wr(std::to_string(v)); }
  size_t print(long v) { return wr(std::to_string(v)); }
  size_t print(unsigned long v) { return wr(std::to_string(v)); }
  size_t print(double v, int dec = 2) { char b[64]; snprintf(b, sizeof(b), "%.*f", dec, v); return wr(b); }
  template <typename T> size_t println(const T& v) { size_t n = print(v); return n ? n + wr("\r\n") : 0; }
  size_t println(double v, int dec) { size_t n = print(v, dec); return n ? n + wr("\r\n") : 0; }
  void flush() {}
  void close() { ok = false; }
};
// Mount model like the core: begin() is a no-op returning true while a mount is registered (end() releases it);
// a pulled card keeps the registration but every access fails.
class SDFS {
 public:
  bool mounted = false;
  bool begin(int, SPIClass&, uint32_t) {
    simEvtPush("sd", -1, 0); simSdBeginCalls++;
    if (mounted) return true;
    mounted = sdCardPresent;
    return mounted;
  }
  void end() { simSdEndCalls++; mounted = false; }
  int cardType() { return mounted && sdCardPresent ? CARD_SD : CARD_NONE; }
  bool exists(const char* p) { simSdExistsCalls++; if (simSdExistsHook) simSdExistsHook(p); return mounted && sdCardPresent && sdFiles.count(p) > 0; }
  bool remove(const char* p) { if (!mounted || !sdCardPresent) return false; sdFiles.erase(p); return true; }
  File open(const char* p, const char* mode) {
    File f; f.path = p;
    if (!mounted || !sdCardPresent) return f;
    if (mode[0] == 'r') { f.ok = sdFiles.count(p) > 0; return f; }
    if (simSdWriteFail) return f;
    if (mode[0] == 'w') sdFiles[p] = ""; else sdFiles[p];
    f.ok = true; f.writing = true;
    return f;
  }
};
extern SDFS SD;
