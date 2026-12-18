#ifndef APP_WIFI_PORTAL_H
#define APP_WIFI_PORTAL_H

#include <Arduino.h>

// Portail de configuration (dernier recours, pour une box sans bouton WPS) : point d'accès « ESP32-CAM-XXXXXX » protégé par le mot de passe
// propre à cette caméra (NVS, ap_password) ; la page propose la liste des réseaux visibles.
// Sans visite pendant AP_TIMEOUT_MS, la caméra redémarre pour retenter son Wi-Fi puis le WPS. Rien ne démarre si la caméra
// n'a pas été préparée (pas de point d'accès ouvert).
void startConfigAP();

void stopConfigAP();

// Nom du point d'accès de configuration : « ESP32-CAM- » + 6 derniers caractères de l'adresse MAC.
String configApName();

#endif  // APP_WIFI_PORTAL_H
