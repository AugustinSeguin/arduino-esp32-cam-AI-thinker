#ifndef APP_LOG_H
#define APP_LOG_H

#include <Arduino.h>
#include "config.h"

// Journaux conditionnels (audit M5) : rien n'est écrit sur le port série en production.
// Ne jamais journaliser de secret, de SSID ni de mot de passe, même en debug.
#if DEBUG_MODE
#define LOGF(fmt, ...) Serial.printf("[%lu] " fmt "\n", (unsigned long)millis(), ##__VA_ARGS__)
#else
#define LOGF(fmt, ...) \
  do {                 \
  } while (0)
#endif

#endif  // APP_LOG_H
