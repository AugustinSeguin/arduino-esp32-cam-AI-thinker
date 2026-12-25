#include "app_surveillance.h"

#include <Arduino.h>

#include "app_camera.h"
#include "app_day_night.h"
#include "app_motion_detector.h"
#include "app_photo_storage.h"
#include "settings.h"

namespace {

constexpr uint32_t ANALYSIS_INTERVAL_MS = 500;
constexpr uint32_t TASK_STACK_BYTES = 8192;

TaskHandle_t task = nullptr;

void surveillanceLoop(void *arg) {
  const MotionCallback onMotion = reinterpret_cast<MotionCallback>(arg);
  MotionDetector detector;
  uint32_t lastPeriodicSave = 0;
  uint32_t lastMotionNotify = 0;

  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(ANALYSIS_INTERVAL_MS));

    const bool storageReady = PhotoStorage::ensureReady();
    if (storageReady) PhotoStorage::enforceLimit();
    if (DayNight::update()) detector.reset();  // pas de fausse alerte au changement de réglage

    cameraWithFrame([&](camera_fb_t *frame) {
      const uint32_t now = millis();
      const bool motion = detector.update(frame);

      if (motion && now - lastMotionNotify >= MOTION_NOTIFY_COOLDOWN_MS) {
        lastMotionNotify = now;
        if (onMotion) onMotion(time(nullptr));
      }

      const bool periodicSaveDue = now - lastPeriodicSave >= SAVE_INTERVAL_SECONDS * 1000UL;
      if (storageReady && (motion || periodicSaveDue)) {
        PhotoStorage::save(frame);
        lastPeriodicSave = now;
      }
    });
  }
}

}  // namespace

void startSurveillanceTask(MotionCallback onMotion) {
  if (task) return;
  xTaskCreatePinnedToCore(surveillanceLoop, "surveillance", TASK_STACK_BYTES, reinterpret_cast<void *>(onMotion), 1,
                          &task, 1);
}
