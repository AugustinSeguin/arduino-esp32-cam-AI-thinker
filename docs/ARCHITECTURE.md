# Architecture — firmware MyCam

## Vue d'ensemble

```mermaid
flowchart LR
  subgraph ESP32-CAM
    MAIN[CameraWebServer.ino<br/>setup / loop]
    CAMMOD[app_camera<br/>capteur + verrou]
    SURV[app_surveillance<br/>tâche FreeRTOS]
    MOT[app_motion_detector]
    STO[app_photo_storage<br/>carte SD]
    DEV[app_device_client<br/>WSS vers l'API]
    OTA[app_ota]
    WPS[app_wps<br/>bouton WPS de la box]
    PORTAL[app_wifi_portal<br/>AP + portail captif]
    STORE[app_wifi_store<br/>Wi-Fi en NVS]
  end
  MAIN --> CAMMOD
  MAIN --> WPS
  MAIN --> PORTAL
  WPS --> STORE
  PORTAL --> STORE
  MAIN --> SURV
  MAIN --> DEV
  SURV --> CAMMOD
  SURV --> MOT
  SURV --> STO
  SURV -- "queueMotion()" --> DEV
  DEV --> CAMMOD
  DEV --> OTA
  DEV -- "wss://API/devices/connect" --> API[(API MyCam)]
```

## Modules

| Fichier                           | Responsabilité                                                                                                                    |
| --------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| `CameraWebServer.ino`             | séquence de démarrage, boucle principale (connexion API)                                                                          |
| `settings.h`                      | réglages **communs** à toutes les caméras (versionné)                                                                             |
| `root_ca.h`                       | autorités racines Let's Encrypt (publiques) pour vérifier le TLS                                                                  |
| `board_config.h`, `camera_pins.h` | choix de la carte et brochage (fichiers Espressif)                                                                                |
| `app_camera`                      | initialisation du capteur ; `cameraWithFrame()` : capture sous verrou (direct et SD ne se gênent pas)                             |
| `app_device_client`               | client WebSocket TLS : authentification, commandes `stream:start/stop/ota`, envoi des images, alertes, heartbeat                  |
| `app_ota`                         | téléchargement HTTPS, vérification SHA-256, installation, redémarrage                                                             |
| `app_surveillance`                | tâche de fond : analyse d'une image / 500 ms, photo périodique, photo + alerte sur mouvement                                      |
| `app_day_night`                   | réglage automatique jour / nuit du capteur d'après son gain (hystérésis, 30 s de confirmation)                                    |
| `app_motion_detector`             | `MotionDetector::update()` : compare deux JPEG successifs                                                                         |
| `app_photo_storage`               | montage SD, nommage horodaté, purge des plus anciennes, chiffrement AES-GCM optionnel                                             |
| `app_identity`                    | identité de la caméra lue dans la NVS (`Identity::load/get`)                                                                      |
| `app_wifi_store`                  | Wi-Fi du foyer en NVS (`WifiStore::load/save`), partagé par la préparation, le WPS et le portail                                  |
| `app_wps`                         | `Wps::connect()` : fenêtre de 2 min pour le bouton WPS de la box (mode bouton), LED rouge clignotante, Wi-Fi enregistré si succès |
| `app_wifi_portal`                 | dernier recours : point d'accès + portail captif avec liste des réseaux visibles ; identifiants testés avant enregistrement       |
| `app_security`                    | comparaison en temps constant, échappement HTML                                                                                   |
| `app_log.h`                       | macro `LOGF` (active seulement si `DEBUG_MODE 1`)                                                                                 |
| `app_httpd.cpp`                   | serveur HTTP local de debug (compilé seulement si `ENABLE_LOCAL_HTTP 1`)                                                          |

## Exécution

| Contexte                 | Cœur | Ce qui s'y exécute                                                               |
| ------------------------ | ---- | -------------------------------------------------------------------------------- |
| `loop()` (tâche Arduino) | 1    | `DeviceClient::loop()` : réseau, envoi des images, alertes en attente, heartbeat |
| tâche `surveillance`     | 1    | détection, photos SD                                                             |
| tâche `config_portal`    | 1    | DNS + serveur web du portail (mode configuration uniquement)                     |

Concurrence :

- accès au capteur sérialisé par un mutex (`cameraWithFrame`) ;
- la tâche de surveillance ne touche jamais au WebSocket : elle dépose l'alerte (`queueMotion`, section critique)
  et `loop()` l'envoie ;
- `PhotoStorage` n'est utilisé que par la tâche de surveillance.

## Séquence de démarrage

```mermaid
flowchart TD
  A[Démarrage] --> B{Capteur OK ?}
  B -- non --> R[Redémarrage après 10 s]
  B -- oui --> C{Wi-Fi enregistré<br/>et connecté en 30 s ?}
  C -- non --> WPS{Bouton WPS de la box<br/>appuyé dans les 2 min ?}
  WPS -- oui --> E2[Enregistrement NVS] --> N
  WPS -- non --> P[Portail de configuration<br/>AP ESP32-CAM-XXXXXX]
  P -- "Wi-Fi choisi" --> T{Essai de connexion<br/>AP maintenu, 20 s max}
  T -- "échec : mot de passe,<br/>réseau introuvable" --> P
  T -- "connectée" --> E[Enregistrement NVS] --> R2[Redémarrage]
  P -- "10 min sans visite" --> R2
  C -- oui --> N[Synchronisation NTP]
  N --> S[Tâche de surveillance<br/>photos SD + mouvement]
  S --> L{loop : heure valide ?}
  L -- oui --> W[Connexion WSS à l'API<br/>reconnexion auto toutes les 5 s]
  L -- non --> N
```

La surveillance locale démarre dans tous les cas (même sans Internet ni heure : fichiers nommés `upNNNNNNNNNN.jpg`).

## Configuration

| Fichier        | Contenu                                                                                                    | Versionné                    |
| -------------- | ---------------------------------------------------------------------------------------------------------- | ---------------------------- |
| `settings.h`   | version, debug, intervalles, seuils de mouvement, limite SD, options                                       | oui                          |
| NVS `mycam`    | `device_id`, `device_secret`, `ap_password`, `api_host`, `api_port` (écrits par `tools/prepare_camera.py`) | **non** : propre à la caméra |
| NVS `wifi_cfg` | `ssid`, `pass` du foyer (préparation ou portail)                                                           | **non**                      |

## Stockage

- **NVS** (`Preferences`, espace `wifi_cfg`) : SSID et mot de passe du Wi-Fi du foyer.
- **Carte SD** : `/photos/AAAA-MM-JJ_HH-MM-SS.jpg` (ou `.jpg.enc` si chiffrées), limite 6 Go.
- **Partitions** : `min_spiffs.csv` (deux partitions applicatives pour l'OTA).

## Limites connues

- Détection de mouvement approximative (taille et premiers octets du JPEG) : sensible aux changements de lumière.
  Piste : décoder une vignette en niveaux de gris (`esp_jpg_decode`, échelle 1/8) — seul `app_motion_detector` change.
- Wi-Fi 2,4 GHz / WPA2 uniquement.
- Résolution QVGA (320×240) pour le direct comme pour les photos.

## Technologies

| Domaine       | Choix                                                                                                |
| ------------- | ---------------------------------------------------------------------------------------------------- |
| Matériel      | ESP32 (Xtensa double cœur), PSRAM 4 Mo, capteur OV2640/OV3660, lecteur micro-SD                      |
| Framework     | Arduino-ESP32 core 3.x (ESP-IDF 5), FreeRTOS                                                         |
| Bibliothèques | esp32-camera, WebSockets (links2004), ArduinoJson 7, mbedTLS (SHA-256, AES-GCM), Preferences, SD_MMC |
| Build         | PlatformIO (`platformio.ini`) ou IDE Arduino                                                         |

### Vérification du Wi-Fi dans le portail

L'ESP32 n'a qu'une radio : en mode AP+STA, le point d'accès suit le canal de la box dès que la station s'y
connecte, ce qui déconnecte brièvement le téléphone. Le portail démarre donc son point d'accès **sur le canal du
réseau le plus fort** (en général la box) pour éviter ce saut. Le résultat est servi par `/result`, rafraîchie
par un en-tête HTTP `Refresh` (sans JavaScript, compatible avec la mini-fenêtre « portail captif » d'iOS et
d'Android). La raison d'échec vient de l'évènement `ARDUINO_EVENT_WIFI_STA_DISCONNECTED` :
`NO_AP_FOUND` → réseau introuvable ; `AUTH_FAIL`, `4WAY_HANDSHAKE_TIMEOUT`… → mot de passe incorrect.

### Connexion par le bouton WPS

Quand la caméra n'a pas de Wi-Fi, ou que le sien ne répond pas en 30 s (box changée), `Wps::connect()` ouvre
une fenêtre de `WPS_WINDOW_MS` (2 min, la durée d'ouverture du WPS côté box) en mode **PBC** (bouton, sans code
PIN). La LED rouge de la carte (`STATUS_LED_GPIO`, GPIO 33, active à l'état bas) clignote pendant l'attente.
Les évènements `ARDUINO_EVENT_WPS_ER_*` sont reçus dans la tâche Wi-Fi et traités dans la boucle de
`connect()` : succès → `esp_wifi_wps_disable()`, `WiFi.begin()` avec les identifiants reçus, enregistrement par
`WifiStore::save(WiFi.SSID(), WiFi.psk())` ; échec, expiration ou chevauchement (deux box en WPS) → relance
tant que la fenêtre est ouverte. Sans succès, le portail de configuration prend le relais ; après 10 min sans
visite, la caméra redémarre et rouvre une fenêtre WPS : un proche peut donc rebrancher la caméra et appuyer
sur WPS à tout moment.

Sécurité : la box n'accepte le WPS que pendant 2 minutes après un appui physique sur son bouton ; le mode PIN
(vulnérable aux attaques par force brute) n'est pas utilisé.

### Réglage jour / nuit automatique

L'ESP32-CAM n'a pas de vision infrarouge (capteur OV2640 avec filtre IR) et sa LED de flash éclaire en lumière
visible : elle reste éteinte. Pour mieux voir dans la pénombre, `DayNight::update()` (tâche de surveillance,
toutes les 5 s, sous le verrou caméra via `cameraWithSensor`) lit le **gain** du capteur (registre `GAIN`) :

- en réglage **jour** (réglages d'usine, gain plafonné à 8x), un gain ≥ 7x pendant 30 s signifie que la pose et
  le gain sont au maximum : il fait sombre → réglage **nuit** : plafond de gain 128x, pose longue (« AEC DSP »),
  exposition +2, luminosité +1 ;
- en réglage **nuit**, un gain ≤ 2x pendant 30 s signifie que la lumière est revenue → réglage **jour**.

L'écart entre les seuils (hystérésis) et les 30 s de confirmation évitent d'osciller au crépuscule ou au passage
de phares. Après chaque bascule, la référence du détecteur de mouvement est réinitialisée (pas de fausse alerte).
Coût du réglage nuit : moins d'images par seconde et plus de bruit. Dans le noir complet, rien n'est visible :
il faut alors un capteur sans filtre IR et un projecteur infrarouge 850 nm. Seuils et activation
(`DAY_NIGHT_AUTO`) dans `settings.h` ; avec `DEBUG_MODE 1`, le journal série affiche le gain mesuré pour
calibrer.
