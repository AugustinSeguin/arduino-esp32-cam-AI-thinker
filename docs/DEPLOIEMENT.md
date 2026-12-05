# Déploiement — préparer et maintenir les caméras

## Préparer une caméra à offrir

Pour chaque caméra :

1. **Provisionner** (crée la caméra en base de production, affiche l'étiquette) :
   ```bash
   ssh ovh 'cd /var/www/mycam-api && npm run -s device:provision -- --api-url https://api.mycam.cleanascode.fr' \
     > CameraWebServer/config.h
   ```
   Noter immédiatement l'étiquette : **mot de passe du Wi-Fi de configuration** et **code d'appairage**
   (affichés une seule fois). Noter aussi le `Device ID` (utile pour la révoquer).
2. **Vérifier `settings.h`** : `DEBUG_MODE 0`, `ENABLE_LOCAL_HTTP 0`.
3. **Flasher en effaçant tout** : `pio run -t erase && pio run -t upload`.
4. **Supprimer `config.h`** du PC une fois la caméra flashée (il contient son secret) — ou le ranger hors du dépôt.
5. **Coller l'étiquette** sous la caméra, insérer la carte SD.
6. **Recette** : brancher, configurer le Wi-Fi via le portail, appairer dans l'application, vérifier le direct
   en 4G, déclencher une alerte, couper le courant de la box puis de la caméra et vérifier la reconnexion.

## Mettre à jour à distance (OTA)

1. Incrémenter `FIRMWARE_VERSION` dans `settings.h`, compiler : `pio run` → `.pio/build/esp32cam/firmware.bin`.
2. Empreinte : `sha256sum .pio/build/esp32cam/firmware.bin`.
3. Publier : `scp .pio/build/esp32cam/firmware.bin ovh:/var/www/mycam-firmware/mycam-2.1.1.bin`
   (dossier servi sous `FIRMWARE_BASE_URL`).
4. Déclencher, connecté en administrateur (cookie de session) :
   ```http
   POST https://api.mycam.cleanascode.fr/admin/cameras/<id>/ota
   Content-Type: application/json

   { "url": "https://api.mycam.cleanascode.fr/firmware/mycam-2.1.1.bin", "sha256": "<empreinte>" }
   ```
5. La caméra télécharge, vérifie l'empreinte, installe et redémarre ; sa version apparaît dans
   `cameras.firmware_version` (message `hello`).

Le même binaire convient à toutes les caméras : l'identité est dans `config.h`, compilé dans le binaire…
**sauf** que `config.h` fait partie du binaire. Pour l'OTA il faut donc compiler **une image par caméra**
(son `config.h`), ou faire évoluer le firmware pour lire son identité depuis la NVS (piste d'amélioration).

## Caméra perdue, volée ou donnée

```bash
ssh ovh 'cd /var/www/mycam-api && npm run device:revoke -- --device-id <uuid>'
```

La caméra est coupée en moins d'une minute et disparaît des comptes. Pour la réutiliser : la reprovisionner
et la reflasher.

## Durcissement matériel

Chiffrement de la flash et Secure Boot : voir `SECURITY_README.md` (irréversible, à tester sur une carte de rebut).
