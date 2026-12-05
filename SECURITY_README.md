# 🔐 Sécurité du firmware MyCam

Ce document décrit **ce qui est réellement implémenté** dans le code (l'ancienne version annonçait des protections absentes — audit H6).

## Modèle de sécurité

| Sujet | Mise en œuvre | Fichier |
|-------|---------------|---------|
| Identité de la caméra | `DEVICE_ID` + `DEVICE_SECRET` propres à chaque caméra, générés par l'API. Seul un HMAC du secret est stocké en base. Révocable. | `config.h` (généré) |
| Connexion à l'API | WebSocket **sortant** chiffré (`wss://API_HOST/devices/connect`), en-tête `Authorization: Device <id>:<secret>`. Plus d'IP déclarée, plus de serveur exposé. | `app_device_client.cpp` |
| TLS | Certificat du serveur vérifié avec les autorités racines Let's Encrypt (ISRG X1/X2) embarquées. Plus de `setInsecure()`. Connexion ouverte seulement après synchro NTP (dates de validité). | `app_device_client.cpp`, `app_ota.cpp` |
| Direct vidéo | Envoyé uniquement quand l'API le demande (`stream:start`), c'est-à-dire quand un utilisateur **autorisé** regarde. | `app_device_client.cpp` |
| Portail Wi-Fi | AP WPA2 avec un mot de passe **propre à chaque caméra** (étiquette). Saisie validée, sortie HTML échappée. Plus de page d'inscription. Redémarrage automatique après `AP_TIMEOUT_MS` si un Wi-Fi est déjà enregistré (coupure de la box). | `app_start_ap_mode.cpp` |
| Identifiants Wi-Fi | NVS (`Preferences`). L'ancien « chiffrement » AES-ECB à clé codée en dur a été retiré : il n'apportait aucune protection. La vraie protection est le chiffrement flash + NVS ci-dessous. | `app_start_ap_mode.cpp` |
| Photos SD | Option `ENCRYPT_SD_PHOTOS 1` : AES-256-GCM, clé dérivée du secret de la caméra. Lecture avec `tools/decrypt_photos.py`. | `app_sd_manager.cpp` |
| Mises à jour | OTA HTTPS déclenchée par l'administrateur via l'API, URL limitée à `FIRMWARE_BASE_URL`, empreinte SHA-256 vérifiée avant activation. | `app_ota.cpp` |
| Serveur HTTP local | Désactivé (`ENABLE_LOCAL_HTTP 0`). Si activé pour du debug : secret comparé en temps constant, pas de CORS. | `app_httpd.cpp` |
| Journaux | Port série muet si `DEBUG_MODE 0`. Aucun secret ni SSID n'est journalisé. | `app_log.h` |

## Provisionner une caméra

Sur le VPS (ou toute machine qui accède à la base de l'API) :

```bash
cd mycam-api
npm run -s device:provision -- --api-url https://api.mycam.cleanascode.fr > config.h
```

- `config.h` (stdout) → copier dans `iot/CameraWebServer/config.h`, **ne jamais le commiter** ;
- l'étiquette (stderr) → mot de passe du Wi-Fi de configuration + code d'appairage, à imprimer et à coller sous la caméra. Ces valeurs ne sont affichées qu'une fois.

Puis flasher avec l'option **Erase All Flash Before Sketch Upload** (pour effacer les anciens identifiants).

Caméra perdue, volée ou donnée : `npm run device:revoke -- --device-id <uuid>`.

## Compilation

- Carte : **AI Thinker ESP32-CAM**, core Arduino-ESP32 **3.x**
- Partition : **Minimal SPIFFS (1.9MB APP with OTA)** — obligatoire pour l'OTA
- Bibliothèques : `ArduinoJson` ≥ 7, `WebSockets` (Markus Sattler / links2004) ≥ 2.6
- PSRAM : Enabled

## Mise à jour OTA

1. Compiler (`Croquis > Exporter les binaires compilés`), calculer l'empreinte : `sha256sum CameraWebServer.ino.bin`
2. Déposer le `.bin` sous `FIRMWARE_BASE_URL` (ex. dossier servi par Nginx).
3. Connecté en administrateur : `POST /admin/cameras/<id>/ota` avec `{ "url": "...", "sha256": "..." }`.

## Durcissement matériel (audit M3, M4) — à faire avant distribution

Sans chiffrement de la flash, quiconque a la caméra en main peut lire `DEVICE_SECRET` et le Wi-Fi de la famille via le port série. Deux protections matérielles de l'ESP32 règlent ce point :

- **Flash Encryption** (mode *Release*) : contenu de la flash illisible hors de la puce ; active aussi le chiffrement NVS.
- **Secure Boot V2** : seul un firmware signé par ta clé peut démarrer (OTA comprises).

⚠️ Ces options gravent des eFuses : **irréversible**. Une erreur rend la carte inutilisable. Tester d'abord sur une carte sacrifiée.

Le core Arduino précompilé n'active pas ces options : il faut compiler via ESP-IDF (Arduino en composant) ou PlatformIO avec un `sdkconfig.defaults` :

```ini
CONFIG_SECURE_BOOT=y
CONFIG_SECURE_BOOT_V2_ENABLED=y
CONFIG_SECURE_BOOT_SIGNING_KEY="secure_boot_signing_key.pem"
CONFIG_SECURE_FLASH_ENC_ENABLED=y
CONFIG_SECURE_FLASH_ENCRYPTION_MODE_RELEASE=y
CONFIG_NVS_ENCRYPTION=y
CONFIG_PARTITION_TABLE_CUSTOM=y
```

Générer la clé de signature (à conserver hors du dépôt, sauvegardée) :

```bash
espsecure.py generate_signing_key --version 2 secure_boot_signing_key.pem
```

Documentation Espressif : *Security > Flash Encryption* et *Security > Secure Boot V2*.

## Limites connues

- Wi-Fi 2,4 GHz / WPA2 uniquement (pas de WPA3 sur l'ESP32 classique).
- Le portail de configuration est en HTTP : il n'est accessible que sur l'AP WPA2 de la caméra, protégé par son mot de passe propre.
