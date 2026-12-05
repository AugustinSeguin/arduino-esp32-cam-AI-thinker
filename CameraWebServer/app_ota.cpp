#include "app_ota.h"

#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>

#include "app_log.h"
#include "root_ca.h"
#include "settings.h"

namespace Ota {

namespace {

bool isHexSha256(const char *value) {
  if (value == nullptr || strlen(value) != 64) return false;
  for (size_t i = 0; i < 64; i++) {
    if (!isxdigit((unsigned char)value[i])) return false;
  }
  return true;
}

void toHex(const uint8_t *bytes, size_t length, char *out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < length; i++) {
    out[i * 2] = digits[bytes[i] >> 4];
    out[i * 2 + 1] = digits[bytes[i] & 0x0f];
  }
  out[length * 2] = '\0';
}

}  // namespace

bool installFromUrl(const char *url, const char *expectedSha256Hex) {
  if (url == nullptr || strncmp(url, "https://", 8) != 0 || !isHexSha256(expectedSha256Hex)) {
    LOGF("OTA refusée : paramètres invalides");
    return false;
  }

  WiFiClientSecure client;  // sur la pile : libéré automatiquement (plus de fuite mémoire)
  client.setCACert(ROOT_CA_PEM);

  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, url) || http.GET() != HTTP_CODE_OK) {
    LOGF("OTA : téléchargement impossible");
    http.end();
    return false;
  }

  const int size = http.getSize();
  if (size <= 0 || !Update.begin(size)) {
    LOGF("OTA : taille invalide ou partition OTA absente");
    http.end();
    return false;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);

  auto *stream = http.getStreamPtr();  // NetworkClient* sur le core 3.x
  uint8_t buffer[1024];
  int remaining = size;
  uint32_t lastDataAt = millis();
  while (remaining > 0 && http.connected() && millis() - lastDataAt < 15000) {
    const size_t available = stream->available();
    if (available == 0) {
      delay(1);
      continue;
    }
    const size_t chunk = available < sizeof(buffer) ? available : sizeof(buffer);
    const int read = stream->readBytes(buffer, chunk);
    if (read <= 0) continue;
    mbedtls_sha256_update(&sha, buffer, read);
    if (Update.write(buffer, read) != (size_t)read) break;
    remaining -= read;
    lastDataAt = millis();
  }
  http.end();

  uint8_t digest[32];
  char digestHex[65];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  toHex(digest, sizeof(digest), digestHex);

  if (remaining != 0 || strcasecmp(digestHex, expectedSha256Hex) != 0) {
    LOGF("OTA rejetée : image incomplète ou empreinte SHA-256 différente");
    Update.abort();
    return false;
  }

  if (!Update.end(true)) {
    LOGF("OTA : activation impossible (erreur %u)", Update.getError());
    return false;
  }

  LOGF("OTA installée, redémarrage");
  delay(500);
  ESP.restart();
  return true;
}

}  // namespace Ota
