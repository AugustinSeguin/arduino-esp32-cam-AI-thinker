#ifndef APP_CAMERA_H
#define APP_CAMERA_H

#include <functional>
#include "esp_camera.h"

// Initialise le capteur (résolution fixe QVGA pour le direct et la carte SD).
bool cameraInit();

// Capture une image et la passe au callback sous verrou : le direct et la tâche SD
// ne se marchent plus dessus et ne changent plus la résolution l'un de l'autre.
// Retourne false si la capture a échoué.
bool cameraWithFrame(const std::function<void(camera_fb_t *frame)> &use, uint32_t timeoutMs = 1000);

// Accès aux réglages du capteur sous le même verrou (jamais pendant une capture en cours).
bool cameraWithSensor(const std::function<void(sensor_t *sensor)> &use, uint32_t timeoutMs = 1000);

#endif  // APP_CAMERA_H
