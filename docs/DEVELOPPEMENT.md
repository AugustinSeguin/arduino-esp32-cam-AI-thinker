# Développement — firmware MyCam

## Matériel

- Carte **AI-Thinker ESP32-CAM** (avec PSRAM) + carte micro-SD (FAT32, ≤ 32 Go)
- Adaptateur USB-série 3,3 V (FTDI/CH340) ou carte « ESP32-CAM-MB »
- Alimentation 5 V **2 A** : une alimentation faible provoque des redémarrages (« brownout »)

Câblage FTDI : `5V→5V`, `GND→GND`, `TX→U0R`, `RX→U0T`, et **GPIO0 → GND pour flasher** (retirer ensuite, puis RESET).

## Outils

**PlatformIO (recommandé)** — versions de bibliothèques figées, même build en local et en CI :

```bash
pipx install platformio          # ou l'extension VS Code « PlatformIO IDE »
pio run                          # compiler
pio run -t upload                # flasher
pio device monitor               # console série 115200 bauds
pio run -t erase                 # effacer toute la flash (Wi-Fi enregistré compris)
```

**IDE Arduino (alternative)** : ouvrir `CameraWebServer/CameraWebServer.ino`.

- Gestionnaire de cartes : *esp32* d'Espressif, version **3.x** ; carte **AI Thinker ESP32-CAM**
- Outils > Partition Scheme : **Minimal SPIFFS (1.9MB APP with OTA)** ; PSRAM : **Enabled**
- Bibliothèques : **ArduinoJson** (Benoît Blanchon) ≥ 7, **WebSockets** (Markus Sattler) ≥ 2.7
- Premier flash d'une caméra : Outils > **Erase All Flash Before Sketch Upload : Enabled**

## Configuration

1. `settings.h` : réglages communs (versionné). Pour déboguer : `#define DEBUG_MODE 1`.
2. Identité de la caméra : écrite dans la NVS par `tools/prepare_camera.py` (voir `docs/DEPLOIEMENT.md`). Pour développer :
   - contre l'**API locale** : `npm run -s dev:device:provision -- --api-url https://<ton-hôte> > camera.json` côté API,
     puis `prepare_camera.py --identity camera.json …` (l'ESP32 exige TLS : exposer l'API locale en https,
     ex. tunnel `cloudflared`/`ngrok`) ;
   - contre l'**API de production** : procédure de `docs/DEPLOIEMENT.md`.

Sans identité en NVS, la caméra démarre mais n'ouvre pas de portail et ne contacte pas l'API
(message `Caméra non préparée`). Lire la NVS : `python -m esptool --port /dev/ttyUSB0 read-flash 0x9000 0x5000 nvs.bin`.

## Déboguer

### Console série

`DEBUG_MODE 1` puis `pio device monitor`. Messages utiles :

| Message | Signification |
|---------|---------------|
| `Init caméra échouée (XCLK=…)` | nappe du capteur mal enfichée, ou mauvaise carte dans `board_config.h` |
| `Wi-Fi indisponible : portail de configuration` | aucun Wi-Fi enregistré ou connexion impossible en 30 s |
| `Portail de configuration démarré : ESP32-CAM-XXXXXX` | se connecter à ce réseau (mot de passe de l'étiquette ou QR code), puis http://192.168.4.1 |
| `Carte SD montée, N octets de photos` | carte détectée |
| `API connectée` / `API déconnectée` | état de la connexion WSS |
| `OTA rejetée : …` | URL invalide, image incomplète ou empreinte différente |

Aucun secret ni SSID n'est jamais affiché, même en debug.

### Côté API

Les logs de l'API montrent les connexions (`Caméra connectée`, `Connexion device refusée`). Refus systématique :
identité provisionnée sur une autre base (dev/prod), caméra révoquée, ou `DEVICE_HMAC_KEY` changée depuis le provisioning.

### Problèmes fréquents

| Symptôme | Piste |
|----------|-------|
| Redémarrages en boucle, `Brownout detector was triggered` | alimentation trop faible |
| `API déconnectée` en boucle | heure non synchronisée (NTP bloqué ?) → certificat jugé invalide ; vérifier `API_HOST` |
| Pas de photos | carte SD absente, non FAT32, ou mal insérée |
| Trop d'alertes | baisser la sensibilité : `MOTION_SIZE_DIFF_PERCENT` / `MOTION_CONTENT_DIFF_PERCENT` dans `settings.h` |
| Upload impossible | GPIO0 non relié à GND au démarrage, ou mauvais port série |

### Serveur HTTP local (debug réseau)

`ENABLE_LOCAL_HTTP 1` : `curl -H "X-Device-Secret: <DEVICE_SECRET>" http://<ip-caméra>/capture -o test.jpg`.
À remettre à 0 avant toute livraison.

## Conventions

- Un module = `app_<nom>.h` (interface commentée) + `app_<nom>.cpp` ; état interne dans un `namespace` anonyme.
- Pas de `namespace` ni de fonction non `static` dans le `.ino` (préprocesseur Arduino).
- Constantes réglables → `settings.h` ; identité et secrets → NVS uniquement (jamais dans le code).
- Format : `.clang-format` (style Google, 120 colonnes).
- Protocole avec l'API : toute modification se fait aussi dans `mycam-api` (`docs/PROTOCOLE_DEVICE.md`).
