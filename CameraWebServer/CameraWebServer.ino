// MyCam — firmware ESP32-CAM (AI-Thinker)
//
// Flux : Wi-Fi du foyer -> heure NTP -> connexion WSS sortante authentifiée vers l'API.
// Voir SECURITY_README.md pour le provisioning (config.h) et le durcissement de la carte.

#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#include "app_camera.h"
#include "app_device_client.h"
#include "app_log.h"
#include "app_sd_manager.h"
#include "app_start_ap_mode.h"
#include "config.h"

// config.h est généré par `npm run device:provision` côté API (un fichier par caméra).
#if !defined(DEVICE_ID) || !defined(DEVICE_SECRET) || !defined(API_HOST) || !defined(AP_PASSWORD)
#error "config.h incomplet : régénère-le avec npm run device:provision (voir SECURITY_README.md)"
#endif

void startCameraServer();

// Pas de namespace dans un .ino : le préprocesseur Arduino génère mal leurs prototypes.
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 30000;
static constexpr uint32_t NTP_RETRY_INTERVAL_MS = 30000;
static constexpr time_t VALID_TIME_THRESHOLD = 1700000000;  // nov. 2023

static bool portalMode = false;
static uint32_t lastNtpAttemptAt = 0;

static bool hasValidTime() { return time(nullptr) > VALID_TIME_THRESHOLD; }

static void startTimeSync() {
  // Heure exacte indispensable pour vérifier les certificats TLS (audit H4).
  // Plus de repli HTTP en clair (worldtimeapi) : uniquement NTP.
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
  if (!loadSavedWiFi(ssid, password)) {
    ssid = WIFI_SSID;
    password = WIFI_PASSWORD;
  }
  if (ssid.isEmpty()) return false;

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

  if (!cameraInit()) {
    LOGF("Caméra introuvable, redémarrage dans 10 s");
    delay(10000);
    ESP.restart();
  }

  if (connectToHomeWiFi()) {
    LOGF("Wi-Fi connecté");
    startTimeSync();
  } else {
    LOGF("Wi-Fi indisponible : portail de configuration");
    portalMode = true;
    startConfigAP();
  }

  // Les photos locales fonctionnent même sans Internet ni heure (fichiers nommés par uptime).
  startImageSaverTask(SAVE_INTERVAL, onMotion);
  startCameraServer();  // no-op sauf si ENABLE_LOCAL_HTTP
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
