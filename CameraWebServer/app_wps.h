#ifndef APP_WPS_H
#define APP_WPS_H

#include <stdint.h>

// Connexion par le bouton WPS de la box (mode « push button », sans code).
//
// Utilisée quand la caméra ne connaît pas de Wi-Fi, ou que le sien ne répond plus (box changée) :
// la caméra écoute pendant windowMs, la petite LED rouge clignote ; la personne appuie sur le bouton
// WPS de sa box et la caméra reçoit le Wi-Fi, s'y connecte et l'enregistre (WifiStore).
// Sécurité : la box n'ouvre le WPS que 2 minutes, après un appui physique sur son bouton.
namespace Wps {

// Bloquant (au plus windowMs). true si la caméra est connectée au Wi-Fi obtenu par WPS.
bool connect(uint32_t windowMs);

}  // namespace Wps

#endif  // APP_WPS_H
