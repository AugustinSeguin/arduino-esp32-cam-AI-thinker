// MyCam — firmware ESP32-CAM (AI-Thinker)
//
// Démarrage : caméra -> Wi-Fi enregistré, sinon bouton WPS de la box (2 min), sinon portail de
// configuration -> heure NTP
// -> connexion WSS sortante vers l'API. La surveillance locale (photos SD, détection de
// mouvement) tourne dans sa propre tâche, avec ou sans Internet.
//
// Architecture et débogage : docs/ARCHITECTURE.md et docs/DEVELOPPEMENT.md.
// Réglages communs : settings.h. Identité et Wi-Fi de la caméra : NVS (tools/prepare_camera.py).

#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#include "app_camera.h"
#include "app_device_client.h"
#include "app_identity.h"
#include "app_log.h"
#include "app_surveillance.h"
#include "app_wifi_portal.h"
#include "app_wifi_store.h"
#include "app_wps.h"
#include "settings.h"

void startCameraServer();  // app_httpd.cpp (vide si ENABLE_LOCAL_HTTP vaut 0)

// Pas de namespace dans un .ino : le préprocesseur Arduino génère mal leurs prototypes.
static constexpr time_t VALID_TIME_THRESHOLD = 1700000000;  // nov. 2023

static bool portalMode = false;
static uint32_t lastNtpAttemptAt = 0;

static bool hasValidTime() { return time(nullptr) > VALID_TIME_THRESHOLD; }

// Heure exacte indispensable pour vérifier les certificats TLS (dates de validité).
static void startTimeSync() {
  setenv("TZ", "CET-1CEST,M3.5.0/02:00,M10.5.0/03:00", 1);
  tzset();
  esp_sntp_stop();
  esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_setservername(1, "time.cloudflare.com");
  esp_sntp_setservername(2, "time.google.com");
  esp_sntp_init();
  lastNtpAttemptAt = millis();
}

static bool connectToHomeWiFi() {
  String ssid, password;
  if (!WifiStore::load(ssid, password)) return false;

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);  // reconnexion automatique après une coupure de la box
  WiFi.begin(ssid.c_str(), password.c_str());

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_CONNECT_TIMEOUT_MS) {
    delay(250);
  }
  return WiFi.status() == WL_CONNECTED;
}

static void onMotion(time_t timestamp) { DeviceClient::queueMotion(timestamp); }

void setup() {
#if DEBUG_MODE
  Serial.begin(115200);
  Serial.setDebugOutput(true);
#endif
  LOGF("MyCam firmware %s", FIRMWARE_VERSION);
  Identity::load();

  if (!cameraInit()) {
    LOGF("Caméra introuvable, redémarrage dans 10 s");
    delay(10000);
    ESP.restart();
  }

  if (connectToHomeWiFi()) {
    LOGF("Wi-Fi connecté");
    startTimeSync();
  } else if (Wps::connect(WPS_WINDOW_MS)) {
    startTimeSync();
  } else {
    LOGF("Wi-Fi indisponible : portail de configuration");
    portalMode = true;
    startConfigAP();
  }

  startSurveillanceTask(onMotion);
  startCameraServer();
}

void loop() {
  if (portalMode) {
    delay(1000);
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (!hasValidTime()) {
      if (millis() - lastNtpAttemptAt > NTP_RETRY_INTERVAL_MS) startTimeSync();
    } else {
      DeviceClient::begin();  // idempotent
    }
  }

  DeviceClient::loop();
  delay(5);
}
