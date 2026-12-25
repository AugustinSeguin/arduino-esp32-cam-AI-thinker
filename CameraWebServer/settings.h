#ifndef SETTINGS_H
#define SETTINGS_H

// Réglages COMMUNS à toutes les caméras (versionnés).
// Ce qui est propre à UNE caméra (identité, secret, mot de passe d'AP, Wi-Fi du foyer) est dans
// sa NVS, écrit par tools/prepare_camera.py : le même firmware sert à toutes les caméras.

#define FIRMWARE_VERSION "2.5.0"

// --- Débogage -----------------------------------------------------------------
// Les trois options ci-dessous peuvent aussi être forcées à la compilation (-DDEBUG_MODE=1…).
// 1 = journaux sur le port série (115200 bauds). Toujours 0 pour une caméra livrée.
#ifndef DEBUG_MODE
#define DEBUG_MODE 0
#endif
// 1 = serveur HTTP local /stream et /capture (en-tête X-Device-Secret). 0 en production.
#ifndef ENABLE_LOCAL_HTTP
#define ENABLE_LOCAL_HTTP 0
#endif

// DÉVELOPPEMENT UNIQUEMENT (env PlatformIO « esp32cam-lan ») : 1 = la caméra peut joindre une API locale
// en WebSocket non chiffré, et SEULEMENT si api_host est une adresse IP privée (10.x, 172.16-31.x, 192.168.x).
// Toute autre adresse reste en TLS. Toujours 0 pour une caméra livrée.
#ifndef API_PLAINTEXT_LAN
#define API_PLAINTEXT_LAN 0
#endif

// --- Connexion à l'API ----------------------------------------------------------
#define DEFAULT_API_HOST "api.mycam.cleanascode.fr"  // remplaçable par caméra (clé NVS api_host)
#define DEFAULT_API_PORT 443
#define API_DEVICE_PATH "/devices/connect"
#define API_RECONNECT_INTERVAL_MS 5000UL
#define API_HEARTBEAT_INTERVAL_MS 60000UL
#define STREAM_FRAME_INTERVAL_MS 100UL  // ~10 images/s au maximum

// --- Wi-Fi ------------------------------------------------------------------------
#define WIFI_CONNECT_TIMEOUT_MS 30000UL
// --- Réglage jour / nuit automatique (app_day_night) -------------------------------
// 0 pour garder toujours le réglage « jour ». Gains en seizièmes (16 = 1x) : passage en nuit quand le
// gain atteint ~7x (plafond « jour » : 8x), retour au jour quand il retombe sous 2x. Pour calibrer,
// DEBUG_MODE 1 : le journal série affiche le gain mesuré à chaque vérification.
#ifndef DAY_NIGHT_AUTO
#define DAY_NIGHT_AUTO 1
#endif
#define DAY_NIGHT_CHECK_INTERVAL_MS 5000UL
#define DAY_NIGHT_CONFIRMATIONS 6  // 6 mesures concordantes × 5 s = 30 s avant de basculer
#define NIGHT_GAIN_THRESHOLD_X16 112
#define DAY_GAIN_THRESHOLD_X16 32

// Sans Wi-Fi utilisable au démarrage : fenêtre pendant laquelle la caméra attend un appui sur le
// bouton WPS de la box (même durée que la fenêtre WPS des box), puis portail de configuration.
#define WPS_WINDOW_MS (2UL * 60UL * 1000UL)
// Portail sans visite : redémarrage pour retenter le Wi-Fi enregistré puis le WPS
#define AP_TIMEOUT_MS (10UL * 60UL * 1000UL)
// LED rouge de la carte AI-Thinker (active à l'état bas) ; -1 pour ne pas l'utiliser
#ifndef STATUS_LED_GPIO
#define STATUS_LED_GPIO 33
#endif
#define NTP_RETRY_INTERVAL_MS 30000UL

// --- Photos sur la carte SD ------------------------------------------------------
#define SAVE_INTERVAL_SECONDS 5
#define SD_STORAGE_LIMIT_BYTES (6ULL * 1024ULL * 1024ULL * 1024ULL)
// 1 = photos chiffrées (AES-256-GCM), lisibles avec tools/decrypt_photos.py
#ifndef ENCRYPT_SD_PHOTOS
#define ENCRYPT_SD_PHOTOS 0
#endif

// --- Détection de mouvement -------------------------------------------------------
#define MOTION_NOTIFY_COOLDOWN_MS 10000UL
#define MOTION_SIZE_DIFF_PERCENT 3
#define MOTION_CONTENT_DIFF_PERCENT 8.0f

#endif  // SETTINGS_H
