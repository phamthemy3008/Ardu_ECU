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
#define UPDATE_ERROR_MD5 (7)
enum HTTPUpdateResult { HTTP_UPDATE_FAILED, HTTP_UPDATE_NO_UPDATES, HTTP_UPDATE_OK };
typedef HTTPUpdateResult t_httpUpdate_return;
extern int simHttpUpdates, simHttpUpdateFlashed;
extern int simHttpUpdateTimeoutMs; extern bool simHttpUpdateReboot;
extern uint32_t simFreeSketchSpace;
class HTTPUpdate {
  int timeoutMs; bool reboot = true; int follow = HTTPC_DISABLE_FOLLOW_REDIRECTS; int lastError = 0;
 public:
  HTTPUpdate(int httpClientTimeout = 8000) : timeoutMs(httpClientTimeout) {}
  void rebootOnUpdate(bool r) { reboot = r; }
  void setFollowRedirects(int f) { follow = f; }
  t_httpUpdate_return update(HTTPClient& http, const String& = String("")) {
    simHttpUpdates++; simHttpUpdateTimeoutMs = timeoutMs; simHttpUpdateReboot = reboot;
    http.useHTTP10(true); http.setTimeout((uint16_t)timeoutMs); http.setFollowRedirects(follow);
    http.addHeader("x-ESP32-sketch-md5", ESP.getSketchMD5());   // core: always sent
    const char* keys[] = {"x-MD5"};
    http.collectHeaders(keys, 1);
    int code = http.GET();
    int len = http.getSize();
    String md5 = http.header("x-MD5");
    t_httpUpdate_return ret = HTTP_UPDATE_FAILED;
    if (code <= 0) lastError = code;
    else if (code == 200) {
      if (len <= 0) lastError = HTTP_UE_SERVER_NOT_REPORT_SIZE;
      else if ((uint32_t)len > simFreeSketchSpace) lastError = HTTP_UE_TOO_LESS_SPACE;
      else if (simHttpAnswer.firstByte != 0xE9) lastError = HTTP_UE_BIN_VERIFY_HEADER_FAILED;
      else if (md5.length() && md5.length() != 32) lastError = HTTP_UE_SERVER_FAULTY_MD5;
      else if (md5.length() && simHttpAnswer.flashMd5Mismatch) lastError = UPDATE_ERROR_MD5;
      else { lastError = 0; ret = HTTP_UPDATE_OK; simHttpUpdateFlashed++; }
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
      default: return String("HTTP error: ") + HTTPClient::errorToString(lastError);
    }
  }
};
