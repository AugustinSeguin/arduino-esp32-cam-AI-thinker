// Modèle UNIQUEMENT : le vrai config.h est généré par l'API, un par caméra.
//
//   cd mycam-api
//   npm run -s device:provision -- --api-url https://api.mycam.cleanascode.fr > ../iot/CameraWebServer/config.h
//
// Ne jamais commiter config.h (il contient le secret propre à la caméra).
// Les réglages communs sont dans settings.h.
#ifndef CONFIG_H
#define CONFIG_H

#define DEVICE_ID ""      // UUID attribué par l'API
#define DEVICE_SECRET ""  // secret propre à la caméra (seul son HMAC est en base)

#define API_HOST "api.mycam.cleanascode.fr"
#define API_PORT 443

#define AP_PASSWORD ""    // mot de passe du Wi-Fi de configuration (≥ 8 caractères, sur l'étiquette)

#define WIFI_SSID ""
#define WIFI_PASSWORD ""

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
