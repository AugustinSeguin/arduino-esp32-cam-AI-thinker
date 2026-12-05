#include "app_identity.h"

#include <Preferences.h>

#include "app_log.h"
#include "settings.h"

namespace {

constexpr const char *NAMESPACE = "mycam";
constexpr size_t DEVICE_ID_LENGTH = 36;          // UUID
constexpr size_t MIN_SECRET_LENGTH = 32;
constexpr size_t MIN_AP_PASSWORD_LENGTH = 8;     // WPA2

DeviceIdentity identity;

}  // namespace

bool DeviceIdentity::isProvisioned() const {
  return deviceId.length() == DEVICE_ID_LENGTH && deviceSecret.length() >= MIN_SECRET_LENGTH &&
         apPassword.length() >= MIN_AP_PASSWORD_LENGTH && !apiHost.isEmpty() && apiPort > 0;
}

namespace Identity {

void load() {
  Preferences prefs;
  prefs.begin(NAMESPACE, true);
  identity.deviceId = prefs.getString("device_id", "");
  identity.deviceSecret = prefs.getString("device_secret", "");
  identity.apPassword = prefs.getString("ap_password", "");
  identity.apiHost = prefs.getString("api_host", DEFAULT_API_HOST);
  identity.apiPort = prefs.getUShort("api_port", DEFAULT_API_PORT);
  prefs.end();

  if (!identity.isProvisioned()) {
    LOGF("Caméra non préparée : identité absente de la NVS (voir tools/prepare_camera.py)");
  }
}

const DeviceIdentity &get() { return identity; }

}  // namespace Identity
