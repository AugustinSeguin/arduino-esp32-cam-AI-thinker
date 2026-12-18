# 🔐 Sécurité du firmware MyCam

Ce document décrit **ce qui est réellement implémenté** dans le code (l'ancienne version annonçait des protections absentes — audit H6).

## Modèle de sécurité

| Sujet                 | Mise en œuvre                                                                                                                                                                                                                                              | Fichier                                |
| --------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------- |
| Identité de la caméra | `DEVICE_ID` + `DEVICE_SECRET` propres à chaque caméra, générés par l'API (seul un HMAC du secret est stocké en base), écrits dans la NVS de la caméra par `tools/prepare_camera.py`. Révocable.                                                            | `app_identity.cpp`                     |
| Connexion à l'API     | WebSocket **sortant** chiffré (`wss://API_HOST/devices/connect`), en-tête `Authorization: Device <id>:<secret>`. Plus d'IP déclarée, plus de serveur exposé.                                                                                               | `app_device_client.cpp`                |
| TLS                   | Certificat du serveur vérifié avec les autorités racines Let's Encrypt (ISRG X1/X2) embarquées. Plus de `setInsecure()`. Connexion ouverte seulement après synchro NTP (dates de validité).                                                                | `app_device_client.cpp`, `app_ota.cpp` |
| Direct vidéo          | Envoyé uniquement quand l'API le demande (`stream:start`), c'est-à-dire quand un utilisateur **autorisé** regarde.                                                                                                                                         | `app_device_client.cpp`                |
| Portail Wi-Fi         | AP WPA2 avec un mot de passe **propre à chaque caméra** (étiquette). Saisie validée, sortie HTML échappée. Plus de page d'inscription. Redémarrage automatique après `AP_TIMEOUT_MS` sans visite (nouvel essai du Wi-Fi enregistré puis du WPS).           | `app_wifi_portal.cpp`                  |
| WPS                   | Mode bouton (PBC) uniquement, jamais le mode PIN (vulnérable à la force brute). Fenêtre de 2 min ouverte par la caméra seulement quand elle n'a pas de Wi-Fi utilisable ; la box, elle, n'accepte le WPS que 2 min après un appui physique sur son bouton. | `app_wps.cpp`                          |
| Identifiants Wi-Fi    | NVS (`Preferences`). L'ancien « chiffrement » AES-ECB à clé codée en dur a été retiré : il n'apportait aucune protection. La vraie protection est le chiffrement flash + NVS ci-dessous.                                                                   | `app_wifi_store.cpp`                   |
| Photos SD             | Option `ENCRYPT_SD_PHOTOS 1` (settings.h) : AES-256-GCM, clé dérivée du secret de la caméra. Lecture avec `tools/decrypt_photos.py`.                                                                                                                       | `app_photo_storage.cpp`                |
| Mises à jour          | OTA HTTPS déclenchée par l'administrateur via l'API, URL limitée à `FIRMWARE_BASE_URL`, empreinte SHA-256 vérifiée avant activation.                                                                                                                       | `app_ota.cpp`                          |
| Serveur HTTP local    | Désactivé (`ENABLE_LOCAL_HTTP 0` dans settings.h). Si activé pour du debug : secret comparé en temps constant, pas de CORS.                                                                                                                                | `app_httpd.cpp`                        |
| Journaux              | Port série muet si `DEBUG_MODE 0` (settings.h). Aucun secret ni SSID n'est journalisé.                                                                                                                                                                     | `app_log.h`                            |

## Provisionner une caméra

Voir [docs/DEPLOIEMENT.md](docs/DEPLOIEMENT.md) : `device:provision` (API) produit l'identité en JSON,
`tools/prepare_camera.py` l'écrit dans la NVS de la caméra avec le Wi-Fi du foyer et imprime l'étiquette.
Rien de secret n'est compilé dans le firmware ; le fichier JSON est à supprimer après usage.

Caméra perdue, volée ou donnée : `npm run device:revoke -- --device-id <uuid>`.

Sans identité en NVS, la caméra n'ouvre **aucun** point d'accès (jamais de portail sans mot de passe)
et ne contacte pas l'API.

## Compilation

Voir [docs/DEVELOPPEMENT.md](docs/DEVELOPPEMENT.md) (PlatformIO recommandé, IDE Arduino possible).

## Mise à jour OTA

1. Compiler (`Croquis > Exporter les binaires compilés`), calculer l'empreinte : `sha256sum CameraWebServer.ino.bin`
2. Déposer le `.bin` sous `FIRMWARE_BASE_URL` (ex. dossier servi par Nginx).
3. Connecté en administrateur : `POST /admin/cameras/<id>/ota` avec `{ "url": "...", "sha256": "..." }`.

## Durcissement matériel (audit M3, M4) — à faire avant distribution

Sans chiffrement de la flash, quiconque a la caméra en main peut lire `DEVICE_SECRET` et le Wi-Fi de la famille via le port série. Deux protections matérielles de l'ESP32 règlent ce point :

- **Flash Encryption** (mode _Release_) : contenu de la flash illisible hors de la puce ; active aussi le chiffrement NVS.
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

Documentation Espressif : _Security > Flash Encryption_ et _Security > Secure Boot V2_.

## Limites connues

- Wi-Fi 2,4 GHz / WPA2 uniquement (pas de WPA3 sur l'ESP32 classique).
- Le portail de configuration est en HTTP : il n'est accessible que sur l'AP WPA2 de la caméra, protégé par son mot de passe propre.
