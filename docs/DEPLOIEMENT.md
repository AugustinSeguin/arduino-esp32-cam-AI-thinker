# Déploiement — préparer et maintenir les caméras

Le firmware est **le même pour toutes les caméras**. Ce qui est propre à chacune (identité, secret,
mot de passe du Wi-Fi de configuration, Wi-Fi du foyer) est écrit dans sa mémoire NVS par
`tools/prepare_camera.py`. Objectif : le proche **branche la caméra et c'est tout**.

## Préparer une caméra à offrir (« prête à brancher »)

Prérequis une fois : `pip install -r tools/requirements.txt`. Demander au proche le nom et le mot de passe
de son Wi-Fi (de vive voix plutôt que par SMS), et lui créer un compte (`npm run user:create` sur le VPS).

1. **Flasher le firmware** (même binaire pour toutes) :
   ```bash
   pio run -t erase && pio run -t upload
   ```
2. **Créer l'identité** de la caméra sur l'API de production :
   ```bash
   ssh ovh 'cd /var/www/mycam-api && npm run -s device:provision -- --api-url https://api.mycam.cleanascode.fr' \
     > camera.json
   ```
3. **L'associer au compte du proche** (elle apparaîtra directement dans son application) :
   ```bash
   ssh ovh "cd /var/www/mycam-api && npm run device:assign -- --device-id $(jq -r .deviceId camera.json) \
     --email maman@exemple.fr --name 'Salon'"
   ```
4. **Écrire identité + Wi-Fi dans la caméra** et produire l'étiquette :
   ```bash
   python3 tools/prepare_camera.py --identity camera.json --port /dev/ttyUSB0 \
     --wifi-ssid "Livebox-1234" --assigned
   ```
   (le mot de passe du Wi-Fi est demandé de façon masquée)
5. **Supprimer `camera.json`** (il contient le secret de la caméra), imprimer `label-camera-<n>.png`
   et le coller sous la caméra.
6. **Tester chez toi** si tu veux : refais l'étape 4 avec ton Wi-Fi, vérifie le direct, puis refais-la avec
   celui du proche juste avant d'emballer.

Chez le proche : il branche la caméra, elle se connecte à sa box, elle est « En ligne » dans son application.

### Variante sans connaître le Wi-Fi

Omettre `--wifi-ssid` (et `--assigned` si tu ne l'as pas associée). Au premier démarrage la caméra ouvre
son portail ; l'étiquette porte deux QR codes :

1. **Configurer le Wi-Fi** : scanné avec l'appareil photo du téléphone, il rejoint le réseau de la caméra
   (mot de passe propre à chaque caméra) ; la page s'ouvre seule et propose la liste des Wi-Fi visibles :
   choisir le sien, taper le mot de passe (case « Afficher le mot de passe »).
   **La caméra teste la connexion avant d'enregistrer** : la page affiche « Caméra connectée », ou
   « Mot de passe incorrect » / « Réseau introuvable » avec le formulaire pour corriger sur place. Rien n'est
   enregistré tant que la connexion n'a pas réussi ; la caméra redémarre 8 s après le succès.
2. **Ajouter dans l'appli** : ouvre `https://mycam…/add-camera?code=…`, le code est déjà rempli.

C'est aussi le plan B quand la box ou son mot de passe change : débrancher/rebrancher la caméra ; si elle
n'arrive plus à se connecter, son portail s'ouvre (et elle retente sa box toutes les 10 minutes).

## Mettre à jour à distance (OTA)

1. Incrémenter `FIRMWARE_VERSION` dans `settings.h`, compiler : `pio run` → `.pio/build/esp32cam/firmware.bin`.
2. Empreinte : `sha256sum .pio/build/esp32cam/firmware.bin`.
3. Publier : `scp .pio/build/esp32cam/firmware.bin ovh:/var/www/mycam-firmware/mycam-2.2.0.bin`.
4. Déclencher pour chaque caméra (connecté en administrateur) :
   ```http
   POST https://api.mycam.cleanascode.fr/admin/cameras/<id>/ota
   Content-Type: application/json

   { "url": "https://api.mycam.cleanascode.fr/firmware/mycam-2.2.0.bin", "sha256": "<empreinte>" }
   ```
5. La caméra télécharge, vérifie l'empreinte, installe et redémarre. Son identité et son Wi-Fi (NVS) sont
   conservés. Sa version apparaît dans `cameras.firmware_version`.

## Caméra perdue, volée ou donnée

```bash
ssh ovh 'cd /var/www/mycam-api && npm run device:revoke -- --device-id <uuid>'
```

Coupée en moins d'une minute, elle disparaît des comptes. Pour la réutiliser : reprendre la préparation.

## Durcissement matériel

Le secret de la caméra et le Wi-Fi du proche sont dans la NVS : le chiffrement de la flash et de la NVS
(voir `SECURITY_README.md`) les protège en cas de vol. Irréversible : tester sur une carte de rebut.
