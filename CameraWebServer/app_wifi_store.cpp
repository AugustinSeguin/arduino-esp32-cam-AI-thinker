#include "app_wifi_store.h"

#include <Preferences.h>

namespace {

constexpr const char *PREF_NAMESPACE = "wifi_cfg";
constexpr const char *KEY_SSID = "ssid";
constexpr const char *KEY_PASSWORD = "pass";
// Anciennes clés chiffrées en AES-ECB avec une clé codée en dur (audit M3) : supprimées.
constexpr const char *LEGACY_KEYS[] = {"ssid_enc", "pass_enc"};

}  // namespace

namespace WifiStore {

bool load(String &outSsid, String &outPassword) {
  Preferences prefs;
  prefs.begin(PREF_NAMESPACE, true);
  outSsid = prefs.getString(KEY_SSID, "");
  outPassword = prefs.getString(KEY_PASSWORD, "");
  prefs.end();
  return outSsid.length() > 0;
}

void save(const String &ssid, const String &password) {
  Preferences prefs;
  prefs.begin(PREF_NAMESPACE, false);
  for (const char *key : LEGACY_KEYS) prefs.remove(key);
  prefs.putString(KEY_SSID, ssid);
  prefs.putString(KEY_PASSWORD, password);
  prefs.end();
}

}  // namespace WifiStore
