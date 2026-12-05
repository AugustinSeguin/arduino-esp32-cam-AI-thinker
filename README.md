# MyCam — firmware ESP32-CAM

Firmware des caméras MyCam (carte **AI-Thinker ESP32-CAM**, capteur OV2640/OV3660) :

- connexion au Wi-Fi du foyer via un portail captif (aucun identifiant codé en dur) ;
- connexion **sortante et chiffrée** vers l'API : direct vidéo à la demande, alertes de mouvement ;
- photos sur carte micro-SD (toutes les 5 s + à chaque mouvement), purge automatique, chiffrement optionnel ;
- mise à jour à distance (OTA) vérifiée.

> Projets liés : [mycam-api](https://github.com/AugustinSeguin/mycam-api) (provisioning, passerelle) ·
> [mycam-webapp](https://github.com/AugustinSeguin/mycam-webapp)

## Technologies

C++ (Arduino-ESP32 core 3.x / ESP-IDF 5) · esp32-camera · WebSockets (links2004) · ArduinoJson 7 · mbedTLS ·
PlatformIO (ou IDE Arduino) · FreeRTOS.

## Démarrage rapide

```bash
git switch develop
# 1. Générer config.h (identité + secret de la caméra) depuis l'API de production :
ssh ovh 'cd /var/www/mycam-api && npm run -s device:provision -- --api-url https://api.mycam.cleanascode.fr' \
  > CameraWebServer/config.h        # l'étiquette s'affiche dans le terminal
# 2. Compiler et flasher :
cd ../iot && pio run -t upload && pio device monitor
```

## Documentation

| Document | Contenu |
|----------|---------|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | modules, tâches, démarrage, configuration, technologies |
| [docs/DEVELOPPEMENT.md](docs/DEVELOPPEMENT.md) | installation, compilation, flash, débogage série |
| [docs/DEPLOIEMENT.md](docs/DEPLOIEMENT.md) | préparer une caméra à offrir, OTA, révocation |
| [SECURITY_README.md](SECURITY_README.md) | modèle de sécurité, durcissement matériel |
| [mycam-api/docs/PROTOCOLE_DEVICE.md](https://github.com/AugustinSeguin/mycam-api/blob/main/docs/PROTOCOLE_DEVICE.md) | contrat WebSocket avec l'API |

## Branches

`develop` : intégration (CI : compilation PlatformIO). `main` : version livrée sur les caméras.
