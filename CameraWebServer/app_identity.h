#ifndef APP_IDENTITY_H
#define APP_IDENTITY_H

#include <Arduino.h>

// Identité propre à UNE caméra, lue dans la NVS (espace « mycam »).
// Elle n'est pas compilée dans le firmware : le même binaire sert à toutes les caméras (OTA commune),
// et l'identité est écrite une fois, au moment de la préparation, par tools/prepare_camera.py.
//
// Clés NVS : device_id, device_secret, ap_password (obligatoires) ; api_host, api_port (facultatives,
// valeurs par défaut dans settings.h).
struct DeviceIdentity {
  String deviceId;
  String deviceSecret;
  String apPassword;
  String apiHost;
  uint16_t apiPort = 0;

  // true si la caméra a été préparée (identité complète et plausible).
  bool isProvisioned() const;
};

namespace Identity {

// Charge l'identité depuis la NVS (à appeler une fois dans setup()).
void load();

const DeviceIdentity &get();

}  // namespace Identity

#endif  // APP_IDENTITY_H
