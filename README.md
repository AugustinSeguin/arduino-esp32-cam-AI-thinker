# 📡 MyCam — firmware ESP32-CAM

Caméra de surveillance basée sur l'ESP32-CAM AI-Thinker :

- connexion au Wi-Fi du foyer via un **portail captif** (aucun identifiant codé en dur) ;
- connexion **sortante et chiffrée** vers l'API MyCam : direct vidéo à la demande et alertes de mouvement ;
- photos sur carte SD (toutes les 5 s + à chaque mouvement), purge automatique, chiffrement optionnel.

Provisioning, compilation et sécurité : voir [SECURITY_README.md](SECURITY_README.md).

> `app_api_client.cpp/.h` et `camera_index.h` ne sont plus utilisés : `git rm` ces fichiers.
