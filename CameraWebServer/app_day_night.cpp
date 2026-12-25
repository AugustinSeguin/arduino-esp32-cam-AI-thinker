#include "app_day_night.h"

#include <Arduino.h>

#include "app_camera.h"
#include "app_log.h"
#include "settings.h"

namespace {

// Registre GAIN de l'OV2640 (banque capteur) : gain = (b7+1)(b6+1)(b5+1)(b4+1)(1 + b[3:0]/16).
constexpr int OV2640_BANK_SENSOR = 0x100;
constexpr int OV2640_REG_GAIN = 0x00;

struct Profile {
  gainceiling_t gainCeiling;
  int aeLevel;
  int brightness;
  bool aecDsp;
};

// Jour : réglages d'usine du pilote (gain plafonné à 8x). Nuit : gain jusqu'à 128x, pose longue
// (« AEC DSP »), exposition et luminosité relevées. Le prix : moins d'images par seconde et plus de bruit.
constexpr Profile DAY = {GAINCEILING_8X, 0, 0, false};
constexpr Profile NIGHT = {GAINCEILING_128X, 2, 1, true};

bool night = false;
uint8_t agreeingSamples = 0;
uint32_t lastCheck = 0;

// Gain actuel du capteur en seizièmes (16 = 1x), ou -1 si illisible.
int readGainX16(sensor_t *sensor) {
  const int reg = sensor->get_reg(sensor, OV2640_BANK_SENSOR | OV2640_REG_GAIN, 0xFF);
  if (reg < 0) return -1;
  int gain = 16 + (reg & 0x0F);
  for (int bit = 4; bit <= 7; ++bit) {
    if (reg & (1 << bit)) gain *= 2;
  }
  return gain;
}

void apply(sensor_t *sensor, const Profile &profile) {
  sensor->set_gainceiling(sensor, profile.gainCeiling);
  sensor->set_ae_level(sensor, profile.aeLevel);
  sensor->set_brightness(sensor, profile.brightness);
  sensor->set_aec2(sensor, profile.aecDsp ? 1 : 0);
}

}  // namespace

namespace DayNight {

bool update() {
#if DAY_NIGHT_AUTO
  const uint32_t now = millis();
  if (now - lastCheck < DAY_NIGHT_CHECK_INTERVAL_MS) return false;
  lastCheck = now;

  bool switched = false;
  cameraWithSensor([&](sensor_t *sensor) {
    if (sensor->id.PID != OV2640_PID) return;  // seuils calibrés pour l'OV2640 uniquement
    const int gainX16 = readGainX16(sensor);
    if (gainX16 < 0) return;

    // En jour, on cherche le gain au plafond ; en nuit, un gain revenu très bas.
    const bool wantsSwitch = night ? gainX16 <= DAY_GAIN_THRESHOLD_X16 : gainX16 >= NIGHT_GAIN_THRESHOLD_X16;
    agreeingSamples = wantsSwitch ? agreeingSamples + 1 : 0;
    LOGF("Lumière : gain %d.%02dx, mode %s (%u/%u)", gainX16 / 16, (gainX16 % 16) * 100 / 16, night ? "nuit" : "jour",
         (unsigned)agreeingSamples, (unsigned)DAY_NIGHT_CONFIRMATIONS);
    if (agreeingSamples < DAY_NIGHT_CONFIRMATIONS) return;

    night = !night;
    agreeingSamples = 0;
    apply(sensor, night ? NIGHT : DAY);
    switched = true;
    LOGF("Réglage %s activé", night ? "nuit" : "jour");
  });
  return switched;
#else
  return false;
#endif
}

bool isNight() { return night; }

}  // namespace DayNight
