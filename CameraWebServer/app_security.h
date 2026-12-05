#ifndef APP_SECURITY_H
#define APP_SECURITY_H

#include <Arduino.h>

// Comparaison en temps constant (audit L1) : la durée ne dépend pas de la position
// du premier octet différent.
bool constantTimeEquals(const char *a, const char *b);

// Échappe une chaîne avant de l'insérer dans du HTML (audit H6 : XSS du portail).
String htmlEscape(const String &input);

#endif  // APP_SECURITY_H
