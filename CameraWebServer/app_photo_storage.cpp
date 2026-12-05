#include "app_photo_storage.h"

#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#else
#include <esp_system.h>
#endif

#include "app_log.h"
#include "app_identity.h"
#include "settings.h"

namespace PhotoStorage {

namespace {

constexpr const char *PHOTOS_DIR = "/photos";
constexpr time_t VALID_TIME_THRESHOLD = 1700000000;

bool mounted = false;
uint64_t usedBytes = 0;  // comptage incrémental : pas de parcours complet à chaque photo

uint64_t measureUsage() {
  uint64_t total = 0;
  File root = SD_MMC.open(PHOTOS_DIR);
  for (File file = root.openNextFile(); file; file = root.openNextFile()) {
    if (!file.isDirectory()) total += file.size();
    file.close();
  }
  root.close();
  return total;
}

// Les noms horodatés se trient comme les dates : le plus petit est le plus ancien.
bool removeOldest() {
  File root = SD_MMC.open(PHOTOS_DIR);
  if (!root) return false;

  String oldest;
  size_t oldestSize = 0;
  for (File file = root.openNextFile(); file; file = root.openNextFile()) {
    const String name = file.name();
    if (!file.isDirectory() && (oldest.isEmpty() || name < oldest)) {
      oldest = name;
      oldestSize = file.size();
    }
    file.close();
  }
  root.close();
  if (oldest.isEmpty()) return false;

  // file.name() ne renvoie que le nom de fichier sur les cores récents : chemin complet requis.
  const String path = oldest.startsWith("/") ? oldest : String(PHOTOS_DIR) + "/" + oldest;
  if (!SD_MMC.remove(path)) return false;
  usedBytes = usedBytes > oldestSize ? usedBytes - oldestSize : 0;
  return true;
}

String uniquePath(const char *extension) {
  char name[32];
  const time_t now = time(nullptr);
  if (now > VALID_TIME_THRESHOLD) {
    struct tm local;
    localtime_r(&now, &local);
    strftime(name, sizeof(name), "%Y-%m-%d_%H-%M-%S", &local);
  } else {
    snprintf(name, sizeof(name), "up%010lu", (unsigned long)(millis() / 1000UL));
  }

  String path = String(PHOTOS_DIR) + "/" + name + extension;
  for (int suffix = 1; SD_MMC.exists(path); suffix++) {
    path = String(PHOTOS_DIR) + "/" + name + "_" + suffix + extension;
  }
  return path;
}

#if ENCRYPT_SD_PHOTOS
// Format : "MCE1" | IV (12 octets) | données chiffrées | tag GCM (16 octets)
// Clé : SHA-256("mycam-sd-v1" || secret de la caméra)
void derivePhotoKey(uint8_t key[32]) {
  static const char label[] = "mycam-sd-v1";
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  mbedtls_sha256_update(&sha, (const uint8_t *)label, strlen(label));
  const String &secret = Identity::get().deviceSecret;
  mbedtls_sha256_update(&sha, (const uint8_t *)secret.c_str(), secret.length());
  mbedtls_sha256_finish(&sha, key);
  mbedtls_sha256_free(&sha);
}

bool writeEncrypted(File &file, const uint8_t *data, size_t length) {
  uint8_t key[32];
  uint8_t iv[12];
  uint8_t tag[16];
  derivePhotoKey(key);
  esp_fill_random(iv, sizeof(iv));

  uint8_t *cipher = (uint8_t *)ps_malloc(length);
  if (!cipher) cipher = (uint8_t *)malloc(length);
  if (!cipher) return false;

  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  bool ok = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, length, iv, sizeof(iv), nullptr, 0, data, cipher,
                                      sizeof(tag), tag) == 0;
  mbedtls_gcm_free(&gcm);
  memset(key, 0, sizeof(key));

  ok = ok && file.write((const uint8_t *)"MCE1", 4) == 4 && file.write(iv, sizeof(iv)) == sizeof(iv) &&
       file.write(cipher, length) == length && file.write(tag, sizeof(tag)) == sizeof(tag);
  free(cipher);
  return ok;
}
#endif

}  // namespace

bool ensureReady() {
  if (mounted) return true;
  if (!SD_MMC.begin()) return false;
  if (!SD_MMC.exists(PHOTOS_DIR)) SD_MMC.mkdir(PHOTOS_DIR);
  usedBytes = measureUsage();
  mounted = true;
  LOGF("Carte SD montée, %llu octets de photos", (unsigned long long)usedBytes);
  return true;
}

void enforceLimit() {
  while (usedBytes > SD_STORAGE_LIMIT_BYTES && removeOldest()) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

bool save(const camera_fb_t *frame) {
#if ENCRYPT_SD_PHOTOS
  File file = SD_MMC.open(uniquePath(".jpg.enc"), FILE_WRITE);
#else
  File file = SD_MMC.open(uniquePath(".jpg"), FILE_WRITE);
#endif
  if (!file) {
    LOGF("Écriture impossible sur la carte SD");
    SD_MMC.end();
    mounted = false;  // carte retirée ? remontage au prochain appel
    return false;
  }

#if ENCRYPT_SD_PHOTOS
  const bool ok = writeEncrypted(file, frame->buf, frame->len);
#else
  const bool ok = file.write(frame->buf, frame->len) == frame->len;
#endif
  usedBytes += file.size();
  file.close();
  return ok;
}

}  // namespace PhotoStorage
