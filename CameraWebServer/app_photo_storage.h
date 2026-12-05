#ifndef APP_PHOTO_STORAGE_H
#define APP_PHOTO_STORAGE_H

#include <stdint.h>

#include "esp_camera.h"

// Photos sur la carte micro-SD (dossier /photos) :
// - noms horodatés AAAA-MM-JJ_HH-MM-SS.jpg (ou upNNNNNNNNNN.jpg sans heure réseau) ;
// - suppression des plus anciennes au-delà de SD_STORAGE_LIMIT_BYTES ;
// - chiffrement AES-256-GCM optionnel (ENCRYPT_SD_PHOTOS, extension .jpg.enc).
// Non thread-safe : à utiliser depuis une seule tâche.
namespace PhotoStorage {

// Monte la carte si nécessaire (une seule fois tant qu'elle reste présente).
bool ensureReady();

// Supprime les photos les plus anciennes tant que la limite est dépassée.
void enforceLimit();

// Enregistre l'image ; en cas d'échec d'écriture la carte sera remontée au prochain appel.
bool save(const camera_fb_t *frame);

}  // namespace PhotoStorage

#endif  // APP_PHOTO_STORAGE_H
