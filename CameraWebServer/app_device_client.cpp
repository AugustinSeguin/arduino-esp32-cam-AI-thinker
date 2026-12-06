#include "app_device_client.h"

#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <IPAddress.h>
#include <WiFi.h>

#include "app_camera.h"
#include "app_log.h"
#include "app_ota.h"
#include "app_identity.h"
#include "root_ca.h"
#include "settings.h"

namespace DeviceClient {

namespace {


WebSocketsClient webSocket;
bool started = false;
bool streaming = false;
uint32_t lastFrameAt = 0;
uint32_t lastHeartbeatAt = 0;

portMUX_TYPE motionLock = portMUX_INITIALIZER_UNLOCKED;
volatile bool motionPending = false;
volatile time_t motionTimestamp = 0;

// Doit rester valide pendant toute la vie du client (la bibliothèque garde le pointeur).
char authorizationHeader[160];

void sendJson(const JsonDocument &doc) {
  String payload;
  serializeJson(doc, payload);
  webSocket.sendTXT(payload);
}

void sendHello() {
  JsonDocument doc;
  doc["type"] = "hello";
  doc["firmware"] = FIRMWARE_VERSION;
  sendJson(doc);
}

void handleCommand(const uint8_t *payload, size_t length) {
  JsonDocument doc;
  if (deserializeJson(doc, reinterpret_cast<const char *>(payload), length)) return;  // message illisible : ignoré

  const char *type = doc["type"] | "";
  if (strcmp(type, "stream:start") == 0) {
    streaming = true;
  } else if (strcmp(type, "stream:stop") == 0) {
    streaming = false;
  } else if (strcmp(type, "ota") == 0) {
    const char *url = doc["url"] | "";
    const char *sha256 = doc["sha256"] | "";
    streaming = false;
    webSocket.disconnect();
    Ota::installFromUrl(url, sha256);  // redémarre en cas de succès
  }
}

void onEvent(WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      LOGF("API connectée");
      sendHello();
      break;
    case WStype_DISCONNECTED:
      LOGF("API déconnectée");
      streaming = false;
      break;
    case WStype_TEXT:
      handleCommand(payload, length);
      break;
    default:
      break;
  }
}

void sendFrameIfDue() {
  if (!streaming || millis() - lastFrameAt < STREAM_FRAME_INTERVAL_MS) return;
  lastFrameAt = millis();
  cameraWithFrame([](camera_fb_t *frame) { webSocket.sendBIN(frame->buf, frame->len); });
}

void sendPendingMotion() {
  if (!motionPending) return;
  portENTER_CRITICAL(&motionLock);
  const time_t timestamp = motionTimestamp;
  motionPending = false;
  portEXIT_CRITICAL(&motionLock);

  JsonDocument doc;
  doc["type"] = "motion";
  if (timestamp > 1000000000) doc["ts"] = (long long)timestamp;
  sendJson(doc);
}

// Adresse IPv4 privée (RFC 1918) : seule cible autorisée en clair, et seulement dans un build de dev.
[[maybe_unused]] bool isPrivateLanAddress(const String &host) {
  IPAddress ip;
  if (!ip.fromString(host)) return false;
  return ip[0] == 10 || (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) || (ip[0] == 192 && ip[1] == 168);
}

void connectWebSocket(const DeviceIdentity &identity) {
#if API_PLAINTEXT_LAN
  if (isPrivateLanAddress(identity.apiHost)) {
    LOGF("⚠️ Build de dev : API locale %s:%u en clair", identity.apiHost.c_str(), identity.apiPort);
    webSocket.begin(identity.apiHost.c_str(), identity.apiPort, API_DEVICE_PATH);
    return;
  }
#endif
  webSocket.beginSslWithCA(identity.apiHost.c_str(), identity.apiPort, API_DEVICE_PATH, ROOT_CA_PEM, "");
}

void sendHeartbeatIfDue() {
  if (millis() - lastHeartbeatAt < API_HEARTBEAT_INTERVAL_MS) return;
  lastHeartbeatAt = millis();
  JsonDocument doc;
  doc["type"] = "heartbeat";
  sendJson(doc);
}

}  // namespace

void begin() {
  if (started) return;
  const DeviceIdentity &identity = Identity::get();
  if (!identity.isProvisioned()) return;  // caméra non préparée : rien à joindre
  snprintf(authorizationHeader, sizeof(authorizationHeader), "Authorization: Device %s:%s",
           identity.deviceId.c_str(), identity.deviceSecret.c_str());

  connectWebSocket(identity);
  webSocket.setExtraHeaders(authorizationHeader);
  webSocket.onEvent(onEvent);
  webSocket.setReconnectInterval(API_RECONNECT_INTERVAL_MS);
  webSocket.enableHeartbeat(15000, 5000, 2);
  started = true;
}

void loop() {
  if (!started) return;
  webSocket.loop();
  if (!webSocket.isConnected()) return;

  sendPendingMotion();
  sendHeartbeatIfDue();
  sendFrameIfDue();
}

bool isConnected() { return started && webSocket.isConnected(); }

void queueMotion(time_t timestamp) {
  portENTER_CRITICAL(&motionLock);
  motionTimestamp = timestamp;
  motionPending = true;
  portEXIT_CRITICAL(&motionLock);
}

}  // namespace DeviceClient
