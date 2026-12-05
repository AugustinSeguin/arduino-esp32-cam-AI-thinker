#ifndef APP_SD_MANAGER_H
#define APP_SD_MANAGER_H

#include <stdint.h>
#include <time.h>

typedef void (*MotionCallback)(time_t timestamp);

// Démarre la tâche de fond : photo toutes les `intervalSeconds` secondes, photo
// supplémentaire et appel de `onMotion` en cas de mouvement. Fonctionne aussi sans
// heure réseau (fichiers nommés par durée de fonctionnement).
void startImageSaverTask(uint32_t intervalSeconds, MotionCallback onMotion);

#endif  // APP_SD_MANAGER_H
