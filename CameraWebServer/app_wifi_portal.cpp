#include "app_wifi_portal.h"

#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "app_log.h"
#include "app_security.h"
#include "config.h"
#include "settings.h"

namespace {

constexpr const char *PREF_NAMESPACE = "wifi_cfg";
constexpr const char *KEY_SSID = "ssid";
constexpr const char *KEY_PASSWORD = "pass";
// Anciennes clés chiffrées en AES-ECB avec une clé codée en dur (audit M3) : supprimées.
constexpr const char *LEGACY_KEYS[] = {"ssid_enc", "pass_enc"};
constexpr byte DNS_PORT = 53;
constexpr uint32_t PORTAL_TASK_STACK_BYTES = 6144;

WebServer *server = nullptr;
DNSServer *dnsServer = nullptr;
TaskHandle_t portalTask = nullptr;
volatile bool portalRunning = false;
bool retryHomeWiFiOnTimeout = false;

bool isValidSsid(const String &ssid) {
  if (ssid.length() < 1 || ssid.length() > 32) return false;
  for (size_t i = 0; i < ssid.length(); i++) {
    if (ssid[i] < 32 || ssid[i] > 126) return false;
  }
  return true;
}

bool isValidWifiPassword(const String &password) {
  return password.length() == 0 || (password.length() >= 8 && password.length() <= 63);
}

void saveWiFi(const String &ssid, const String &password) {
  Preferences prefs;
  prefs.begin(PREF_NAMESPACE, false);
  for (const char *key : LEGACY_KEYS) prefs.remove(key);
  prefs.putString(KEY_SSID, ssid);
  prefs.putString(KEY_PASSWORD, password);
  prefs.end();
}

void sendPage(int status, const String &body) {
  String page = F("<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
                  "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                  "<title>Configuration MyCam</title><style>"
                  "body{font-family:Arial,sans-serif;margin:0;background:#f7f7f7;color:#222}"
                  ".wrap{max-width:480px;margin:4vh auto;padding:18px;background:#fff;border-radius:8px;"
                  "box-shadow:0 2px 8px rgba(0,0,0,.08)}label{display:block;margin:8px 0 6px;font-weight:600}"
                  "input{width:100%;padding:10px;margin:4px 0 12px;border:1px solid #ccc;border-radius:6px;"
                  "box-sizing:border-box}input[type=submit]{background:#82453C;color:#fff;border:none;font-size:16px}"
                  ".info{background:#fff4ef;border:1px solid #82453C;padding:10px;border-radius:6px;margin-bottom:12px}"
                  "</style></head><body><div class=\"wrap\">");
  page += body;
  page += F("</div></body></html>");
  server->sendHeader("Cache-Control", "no-store");
  server->sendHeader("X-Frame-Options", "DENY");
  server->send(status, "text/html; charset=utf-8", page);
}

void sendForm(const String &error = "") {
  String body = F("<h2>🔧 Connexion Wi-Fi</h2>");
  if (error.length()) body += "<div class=\"info\">" + htmlEscape(error) + "</div>";
  body += F("<div class=\"info\">Wi-Fi 2,4 GHz uniquement · mot de passe de 8 à 63 caractères</div>"
            "<form method=\"POST\" action=\"/auth\">"
            "<label for=\"ssid\">Nom du Wi-Fi (SSID)</label>"
            "<input id=\"ssid\" name=\"ssid\" maxlength=\"32\" required autofocus autocomplete=\"off\">"
            "<label for=\"pass\">Mot de passe du Wi-Fi</label>"
            "<input id=\"pass\" name=\"pass\" type=\"password\" maxlength=\"63\">"
            "<input type=\"submit\" value=\"Enregistrer et redémarrer\"></form>");
  sendPage(error.length() ? 400 : 200, body);
}

void handleAuth() {
  if (server->method() != HTTP_POST) {
    sendForm();
    return;
  }

  const String ssid = server->arg("ssid");
  const String password = server->arg("pass");
  if (!isValidSsid(ssid)) {
    sendForm("Nom de Wi-Fi invalide (1 à 32 caractères).");
    return;
  }
  if (!isValidWifiPassword(password)) {
    sendForm("Mot de passe Wi-Fi invalide (8 à 63 caractères).");
    return;
  }

  saveWiFi(ssid, password);
  sendPage(200, "<h3>✅ Wi-Fi enregistré</h3><p>La caméra redémarre et se connecte à <strong>" + htmlEscape(ssid) +
                    "</strong>.</p>");
  delay(1000);
  ESP.restart();
}

void redirectToForm() {
  server->sendHeader("Location", "http://192.168.4.1/auth");
  server->send(302);
}

// Sert le DNS captif et le portail. Si un Wi-Fi est déjà enregistré (box encore en démarrage après
// une coupure de courant), redémarre au bout de AP_TIMEOUT_MS sans visite pour retenter la connexion.
void portalLoop(void *) {
  const uint32_t start = millis();
  while (portalRunning) {
    dnsServer->processNextRequest();
    server->handleClient();
    if (retryHomeWiFiOnTimeout && millis() - start > AP_TIMEOUT_MS && WiFi.softAPgetStationNum() == 0) {
      ESP.restart();
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  portalTask = nullptr;
  vTaskDelete(nullptr);
}

}  // namespace

bool loadSavedWiFi(String &outSsid, String &outPassword) {
  Preferences prefs;
  prefs.begin(PREF_NAMESPACE, true);
  outSsid = prefs.getString(KEY_SSID, "");
  outPassword = prefs.getString(KEY_PASSWORD, "");
  prefs.end();
  return outSsid.length() > 0;
}

void startConfigAP() {
  if (portalRunning) return;

  String mac = WiFi.macAddress();
  mac.replace(":", "");
  const String apName = "ESP32-CAM-" + mac.substring(mac.length() - 6);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(apName.c_str(), AP_PASSWORD);  // mot de passe propre à cette caméra (audit H6, L3)
  delay(500);
  LOGF("Portail de configuration démarré : %s", apName.c_str());

  dnsServer = new DNSServer();
  dnsServer->start(DNS_PORT, "*", WiFi.softAPIP());

  server = new WebServer(80);
  server->on("/", HTTP_ANY, redirectToForm);
  server->on("/auth", HTTP_ANY, handleAuth);
  server->on("/generate_204", HTTP_ANY, redirectToForm);        // Android
  server->on("/hotspot-detect.html", HTTP_ANY, redirectToForm); // Apple
  server->on("/fwlink", HTTP_ANY, redirectToForm);              // Windows
  server->onNotFound(redirectToForm);
  // Plus de page /login : la création de comptes n'est plus possible depuis une caméra (audit H6).
  server->begin();

  String savedSsid, savedPassword;
  retryHomeWiFiOnTimeout = loadSavedWiFi(savedSsid, savedPassword);
  portalRunning = true;
  xTaskCreatePinnedToCore(portalLoop, "config_portal", PORTAL_TASK_STACK_BYTES, nullptr, 1, &portalTask, 1);
}

void stopConfigAP() {
  portalRunning = false;
  for (int i = 0; portalTask && i < 50; i++) vTaskDelay(pdMS_TO_TICKS(20));
  if (dnsServer) {
    dnsServer->stop();
    delete dnsServer;
    dnsServer = nullptr;
  }
  if (server) {
    server->stop();
    delete server;
    server = nullptr;
  }
  WiFi.softAPdisconnect(true);
}
