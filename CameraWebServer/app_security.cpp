#include "app_security.h"

bool constantTimeEquals(const char *a, const char *b) {
  if (a == nullptr || b == nullptr) return false;
  const size_t lenA = strlen(a);
  const size_t lenB = strlen(b);
  // On parcourt toujours la longueur de la référence (b) pour ne pas révéler sa taille.
  uint8_t diff = (uint8_t)(lenA ^ lenB);
  for (size_t i = 0; i < lenB; i++) {
    const uint8_t ca = i < lenA ? (uint8_t)a[i] : 0;
    diff |= ca ^ (uint8_t)b[i];
  }
  return diff == 0;
}

String htmlEscape(const String &input) {
  String out;
  out.reserve(input.length() + 16);
  for (size_t i = 0; i < input.length(); i++) {
    const char c = input[i];
    switch (c) {
      case '&': out += F("&amp;"); break;
      case '<': out += F("&lt;"); break;
      case '>': out += F("&gt;"); break;
      case '"': out += F("&quot;"); break;
      case '\'': out += F("&#39;"); break;
      default: out += c;
    }
  }
  return out;
}
