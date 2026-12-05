#ifndef APP_SURVEILLANCE_H
#define APP_SURVEILLANCE_H

#include <time.h>

typedef void (*MotionCallback)(time_t timestamp);

// Tâche de fond : analyse une image toutes les 500 ms, enregistre une photo toutes les
// SAVE_INTERVAL_SECONDS et à chaque mouvement, et appelle `onMotion` (au plus une fois
// par MOTION_NOTIFY_COOLDOWN_MS). Fonctionne sans Internet ni heure réseau.
void startSurveillanceTask(MotionCallback onMotion);

#endif  // APP_SURVEILLANCE_H
