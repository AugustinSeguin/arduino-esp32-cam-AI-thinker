#ifndef APP_WIFI_PORTAL_H
#define APP_WIFI_PORTAL_H

#include <Arduino.h>

// Identifiants Wi-Fi du foyer, stockés en NVS (protégés par le chiffrement de la flash
// et du NVS une fois activés, cf. SECURITY_README.md — audit M3).
bool loadSavedWiFi(String &outSsid, String &outPassword);

// Portail de configuration : point d'accès « ESP32-CAM-XXXXXX » protégé par le mot de passe
// propre à cette caméra (NVS, ap_password) ; la page propose la liste des réseaux visibles.
// Si un Wi-Fi est déjà enregistré (box encore éteinte après une coupure de courant), la caméra
// redémarre au bout de AP_TIMEOUT_MS pour retenter sa connexion. Rien ne démarre si la caméra
// n'a pas été préparée (pas de point d'accès ouvert).
void startConfigAP();

void stopConfigAP();

// Nom du point d'accès de configuration : « ESP32-CAM- » + 6 derniers caractères de l'adresse MAC.
String configApName();

#endif  // APP_WIFI_PORTAL_H
