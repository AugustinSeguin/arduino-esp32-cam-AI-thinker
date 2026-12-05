#ifndef APP_OTA_H
#define APP_OTA_H

// Mise à jour à distance (audit M4) : téléchargement HTTPS avec certificat vérifié,
// contrôle de l'empreinte SHA-256 avant activation. Si Secure Boot V2 est activé,
// le bootloader vérifie en plus la signature de l'image.
namespace Ota {

// Ne revient pas en cas de succès (redémarrage). Retourne false en cas d'échec.
bool installFromUrl(const char *url, const char *expectedSha256Hex);

}  // namespace Ota

#endif  // APP_OTA_H
