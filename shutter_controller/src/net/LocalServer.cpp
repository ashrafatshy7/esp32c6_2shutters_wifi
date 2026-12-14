#include "LocalServer.h"

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../core/Log.h"
#include "../core/MainBridge.h"
#include "LocalApi.h"
#include "LocalProtocol.h"
#include "WebUi.h"

namespace sc {
namespace {
constexpr const char* kTag = "http";
constexpr uint32_t kBridgeTimeoutMs = 4000;
constexpr size_t kMaxBody = 2048;
constexpr const char* kJson = "application/json";

LocalServer* self(httpd_req_t* req) { return static_cast<LocalServer*>(req->user_ctx); }

struct WsSend {
  httpd_handle_t hd;
  int fd;
  String frame;
};

void sendWork(void* arg) {
  WsSend* w = static_cast<WsSend*>(arg);
  if (httpd_ws_get_fd_info(w->hd, w->fd) == HTTPD_WS_CLIENT_WEBSOCKET) {
    httpd_ws_frame_t f = {};
    f.type = HTTPD_WS_TYPE_TEXT;
    f.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(w->frame.c_str()));
    f.len = w->frame.length();
    httpd_ws_send_frame_async(w->hd, w->fd, &f);
  }
  delete w;
}

struct WsClose {
  httpd_handle_t hd;
  int fd;
};

void closeWork(void* arg) {
  WsClose* c = static_cast<WsClose*>(arg);
  httpd_sess_trigger_close(c->hd, c->fd);
  delete c;
}

const char* statusText(int status) {
  switch (status) {
    case 200: return "200 OK";
    case 302: return "302 Found";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 409: return "409 Conflict";
    case 413: return "413 Payload Too Large";
    case 429: return "429 Too Many Requests";
    case 503: return "503 Service Unavailable";
    default: return "500 Internal Server Error";
  }
}

}  // namespace

bool LocalServer::begin(MainBridge& bridge, LocalApi& api, WebUi& web) {
  bridge_ = &bridge;
  api_ = &api;
  web_ = &web;

  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 80;
  cfg.max_uri_handlers = 16;  // ours + the provisioning endpoints of AP mode
  cfg.max_open_sockets = 7;
  cfg.lru_purge_enable = true;
  cfg.stack_size = 8192;
  cfg.recv_wait_timeout = 10;
  cfg.send_wait_timeout = 10;
  cfg.open_fn = &LocalServer::onOpen;
  cfg.close_fn = &LocalServer::onClose;
  cfg.global_user_ctx = this;
  if (httpd_start(&handle_, &cfg) != ESP_OK) {
    SC_LOGE(kTag, "Cannot start the HTTP server");
    handle_ = nullptr;
    return false;
  }

  httpd_uri_t uris[] = {
      {"/api/v1/info", HTTP_GET, &LocalServer::onInfo, this, false, false, nullptr},
      {"/api/v1/claim", HTTP_GET, &LocalServer::onClaimGet, this, false, false, nullptr},
      {"/api/v1/claim", HTTP_POST, &LocalServer::onClaimPost, this, false, false, nullptr},
      {"/api/v1/ws", HTTP_GET, &LocalServer::onWs, this, true, false, nullptr},
      {"/", HTTP_GET, &LocalServer::onIndex, this, false, false, nullptr},
      {"/save", HTTP_POST, &LocalServer::onSave, this, false, false, nullptr},
  };
  for (auto& u : uris) httpd_register_uri_handler(handle_, &u);
  httpd_register_err_handler(handle_, HTTPD_404_NOT_FOUND, &LocalServer::onNotFound);
  SC_LOGI(kTag, "HTTP server on port 80");
  return true;
}

esp_err_t LocalServer::answer(httpd_req_t* req, int status, const String& body, const char* type) {
  httpd_resp_set_status(req, statusText(status));
  httpd_resp_set_type(req, type);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, body.c_str(), body.length());
}

bool LocalServer::readBody(httpd_req_t* req, String& out, size_t maxLen) {
  if (req->content_len > maxLen) return false;
  out = "";
  char buf[256];
  size_t left = req->content_len;
  while (left > 0) {
    const int n = httpd_req_recv(req, buf, left < sizeof(buf) ? left : sizeof(buf));
    if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (n <= 0) return false;
    out.concat(buf, n);
    left -= n;
  }
  return true;
}

esp_err_t LocalServer::onInfo(httpd_req_t* req) {
  LocalServer* s = self(req);
  LocalApi* api = s->api_;
  auto job = s->bridge_->call([api](BridgeJob& j) { api->info(j); }, String(), httpd_req_to_sockfd(req),
                              kBridgeTimeoutMs);
  if (!job) return answer(req, 503, "{\"error\":\"busy\"}", kJson);
  return answer(req, job->status, job->out, kJson);
}

esp_err_t LocalServer::onClaimGet(httpd_req_t* req) {
  LocalServer* s = self(req);
  LocalApi* api = s->api_;
  auto job = s->bridge_->call([api](BridgeJob& j) { api->claimChallenge(j); }, String(), httpd_req_to_sockfd(req),
                              kBridgeTimeoutMs);
  if (!job) return answer(req, 503, "{\"error\":\"busy\"}", kJson);
  return answer(req, job->status, job->out, kJson);
}

esp_err_t LocalServer::onClaimPost(httpd_req_t* req) {
  LocalServer* s = self(req);
  String body;
  if (!readBody(req, body, 1024)) return answer(req, 413, "{\"error\":\"too_large\"}", kJson);
  LocalApi* api = s->api_;
  auto job = s->bridge_->call([api](BridgeJob& j) { api->claim(j); }, body, httpd_req_to_sockfd(req), kBridgeTimeoutMs);
  if (!job) return answer(req, 503, "{\"error\":\"busy\"}", kJson);
  return answer(req, job->status, job->out, kJson);
}

esp_err_t LocalServer::onWs(httpd_req_t* req) {
  LocalServer* s = self(req);
  const int fd = httpd_req_to_sockfd(req);
  if (req->method == HTTP_GET) return ESP_OK;  // handshake done by the server

  httpd_ws_frame_t f = {};
  f.type = HTTPD_WS_TYPE_TEXT;
  if (httpd_ws_recv_frame(req, &f, 0) != ESP_OK) return ESP_FAIL;
  if (f.type != HTTPD_WS_TYPE_TEXT) return ESP_OK;  // control frames are handled by the server
  if (f.len == 0 || f.len > proto::kMaxFrame + 64) return ESP_FAIL;  // closes the connection
  char* buf = static_cast<char*>(malloc(f.len + 1));
  if (!buf) return ESP_FAIL;
  f.payload = reinterpret_cast<uint8_t*>(buf);
  if (httpd_ws_recv_frame(req, &f, f.len) != ESP_OK) {
    free(buf);
    return ESP_FAIL;
  }
  buf[f.len] = '\0';
  String in(buf);
  free(buf);

  LocalApi* api = s->api_;
  auto job = s->bridge_->call([api](BridgeJob& j) { api->wsMessage(j); }, in, fd, kBridgeTimeoutMs);
  if (!job) return ESP_FAIL;
  if (job->out.length()) {
    httpd_ws_frame_t r = {};
    r.type = HTTPD_WS_TYPE_TEXT;
    r.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(job->out.c_str()));
    r.len = job->out.length();
    httpd_ws_send_frame(req, &r);
  }
  return job->status == 0 ? ESP_FAIL : ESP_OK;  // status 0: protocol error, drop the client
}

esp_err_t LocalServer::onIndex(httpd_req_t* req) {
  LocalServer* s = self(req);
  WebUi* web = s->web_;
  auto job = s->bridge_->call([web](BridgeJob& j) { web->renderIndex(j); }, String(), httpd_req_to_sockfd(req),
                              kBridgeTimeoutMs);
  if (!job) return answer(req, 503, "Busy, reload the page.", "text/plain; charset=utf-8");
  return answer(req, job->status, job->out, job->status == 200 ? "text/html; charset=utf-8" : "text/plain; charset=utf-8");
}

esp_err_t LocalServer::onSave(httpd_req_t* req) {
  LocalServer* s = self(req);
  String body;
  if (!readBody(req, body, kMaxBody)) return answer(req, 413, "Too large", "text/plain");
  WebUi* web = s->web_;
  auto job = s->bridge_->call([web](BridgeJob& j) { web->save(j); }, body, httpd_req_to_sockfd(req), kBridgeTimeoutMs);
  if (!job) return answer(req, 503, "Busy, try again.", "text/plain; charset=utf-8");
  return answer(req, job->status, job->out, job->status == 200 ? "text/html; charset=utf-8" : "text/plain; charset=utf-8");
}

esp_err_t LocalServer::onNotFound(httpd_req_t* req, httpd_err_code_t) {
  LocalServer* s = static_cast<LocalServer*>(httpd_get_global_user_ctx(req->handle));
  if (s && s->apActive_) {  // AP mode: phones' connectivity checks land on the setup page
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, nullptr, 0);
  }
  httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
  return ESP_FAIL;
}

// TCP keep-alive on every connection: a phone that vanished without closing its
// socket (sleep, out of Wi-Fi) is noticed after about 35 s (20 s idle + 3 probes
// 5 s apart) and its connection and app session are closed.
esp_err_t LocalServer::onOpen(httpd_handle_t, int fd) {
  int on = 1, idle = 20, interval = 5, count = 3;
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
  return ESP_OK;
}

void LocalServer::onClose(httpd_handle_t hd, int fd) {
  LocalServer* s = static_cast<LocalServer*>(httpd_get_global_user_ctx(hd));
  if (s && s->bridge_) {
    LocalApi* api = s->api_;
    s->bridge_->post([api](BridgeJob& j) { api->wsClosed(j.fd); }, fd);
  }
  close(fd);
}

bool LocalServer::sendWs(int fd, const String& frame) {
  if (!handle_) return false;
  WsSend* w = new (std::nothrow) WsSend{handle_, fd, frame};
  if (!w) return false;
  if (httpd_queue_work(handle_, sendWork, w) != ESP_OK) {
    delete w;
    return false;
  }
  return true;
}

void LocalServer::closeSession(int fd) {
  if (!handle_) return;
  WsClose* c = new (std::nothrow) WsClose{handle_, fd};
  if (c && httpd_queue_work(handle_, closeWork, c) != ESP_OK) delete c;
}

}  // namespace sc
