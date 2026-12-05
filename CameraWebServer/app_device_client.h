#ifndef APP_DEVICE_CLIENT_H
#define APP_DEVICE_CLIENT_H

#include <time.h>

// Connexion WSS sortante vers l'API (audit C4, H1, H4, H5) :
// - authentifiée par le secret propre à cette caméra ;
// - certificat du serveur vérifié avec les autorités racines embarquées ;
// - la caméra ne diffuse que sur demande de l'API (un spectateur autorisé regarde).
namespace DeviceClient {

// À appeler une fois l'heure valide (nécessaire pour vérifier le certificat TLS).
void begin();

// À appeler à chaque tour de loop() : réseau, envoi des images, alertes en attente.
void loop();

bool isConnected();

// Thread-safe : peut être appelé depuis la tâche SD. L'alerte est envoyée par loop().
void queueMotion(time_t timestamp);

}  // namespace DeviceClient

#endif  // APP_DEVICE_CLIENT_H
