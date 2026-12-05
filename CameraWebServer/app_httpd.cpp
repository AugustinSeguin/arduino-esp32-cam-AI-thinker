// Serveur HTTP local (débogage sur le réseau du foyer uniquement).
//
// Audit H5 : désactivé par défaut (ENABLE_LOCAL_HTTP 0). En production le direct passe
// exclusivement par la connexion WSS sortante vers l'API (app_device_client).
// S'il est activé : authentification par le secret de la caméra comparé en temps constant
// (audit L1), plus d'en-tête CORS « * », un seul flux simultané.
#include "app_identity.h"
#include "settings.h"

#if ENABLE_LOCAL_HTTP

#include "app_camera.h"
#include "app_log.h"
#include "app_security.h"
#include "esp_http_server.h"

#define PART_BOUNDARY "mycamlocalframe"
static const char *STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char *STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static httpd_handle_t s_httpd = nullptr;
static volatile bool s_streamBusy = false;

static bool isAuthorized(httpd_req_t *req) {
  char secret[96] = {0};
  const bool ok = httpd_req_get_hdr_value_str(req, "X-Device-Secret", secret, sizeof(secret)) == ESP_OK &&
                  constantTimeEquals(secret, Identity::get().deviceSecret.c_str());
  memset(secret, 0, sizeof(secret));
  if (!ok) {
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_send(req, "Unauthorized", HTTPD_RESP_USE_STRLEN);
  }
  return ok;
}

static esp_err_t captureHandler(httpd_req_t *req) {
  if (!isAuthorized(req)) return ESP_OK;
  esp_err_t result = ESP_FAIL;
  const bool captured = cameraWithFrame([&](camera_fb_t *frame) {
    httpd_resp_set_type(req, "image/jpeg");
    result = httpd_resp_send(req, (const char *)frame->buf, frame->len);
  });
  if (!captured) httpd_resp_send_500(req);
  return result;
}

static esp_err_t streamHandler(httpd_req_t *req) {
  if (!isAuthorized(req)) return ESP_OK;
  if (s_streamBusy) {
    httpd_resp_set_status(req, "429 Too Many Requests");
    return httpd_resp_send(req, "Busy", HTTPD_RESP_USE_STRLEN);
  }

  s_streamBusy = true;
  esp_err_t result = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  char partHeader[64];
  while (result == ESP_OK) {
    const bool captured = cameraWithFrame([&](camera_fb_t *frame) {
      const size_t headerLength = snprintf(partHeader, sizeof(partHeader), STREAM_PART, (unsigned)frame->len);
      result = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
      if (result == ESP_OK) result = httpd_resp_send_chunk(req, partHeader, headerLength);
      if (result == ESP_OK) result = httpd_resp_send_chunk(req, (const char *)frame->buf, frame->len);
    });
    if (!captured) result = ESP_FAIL;
    vTaskDelay(pdMS_TO_TICKS(50));
  }
  s_streamBusy = false;
  return result;
}

void startCameraServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;
  config.max_open_sockets = 3;

  httpd_uri_t captureUri = {.uri = "/capture", .method = HTTP_GET, .handler = captureHandler, .user_ctx = nullptr};
  httpd_uri_t streamUri = {.uri = "/stream", .method = HTTP_GET, .handler = streamHandler, .user_ctx = nullptr};

  if (httpd_start(&s_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(s_httpd, &captureUri);
    httpd_register_uri_handler(s_httpd, &streamUri);
    LOGF("Serveur HTTP local de debug démarré");
  }
}

#else

void startCameraServer() {}

#endif  // ENABLE_LOCAL_HTTP
