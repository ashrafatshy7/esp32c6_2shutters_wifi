#pragma once
// The device's HTTP server on port 80 (ESP-IDF esp_http_server), shared by:
//   GET  /api/v1/info          public identity (discovery fallback)
//   GET  /api/v1/claim         claim challenge (pairing window only)
//   POST /api/v1/claim         claim: the app proves the setup code, gets its key
//   GET  /api/v1/ws            WebSocket: authenticated control + live state
//   GET  /  , POST /save       setup page (only while AP mode is on)
//   /prov-*, /proto-ver        Espressif provisioning endpoints (AP mode only)
// See docs/PROTOCOL.md.
//
// Handlers run in the server's task. They never touch application state: every
// request is handed to the main loop through MainBridge, which answers it.

#include <Arduino.h>
#include <esp_http_server.h>

#include <atomic>

namespace sc {

class MainBridge;
class LocalApi;
class WebUi;

class LocalServer {
 public:
  bool begin(MainBridge& bridge, LocalApi& api, WebUi& web);
  // For network_prov_scheme_softap_set_httpd_handle().
  void* handlePtr() { return &handle_; }
  bool running() const { return handle_ != nullptr; }
  // Main loop: queue a text frame to one WebSocket client / close it.
  bool sendWs(int fd, const String& frame);
  void closeSession(int fd);
  void setApActive(bool on) { apActive_ = on; }

 private:
  static esp_err_t onInfo(httpd_req_t* req);
  static esp_err_t onClaimGet(httpd_req_t* req);
  static esp_err_t onClaimPost(httpd_req_t* req);
  static esp_err_t onWs(httpd_req_t* req);
  static esp_err_t onIndex(httpd_req_t* req);
  static esp_err_t onSave(httpd_req_t* req);
  static esp_err_t onNotFound(httpd_req_t* req, httpd_err_code_t err);
  static esp_err_t onOpen(httpd_handle_t hd, int fd);
  static void onClose(httpd_handle_t hd, int fd);
  static bool readBody(httpd_req_t* req, String& out, size_t maxLen);
  static esp_err_t answer(httpd_req_t* req, int status, const String& body, const char* type);

  httpd_handle_t handle_ = nullptr;
  MainBridge* bridge_ = nullptr;
  LocalApi* api_ = nullptr;
  WebUi* web_ = nullptr;
  std::atomic<bool> apActive_{false};
};

}  // namespace sc
