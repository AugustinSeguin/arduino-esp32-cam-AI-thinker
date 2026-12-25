#ifndef APP_MOTION_DETECTOR_H
#define APP_MOTION_DETECTOR_H

#include <stddef.h>
#include <stdint.h>

#include "esp_camera.h"

// Détection de mouvement par comparaison de deux images JPEG successives :
// variation de taille du fichier, ou variation des premiers octets.
//
// Limite connue : méthode approximative (sensible aux variations de lumière). Pour l'améliorer,
// décoder une vignette en niveaux de gris (esp_jpg_decode, échelle 1/8) et comparer les pixels ;
// seule cette classe est à modifier.
class MotionDetector {
 public:
  // Retourne true si l'image diffère suffisamment de la précédente.
  bool update(const camera_fb_t *frame);

  // Oublie l'image de référence (ex. après un changement de réglage jour/nuit, qui change toute l'image).
  void reset() { hasBaseline_ = false; }

 private:
  static constexpr size_t SAMPLE_BYTES = 200;
  uint8_t sample_[SAMPLE_BYTES] = {};
  size_t previousLength_ = 0;
  bool hasBaseline_ = false;
};

#endif  // APP_MOTION_DETECTOR_H
