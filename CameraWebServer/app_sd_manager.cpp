#include "app_sd_manager.h"

#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#else
#include <esp_system.h>
#endif
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>

#include "app_camera.h"
#include "app_log.h"
#include "config.h"

namespace {

constexpr const char *PHOTOS_DIR = "/photos";
constexpr uint64_t STORAGE_LIMIT_BYTES = 6ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr uint32_t MOTION_NOTIFY_COOLDOWN_MS = 10000;
constexpr uint32_t LOOP_DELAY_MS = 500;
constexpr int MOTION_SIZE_DIFF_PERCENT = 3;
constexpr float MOTION_CONTENT_DIFF_PERCENT = 8.0f;
constexpr size_t MOTION_SAMPLE_BYTES = 200;

struct SaverConfig {
  uint32_t intervalSeconds;
  MotionCallback onMotion;
};

TaskHandle_t s_task = nullptr;
bool s_mounted = false;
uint64_t s_usedBytes = 0;  // comptage incrémental : plus de parcours complet à chaque cycle

// ---------------------------------------------------------------------------
// Stockage

bool ensureMounted() {
  if (s_mounted) return true;
  if (!SD_MMC.begin()) return false;  // une seule fois, plus à chaque cycle
  if (!SD_MMC.exists(PHOTOS_DIR)) SD_MMC.mkdir(PHOTOS_DIR);

  s_usedBytes = 0;
  File root = SD_MMC.open(PHOTOS_DIR);
  for (File file = root.openNextFile(); file; file = root.openNextFile()) {
    if (!file.isDirectory()) s_usedBytes += file.size();
    file.close();
  }
  root.close();
  s_mounted = true;
  LOGF("Carte SD montée, %llu octets de photos", (unsigned long long)s_usedBytes);
  return true;
}

// Les noms sont horodatés (AAAA-MM-JJ_HH-MM-SS) : l'ordre alphabétique est l'ordre chronologique.
bool removeOldestPhoto() {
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
  s_usedBytes = s_usedBytes > oldestSize ? s_usedBytes - oldestSize : 0;
  return true;
}

void enforceStorageLimit() {
  while (s_usedBytes > STORAGE_LIMIT_BYTES && removeOldestPhoto()) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

String buildPhotoPath(const char *extension) {
  char name[48];
  const time_t now = time(nullptr);
  if (now > 1000000000) {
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

// ---------------------------------------------------------------------------
// Chiffrement optionnel des photos (audit M4)
// Format : "MCE1" | IV (12 octets) | données chiffrées | tag GCM (16 octets)
// Clé : SHA-256("mycam-sd-v1" || DEVICE_SECRET). Déchiffrement : tools/decrypt_photos.py

#if ENCRYPT_SD_PHOTOS
void derivePhotoKey(uint8_t key[32]) {
  static const char label[] = "mycam-sd-v1";
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  mbedtls_sha256_update(&sha, (const uint8_t *)label, strlen(label));
  mbedtls_sha256_update(&sha, (const uint8_t *)DEVICE_SECRET, strlen(DEVICE_SECRET));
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

  if (ok) {
    ok = file.write((const uint8_t *)"MCE1", 4) == 4 && file.write(iv, sizeof(iv)) == sizeof(iv) &&
         file.write(cipher, length) == length && file.write(tag, sizeof(tag)) == sizeof(tag);
  }
  free(cipher);
  return ok;
}
#endif

void savePhoto(const camera_fb_t *frame) {
#if ENCRYPT_SD_PHOTOS
  const String path = buildPhotoPath(".jpg.enc");
#else
  const String path = buildPhotoPath(".jpg");
#endif
  File file = SD_MMC.open(path, FILE_WRITE);
  if (!file) {
    LOGF("Écriture impossible sur la carte SD");
    SD_MMC.end();
    s_mounted = false;  // carte retirée ? on remontera au prochain cycle
    return;
  }

#if ENCRYPT_SD_PHOTOS
  const bool ok = writeEncrypted(file, frame->buf, frame->len);
#else
  const bool ok = file.write(frame->buf, frame->len) == frame->len;
#endif
  const size_t written = file.size();
  file.close();
  if (ok) s_usedBytes += written;
}

// ---------------------------------------------------------------------------
// Détection de mouvement (algorithme d'origine, inchangé)

struct MotionDetector {
  uint8_t sample[MOTION_SAMPLE_BYTES] = {};
  size_t previousLength = 0;
  bool hasBaseline = false;

  bool update(const camera_fb_t *frame) {
    bool motion = false;
    if (hasBaseline && frame->len > MOTION_SAMPLE_BYTES && previousLength > 0) {
      const int sizeDiff = abs((int)frame->len - (int)previousLength);
      const int sizeDiffPercent = 100 * sizeDiff / (int)previousLength;
      size_t changed = 0;
      for (size_t i = 0; i < MOTION_SAMPLE_BYTES; i++) {
        if (frame->buf[i] != sample[i]) changed++;
      }
      const float contentDiffPercent = 100.0f * changed / MOTION_SAMPLE_BYTES;
      motion = sizeDiffPercent > MOTION_SIZE_DIFF_PERCENT || contentDiffPercent > MOTION_CONTENT_DIFF_PERCENT;
    }
    memcpy(sample, frame->buf, frame->len < MOTION_SAMPLE_BYTES ? frame->len : MOTION_SAMPLE_BYTES);
    previousLength = frame->len;
    hasBaseline = true;
    return motion;
  }
};

void imageSaverTask(void *arg) {
  const SaverConfig config = *static_cast<SaverConfig *>(arg);
  delete static_cast<SaverConfig *>(arg);

  MotionDetector detector;
  uint32_t lastPeriodicSave = 0;
  uint32_t lastMotionNotify = 0;

  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(LOOP_DELAY_MS));

    const bool sdReady = ensureMounted();
    if (sdReady) enforceStorageLimit();

    cameraWithFrame([&](camera_fb_t *frame) {
      const bool motion = detector.update(frame);
      const uint32_t now = millis();

      if (motion && now - lastMotionNotify >= MOTION_NOTIFY_COOLDOWN_MS) {
        lastMotionNotify = now;
        if (config.onMotion) config.onMotion(time(nullptr));
      }

      if (sdReady && (motion || now - lastPeriodicSave >= config.intervalSeconds * 1000UL)) {
        savePhoto(frame);
        lastPeriodicSave = now;
      }
    });
  }
}

}  // namespace

void startImageSaverTask(uint32_t intervalSeconds, MotionCallback onMotion) {
  if (s_task) return;
  auto *config = new SaverConfig{intervalSeconds == 0 ? 5 : intervalSeconds, onMotion};
  xTaskCreatePinnedToCore(imageSaverTask, "image_saver", 8192, config, 1, &s_task, 1);
}
