#pragma once
#include "HTTPClient.h"
// Model of core 3.3.11 HTTPUpdate::handleUpdate(): GET through the caller's HTTPClient (HTTP/1.0, own read time-out,
// redirect mode, x-ESP32-sketch-md5), 304/204 -> NO_UPDATES, 200 needs a size, the 0xE9 magic and a 32-char x-MD5 (if sent).
#define HTTP_UE_TOO_LESS_SPACE           (-100)
#define HTTP_UE_SERVER_NOT_REPORT_SIZE   (-101)
#define HTTP_UE_SERVER_FILE_NOT_FOUND    (-102)
#define HTTP_UE_SERVER_FORBIDDEN         (-103)
#define HTTP_UE_SERVER_WRONG_HTTP_CODE   (-104)
#define HTTP_UE_SERVER_FAULTY_MD5        (-105)
#define HTTP_UE_BIN_VERIFY_HEADER_FAILED (-106)
#define HTTP_UE_BIN_FOR_WRONG_FLASH      (-107)
#define HTTP_UE_NO_PARTITION             (-108)
// Update.h error codes (core 3.3.11)
#define UPDATE_ERROR_WRITE (1)
#define UPDATE_ERROR_ERASE (2)
#define UPDATE_ERROR_READ (3)
#define UPDATE_ERROR_SPACE (4)
#define UPDATE_ERROR_SIZE (5)
#define UPDATE_ERROR_STREAM (6)
#define UPDATE_ERROR_MD5 (7)
#define UPDATE_ERROR_MAGIC_BYTE (8)
#define UPDATE_ERROR_ACTIVATE (9)
#define UPDATE_ERROR_ABORT (12)
enum HTTPUpdateResult { HTTP_UPDATE_FAILED, HTTP_UPDATE_NO_UPDATES, HTTP_UPDATE_OK };
typedef HTTPUpdateResult t_httpUpdate_return;
extern int simHttpUpdates, simHttpUpdateFlashed;
extern int simHttpUpdateTimeoutMs; extern bool simHttpUpdateReboot;
extern uint32_t simFreeSketchSpace;
// Download model (after the headers): simUpdateForceErr = Updater error of writeStream()/end() (e.g. 1 WRITE, 6 STREAM);
// simUpdateStall = the connection goes silent: the core Updater retries 300 x (readBytes wait + delay(100)); a plain
// client's readBytes waits its Stream time-out, a TLS client's returns at once -> UPDATE_ERROR_STREAM.
// The image actually served is simHttpAnswer.fileMd5 ("" = the x-MD5 header value; flashMd5Mismatch = something else).
extern int simUpdateForceErr; extern bool simUpdateStall; extern uint64_t simUpdateStallUs; extern int simUpdateBytesWritten;
// Updater (global Update): abort() before the first write makes writeStream() return 0 (UPDATE_ERROR_ABORT)
struct UpdateClass {
  bool running = false; int error = 0; int aborts = 0;
  std::function<void(size_t, size_t)> progressCb;
  void abort() { aborts++; running = false; error = UPDATE_ERROR_ABORT; }
};
extern UpdateClass Update;
class HTTPUpdate {
  int timeoutMs; bool reboot = true; int follow = HTTPC_DISABLE_FOLLOW_REDIRECTS; int lastError = 0;
  String md5Sum; std::function<void()> cbStart; std::function<void(int, int)> cbProgress;
 public:
  HTTPUpdate(int httpClientTimeout = 8000) : timeoutMs(httpClientTimeout) {}
  void rebootOnUpdate(bool r) { reboot = r; }
  void setFollowRedirects(int f) { follow = f; }
  void setMD5sum(const String& m) { md5Sum = m; }
  void onStart(std::function<void()> f) { cbStart = f; }
  void onProgress(std::function<void(int, int)> f) { cbProgress = f; }
  t_httpUpdate_return update(HTTPClient& http, const String& = String("")) {
    simHttpUpdates++; simHttpUpdateTimeoutMs = timeoutMs; simHttpUpdateReboot = reboot;
    http.useHTTP10(true); http.setTimeout((uint16_t)timeoutMs); http.setFollowRedirects(follow);
    http.addHeader("x-ESP32-sketch-md5", ESP.getSketchMD5());   // core: always sent
    const char* keys[] = {"x-MD5"};
    http.collectHeaders(keys, 1);
    int code = http.GET();
    int len = http.getSize();
    String md5 = md5Sum.length() ? md5Sum : http.header("x-MD5");   // core: setMD5sum() wins over the header
    t_httpUpdate_return ret = HTTP_UPDATE_FAILED;
    if (code <= 0) lastError = code;
    else if (code == 200) {
      if (len <= 0) lastError = HTTP_UE_SERVER_NOT_REPORT_SIZE;
      else if ((uint32_t)len > simFreeSketchSpace) lastError = HTTP_UE_TOO_LESS_SPACE;
      else {
        if (cbStart) cbStart();                                     // core: after the headers, before the download
        if (simHttpAnswer.firstByte != 0xE9) lastError = HTTP_UE_BIN_VERIFY_HEADER_FAILED;
        else {                                                      // runUpdate(): begin, progress(0), setMD5, writeStream, end
          Update.running = true; Update.error = 0;
          if (cbProgress) { Update.progressCb = cbProgress; cbProgress(0, len); }
          if (!Update.running) lastError = Update.error;
          else if (md5.length() && md5.length() != 32) lastError = HTTP_UE_SERVER_FAULTY_MD5;
          else if (simUpdateStall) {
            WiFiClient* c = http.simClient();
            const uint64_t per = (c && c->simKind() == 0 ? (uint64_t)c->streamTimeoutMs : 0) + 100;
            simUpdateStallUs = 300ULL * per * 1000ULL; sim_advance_us(simUpdateStallUs);
            lastError = UPDATE_ERROR_STREAM;
          } else if (simUpdateForceErr) lastError = simUpdateForceErr;
          else {
            simUpdateBytesWritten += len;
            const std::string served = simHttpAnswer.fileMd5.empty() ? simHdr(simHttpAnswer.headers, "x-MD5") : simHttpAnswer.fileMd5;
            if (md5.length() && (simHttpAnswer.flashMd5Mismatch || strcasecmp(served.c_str(), md5.c_str()) != 0)) lastError = UPDATE_ERROR_MD5;
            else { lastError = 0; ret = HTTP_UPDATE_OK; simHttpUpdateFlashed++; }
          }
          Update.running = false;
        }
      }
    } else if (code == 304 || code == 204) ret = HTTP_UPDATE_NO_UPDATES;
    else if (code == 404) lastError = HTTP_UE_SERVER_FILE_NOT_FOUND;
    else if (code == 403) lastError = HTTP_UE_SERVER_FORBIDDEN;
    else lastError = HTTP_UE_SERVER_WRONG_HTTP_CODE;
    http.end();
    return ret;
  }
  int getLastError() { return lastError; }
  String getLastErrorString() {
    switch (lastError) {
      case 0: return String("");
      case HTTP_UE_TOO_LESS_SPACE: return String("Not Enough space");
      case HTTP_UE_SERVER_NOT_REPORT_SIZE: return String("Server Did Not Report Size");
      case HTTP_UE_SERVER_FILE_NOT_FOUND: return String("File Not Found (404)");
      case HTTP_UE_SERVER_FORBIDDEN: return String("Forbidden (403)");
      case HTTP_UE_SERVER_WRONG_HTTP_CODE: return String("Wrong HTTP Code");
      case HTTP_UE_SERVER_FAULTY_MD5: return String("Wrong MD5");
      case HTTP_UE_BIN_VERIFY_HEADER_FAILED: return String("Verify Bin Header Failed");
      case UPDATE_ERROR_MD5: return String("Update error: MD5 Check Failed");
      case UPDATE_ERROR_STREAM: return String("Update error: Stream Read Timeout");
      case UPDATE_ERROR_ABORT: return String("Update error: Aborted");
      case UPDATE_ERROR_WRITE: return String("Update error: Flash Write Failed");
      default: return String("HTTP error: ") + HTTPClient::errorToString(lastError);
    }
  }
};
