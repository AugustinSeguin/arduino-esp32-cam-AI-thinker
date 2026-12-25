#include "app_camera.h"
#include <Arduino.h>
#include "app_log.h"
#include "board_config.h"

static SemaphoreHandle_t s_cameraLock = nullptr;

static void pulsePin(int pin, int activeLevel, uint32_t ms) {
  if (pin < 0) return;
  pinMode(pin, OUTPUT);
  digitalWrite(pin, activeLevel);
  delay(ms);
  digitalWrite(pin, !activeLevel);
  delay(ms);
}

bool cameraInit() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_QVGA;
  config.jpeg_quality = 12;
  config.fb_count = psramFound() ? 2 : 1;
  config.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  if (PWDN_GPIO_NUM >= 0) {
    pinMode(PWDN_GPIO_NUM, OUTPUT);
    digitalWrite(PWDN_GPIO_NUM, LOW);
  }

  const uint32_t xclkFrequencies[] = {20000000U, 10000000U, 8000000U};
  esp_err_t err = ESP_FAIL;
  for (uint32_t frequency : xclkFrequencies) {
    config.xclk_freq_hz = frequency;
    err = esp_camera_init(&config);
    if (err == ESP_OK) break;
    LOGF("Init caméra échouée (XCLK=%u) : 0x%x", (unsigned)frequency, err);
    pulsePin(RESET_GPIO_NUM, LOW, 10);
    pulsePin(PWDN_GPIO_NUM, HIGH, 10);
    delay(200);
  }
  if (err != ESP_OK) return false;

  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor && sensor->id.PID == OV3660_PID) {
    sensor->set_vflip(sensor, 1);
    sensor->set_brightness(sensor, 1);
    sensor->set_saturation(sensor, -2);
  }

  s_cameraLock = xSemaphoreCreateMutex();
  return s_cameraLock != nullptr;
}

bool cameraWithSensor(const std::function<void(sensor_t *sensor)> &use, uint32_t timeoutMs) {
  if (!s_cameraLock || xSemaphoreTake(s_cameraLock, pdMS_TO_TICKS(timeoutMs)) != pdTRUE) return false;
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor) use(sensor);
  xSemaphoreGive(s_cameraLock);
  return sensor != nullptr;
}

bool cameraWithFrame(const std::function<void(camera_fb_t *frame)> &use, uint32_t timeoutMs) {
  if (!s_cameraLock || xSemaphoreTake(s_cameraLock, pdMS_TO_TICKS(timeoutMs)) != pdTRUE) return false;

  camera_fb_t *frame = esp_camera_fb_get();
  const bool ok = frame != nullptr && frame->format == PIXFORMAT_JPEG;
  if (ok) use(frame);
  if (frame) esp_camera_fb_return(frame);

  xSemaphoreGive(s_cameraLock);
  return ok;
}
