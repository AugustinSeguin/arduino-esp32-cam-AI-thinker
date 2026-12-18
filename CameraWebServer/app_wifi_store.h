#ifndef APP_WIFI_STORE_H
#define APP_WIFI_STORE_H

#include <Arduino.h>

// Wi-Fi du foyer, stocké en NVS (namespace « wifi_cfg »), protégé par le chiffrement de la flash
// et du NVS une fois activés (cf. SECURITY_README.md — audit M3). Alimenté par prepare_camera.py,
// le bouton WPS de la box ou le portail de configuration.
namespace WifiStore {

// true si un Wi-Fi est enregistré.
bool load(String &outSsid, String &outPassword);

void save(const String &ssid, const String &password);

}  // namespace WifiStore

#endif  // APP_WIFI_STORE_H
