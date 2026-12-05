#ifndef APP_START_AP_MODE_H
#define APP_START_AP_MODE_H

#include <Arduino.h>

// Identifiants Wi-Fi du foyer, stockés en NVS (protégés par le chiffrement de la flash
// et du NVS une fois activés, cf. SECURITY_README.md — audit M3).
bool loadSavedWiFi(String &outSsid, String &outPassword);

// Portail de configuration : point d'accès « ESP32-CAM-XXXXXX » protégé par le mot de passe
// propre à cette caméra (AP_PASSWORD). Si des identifiants existent déjà (coupure de la box
// au démarrage), la caméra redémarre au bout de AP_TIMEOUT_MS pour retenter sa connexion.
void startConfigAP();

void stopConfigAP();

#endif  // APP_START_AP_MODE_H
