#pragma once
#include "WiFi.h"
// TLS client: records how it was configured (CA bundle / setInsecure / handshake time-out)
extern int simTlsInsecureCalls, simTlsBundleCalls;
extern int simTlsLastErr;
extern std::string simTlsLastErrText;
class WiFiClientSecure : public WiFiClient {
 public:
  bool bundle = false, insecure = false;
  const uint8_t* bundlePtr = nullptr; size_t bundleLen = 0;
  unsigned long handshakeS = 120;   // core default 120 s
  int simKind() const override { return 1; }
  void setInsecure() { insecure = true; simTlsInsecureCalls++; }
  void setCACertBundle(const uint8_t* b, size_t n) { bundle = (b && n); bundlePtr = b; bundleLen = n; simTlsBundleCalls++; }
  void setHandshakeTimeout(unsigned long s) { handshakeS = s; }
  int lastError(char* buf, size_t n) { snprintf(buf, n, "%s", simTlsLastErrText.c_str()); return simTlsLastErr; }
};
