// Modèle UNIQUEMENT. Le vrai config.h est généré par l'API, un par caméra :
//
//   cd mycam-api && npm run -s device:provision -- --api-url https://api.mycam.cleanascode.fr \
//       > ../iot/CameraWebServer/config.h
//
// Ne jamais commiter config.h (il contient le secret propre à la caméra).
#ifndef CONFIG_H
#define CONFIG_H

#define FIRMWARE_VERSION "2.0.0"

#define DEVICE_ID ""      // UUID attribué par l'API
#define DEVICE_SECRET ""  // secret propre à cette caméra (seul son HMAC est en base)

#define API_HOST "api.mycam.cleanascode.fr"
#define API_PORT 443
#define API_DEVICE_PATH "/devices/connect"

#define WIFI_SSID ""
#define WIFI_PASSWORD ""

#define AP_PASSWORD ""    // propre à chaque caméra, imprimé sur l'étiquette (≥ 8 caractères)
#define AP_TIMEOUT_MS (10UL * 60UL * 1000UL)

#define SAVE_INTERVAL 5
#define ENCRYPT_SD_PHOTOS 0
#define ENABLE_LOCAL_HTTP 0
#define DEBUG_MODE 0

#ifdef MYCAM_DEFINE_ROOT_CA
extern const char ROOT_CA_PEM[] = R"PEM(
-----BEGIN CERTIFICATE-----
(ISRG Root X1 + ISRG Root X2, insérés par device:provision)
-----END CERTIFICATE-----
)PEM";
#else
extern const char ROOT_CA_PEM[];
#endif

#endif  // CONFIG_H
