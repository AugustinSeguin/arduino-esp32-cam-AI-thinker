#include "app_wps.h"

#include <WiFi.h>
#include <esp_wps.h>
#include <string.h>

#include "app_log.h"
#include "app_wifi_store.h"
#include "settings.h"

namespace {

// Évènements reçus de la tâche Wi-Fi ; traités dans la boucle de connect() (jamais dans le rappel).
enum class WpsEvent : uint8_t { None, Success, Retry };
volatile WpsEvent pendingEvent = WpsEvent::None;

constexpr uint32_t CONNECT_AFTER_WPS_TIMEOUT_MS = 20000;
constexpr uint32_t LED_BLINK_PERIOD_MS = 500;

esp_wps_config_t wpsConfig() {
  esp_wps_config_t config = {};
  config.wps_type = WPS_TYPE_PBC;
  strncpy(config.factory_info.manufacturer, "MyCam", sizeof(config.factory_info.manufacturer) - 1);
  strncpy(config.factory_info.model_number, FIRMWARE_VERSION, sizeof(config.factory_info.model_number) - 1);
  strncpy(config.factory_info.model_name, "ESP32-CAM", sizeof(config.factory_info.model_name) - 1);
  strncpy(config.factory_info.device_name, "Camera MyCam", sizeof(config.factory_info.device_name) - 1);
  return config;
}

void onWpsEvent(arduino_event_id_t event, arduino_event_info_t) {
  switch (event) {
    case ARDUINO_EVENT_WPS_ER_SUCCESS:
      pendingEvent = WpsEvent::Success;
      break;
    case ARDUINO_EVENT_WPS_ER_FAILED:
    case ARDUINO_EVENT_WPS_ER_TIMEOUT:
    case ARDUINO_EVENT_WPS_ER_PBC_OVERLAP:  // deux box en WPS au même moment : on relance
      pendingEvent = WpsEvent::Retry;
      break;
    default:
      break;
  }
}

bool startWps() {
  const esp_wps_config_t config = wpsConfig();
  return esp_wifi_wps_enable(&config) == ESP_OK && esp_wifi_wps_start(0) == ESP_OK;
}

// LED rouge de l'ESP32-CAM (active à l'état bas) : clignote tant que la caméra attend le WPS.
void setLed(bool on) {
#if STATUS_LED_GPIO >= 0
  digitalWrite(STATUS_LED_GPIO, on ? LOW : HIGH);
#else
  (void)on;
#endif
}

bool waitForConnection() {
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_AFTER_WPS_TIMEOUT_MS) delay(250);
  return WiFi.status() == WL_CONNECTED;
}

}  // namespace

namespace Wps {

bool connect(uint32_t windowMs) {
#if STATUS_LED_GPIO >= 0
  pinMode(STATUS_LED_GPIO, OUTPUT);
#endif
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  pendingEvent = WpsEvent::None;
  const wifi_event_id_t handler = WiFi.onEvent(onWpsEvent);

  bool connected = false;
  if (startWps()) {
    LOGF("WPS : appuyez sur le bouton WPS de la box (%lu s)", (unsigned long)(windowMs / 1000));
    const uint32_t start = millis();
    while (!connected && millis() - start < windowMs) {
      setLed((millis() / LED_BLINK_PERIOD_MS) % 2 == 0);
      const WpsEvent event = pendingEvent;
      pendingEvent = WpsEvent::None;
      if (event == WpsEvent::Success) {
        esp_wifi_wps_disable();
        WiFi.begin();  // identifiants reçus par WPS, déjà chargés dans la configuration Wi-Fi
        connected = waitForConnection();
        if (!connected) startWps();  // association refusée : on rouvre la fenêtre
      } else if (event == WpsEvent::Retry) {
        esp_wifi_wps_disable();
        startWps();
      }
      delay(100);
    }
  } else {
    LOGF("WPS indisponible");
  }

  esp_wifi_wps_disable();
  WiFi.removeEvent(handler);
  setLed(false);

  if (connected) {
    WiFi.setAutoReconnect(true);
    WifiStore::save(WiFi.SSID(), WiFi.psk());
    LOGF("Wi-Fi obtenu par WPS et enregistré");
  }
  return connected;
}

}  // namespace Wps
