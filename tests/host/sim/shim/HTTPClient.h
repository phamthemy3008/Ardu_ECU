#pragma once
#include "WiFi.h"
#include "WiFiClientSecure.h"
#include <strings.h>
#define HTTPC_DISABLE_FOLLOW_REDIRECTS 0
#define HTTPC_STRICT_FOLLOW_REDIRECTS 1
#define HTTPC_FORCE_FOLLOW_REDIRECTS 2
#define HTTP_CODE_OK 200
#define HTTPC_ERROR_CONNECTION_REFUSED (-1)
#define HTTPC_ERROR_READ_TIMEOUT (-11)

// Scripted server answer for every request (GET of the check and of the update). Header names case-insensitive.
struct SimHttpAnswer {
  int code = 404;                                  // HTTP status, or a negative HTTPClient error (-1 = no connection)
  std::vector<std::pair<std::string, std::string>> headers;
  int size = -1;                                   // Content-Length (-1 = not sent)
  uint8_t firstByte = 0xE9;                        // first body byte (ESP image magic)
  bool flashMd5Mismatch = false;                   // the downloaded image does not match the x-MD5 (Update.end fails)
  std::string fileMd5;                             // MD5 of the image served ("" = equal to its x-MD5 header)
};
// What the firmware asked for (recorded at GET time)
struct SimHttpReq {
  std::string url, method;
  std::vector<std::pair<std::string, std::string>> headers;
  int clientKind = -1;                             // 0 plain, 1 TLS, -1 client already destroyed
  bool tlsBundle = false, tlsInsecure = false; unsigned long tlsHandshakeS = 0; const uint8_t* tlsBundlePtr = nullptr; size_t tlsBundleLen = 0;
  int connectMs = 0, readMs = 0, follow = -1; bool http10 = false; bool wdtSubscribed = true;
};
extern SimHttpAnswer simHttpAnswer;
extern std::vector<SimHttpReq> simHttpReqs;
extern int simHttpGets; extern bool simHttpGetWdtSubscribed;
extern std::function<void()> simHttpGetHook;   // runs inside GET (e.g. advance time = a blocking call)

inline std::string simHdr(const std::vector<std::pair<std::string, std::string>>& h, const char* name) {
  for (auto& kv : h) if (strcasecmp(kv.first.c_str(), name) == 0) return kv.second;
  return "";
}

class HTTPClient {
  WiFiClient* cl = nullptr;
  std::string url;
  int connectMs = 5000, readMs = 5000, follow = HTTPC_DISABLE_FOLLOW_REDIRECTS; bool http10 = false;
  std::vector<std::pair<std::string, std::string>> reqHeaders;
  std::vector<std::string> collect;
  std::vector<std::pair<std::string, std::string>> got;
  int size = -1;
  String location;
  bool clientAlive() const { return cl && simLiveClients().count(cl); }
 public:
  ~HTTPClient() { if (cl) cl->stop(); }        // like the core: stop() on the client it still points at
  bool begin(WiFiClient& c, const String& u) {
    if (!(starts(u.s, "https://") || starts(u.s, "http://"))) return false;   // core: protocol must be lower-case http/https
    cl = &c; url = u.s; return true;
  }
  void setConnectTimeout(int32_t ms) { connectMs = ms; }
  void setTimeout(uint16_t ms) { readMs = ms; }
  void setFollowRedirects(int f) { follow = f; }
  void useHTTP10(bool b = true) { http10 = b; }
  void addHeader(const String& n, const String& v, bool = false, bool = true) { reqHeaders.push_back({n.s, v.s}); }
  void collectHeaders(const char* keys[], size_t n) { collect.clear(); for (size_t i = 0; i < n; i++) collect.push_back(keys[i]); }
  int GET() {
    SimHttpReq r;
    r.url = url; r.method = "GET"; r.headers = reqHeaders;
    if (!cl) r.clientKind = -2;
    else if (!clientAlive()) { r.clientKind = -1; simClientUseAfterFree++; }
    else {
      r.clientKind = cl->simKind();
      if (r.clientKind == 1) { auto* t = static_cast<WiFiClientSecure*>(cl); r.tlsBundle = t->bundle; r.tlsInsecure = t->insecure; r.tlsHandshakeS = t->handshakeS;
                             r.tlsBundlePtr = t->bundlePtr; r.tlsBundleLen = t->bundleLen; }
    }
    r.connectMs = connectMs; r.readMs = readMs; r.follow = follow; r.http10 = http10; r.wdtSubscribed = simLoopWdtSubscribed;
    simHttpReqs.push_back(r);
    simHttpGets++; simHttpGetWdtSubscribed = simLoopWdtSubscribed;
    if (cl && clientAlive()) cl->streamTimeoutMs = (unsigned long)readMs;   // core: _client->setTimeout(_tcpTimeout) at connect
    if (simHttpGetHook) simHttpGetHook();
    got.clear(); size = -1; location = String("");
    const SimHttpAnswer& a = simHttpAnswer;
    if (a.code > 0) {
      for (auto& k : collect) { std::string v = simHdr(a.headers, k.c_str()); if (!v.empty()) got.push_back({k, v}); }
      size = a.size;
      location = String(simHdr(a.headers, "Location"));
      if (follow != HTTPC_DISABLE_FOLLOW_REDIRECTS && a.code >= 300 && a.code < 400) simFollowedRedirect = true;
    }
    return a.code;
  }
  int getSize() { return size; }
  WiFiClient* simClient() { return clientAlive() ? cl : nullptr; }
  String header(const char* name) { std::string v = simHdr(got, name); return String(v); }
  const String& getLocation() { return location; }
  void end() { if (cl) { cl->stop(); cl = nullptr; } }
  static String errorToString(int e) {
    if (e == HTTPC_ERROR_CONNECTION_REFUSED) return String("connection refused");
    if (e == HTTPC_ERROR_READ_TIMEOUT) return String("read Timeout");
    return String("");
  }
  static bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
  static bool simFollowedRedirect;
};
