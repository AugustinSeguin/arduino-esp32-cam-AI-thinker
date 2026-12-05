#include "app_wifi_portal.h"

#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include <algorithm>
#include <vector>

#include "app_identity.h"
#include "app_log.h"
#include "app_security.h"
#include "settings.h"

namespace {

constexpr const char *PREF_NAMESPACE = "wifi_cfg";
constexpr const char *KEY_SSID = "ssid";
constexpr const char *KEY_PASSWORD = "pass";
// Anciennes clés chiffrées en AES-ECB avec une clé codée en dur (audit M3) : supprimées.
constexpr const char *LEGACY_KEYS[] = {"ssid_enc", "pass_enc"};
constexpr byte DNS_PORT = 53;
constexpr uint32_t PORTAL_TASK_STACK_BYTES = 8192;
constexpr size_t MAX_LISTED_NETWORKS = 15;
constexpr const char *MANUAL_ENTRY = "__manual__";

struct ScannedNetwork {
  String ssid;
  int32_t rssi;
  bool open;
};

WebServer *server = nullptr;
DNSServer *dnsServer = nullptr;
TaskHandle_t portalTask = nullptr;
volatile bool portalRunning = false;
bool retryHomeWiFiOnTimeout = false;
std::vector<ScannedNetwork> networks;

// 1 à 32 octets, sans caractère de contrôle (les accents UTF-8 sont acceptés : « Livebox-Maëlle »).
bool isValidSsid(const String &ssid) {
  if (ssid.length() < 1 || ssid.length() > 32) return false;
  for (size_t i = 0; i < ssid.length(); i++) {
    if ((uint8_t)ssid[i] < 32 || ssid[i] == 127) return false;
  }
  return true;
}

// Réseaux visibles, sans doublon (plusieurs bornes d'un même réseau), du plus fort au plus faible.
// La caméra doit être en mode STA ou AP+STA.
void scanNetworks() {
  networks.clear();
  const int found = WiFi.scanNetworks(false, false);
  for (int i = 0; i < found; i++) {
    const String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;  // réseau masqué : saisie manuelle
    auto existing = std::find_if(networks.begin(), networks.end(),
                                 [&](const ScannedNetwork &network) { return network.ssid == ssid; });
    if (existing != networks.end()) {
      existing->rssi = std::max(existing->rssi, WiFi.RSSI(i));
      continue;
    }
    networks.push_back({ssid, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();
  std::sort(networks.begin(), networks.end(),
            [](const ScannedNetwork &a, const ScannedNetwork &b) { return a.rssi > b.rssi; });
  if (networks.size() > MAX_LISTED_NETWORKS) networks.resize(MAX_LISTED_NETWORKS);
  LOGF("%u réseau(x) Wi-Fi détecté(s)", (unsigned)networks.size());
}

const char *signalBars(int32_t rssi) {
  if (rssi >= -60) return "▂▄▆█";
  if (rssi >= -70) return "▂▄▆";
  if (rssi >= -80) return "▂▄";
  return "▂";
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
                  "body{font-family:-apple-system,Segoe UI,Roboto,Arial,sans-serif;margin:0;background:#ffe9e0;color:#47241d}"
                  ".wrap{max-width:440px;margin:4vh auto;padding:24px;background:#fff;border-radius:16px;"
                  "box-shadow:0 10px 25px rgba(130,69,60,.12)}h2{margin:0 0 4px}p.sub{margin:0 0 18px;color:#82453c}"
                  "label{display:block;margin:14px 0 6px;font-weight:600}"
                  "select,input{width:100%;padding:12px;border:1px solid #e0c6bd;border-radius:10px;font-size:16px;"
                  "box-sizing:border-box;background:#fff;color:inherit}"
                  "button{width:100%;margin-top:20px;padding:14px;border:none;border-radius:10px;background:#47241d;"
                  "color:#fff;font-size:16px;font-weight:600}a{color:#82453c}"
                  ".info{background:#fff4ef;border:1px solid #e0c6bd;padding:10px 12px;border-radius:10px;margin:12px 0;"
                  "font-size:14px}.error{border-color:#ff4757;color:#c0392b}.hint{font-size:13px;color:#82453c}"
                  "</style></head><body><div class=\"wrap\">");
  page += body;
  page += F("</div></body></html>");
  server->sendHeader("Cache-Control", "no-store");
  server->sendHeader("X-Frame-Options", "DENY");
  server->send(status, "text/html; charset=utf-8", page);
}

String networkOptions() {
  String options;
  for (const ScannedNetwork &network : networks) {
    const String name = htmlEscape(network.ssid);
    options += "<option value=\"" + name + "\">" + name + "  " + signalBars(network.rssi) +
               (network.open ? "  (ouvert)" : "") + "</option>";
  }
  options += "<option value=\"" + String(MANUAL_ENTRY) + "\">Autre réseau (le saisir)…</option>";
  return options;
}

void sendForm(const String &error = "") {
  String body = F("<h2>📷 Connecter la caméra</h2><p class=\"sub\">Choisissez le Wi-Fi de la maison.</p>");
  if (error.length()) body += "<div class=\"info error\">" + htmlEscape(error) + "</div>";
  body += F("<form method=\"POST\" action=\"/auth\">"
            "<label for=\"ssid\">Réseau Wi-Fi</label><select id=\"ssid\" name=\"ssid\">");
  body += networkOptions();
  body += F("</select>"
            "<label for=\"ssid_manual\">…ou nom du réseau (s'il n'apparaît pas)</label>"
            "<input id=\"ssid_manual\" name=\"ssid_manual\" maxlength=\"32\" autocomplete=\"off\" "
            "autocapitalize=\"none\" placeholder=\"Facultatif\">"
            "<label for=\"pass\">Mot de passe du Wi-Fi</label>"
            "<input id=\"pass\" name=\"pass\" type=\"password\" maxlength=\"63\" autocomplete=\"off\">"
            "<p class=\"hint\">Il est souvent écrit sous la box. Les réseaux 5 GHz n'apparaissent pas : "
            "c'est normal.</p>"
            "<button type=\"submit\">Connecter la caméra</button></form>"
            "<p class=\"hint\"><a href=\"/rescan\">↻ Actualiser la liste des réseaux</a></p>");
  sendPage(error.length() ? 400 : 200, body);
}

void handleRescan() {
  scanNetworks();
  server->sendHeader("Location", "/auth");
  server->send(303);
}

void handleAuth() {
  if (server->method() != HTTP_POST) {
    sendForm();
    return;
  }

  const String manualSsid = server->arg("ssid_manual");
  const String chosenSsid = server->arg("ssid");
  const String ssid = manualSsid.length() || chosenSsid == MANUAL_ENTRY ? manualSsid : chosenSsid;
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
  sendPage(200, "<h2>✅ C'est enregistré</h2><p>La caméra redémarre et se connecte à <strong>" + htmlEscape(ssid) +
                    "</strong>.</p><p class=\"hint\">Votre téléphone va revenir tout seul sur votre Wi-Fi. "
                    "Dans une minute, la caméra apparaîtra « En ligne » dans l'application MyCam.</p>");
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

String configApName() {
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  return "ESP32-CAM-" + mac.substring(mac.length() - 6);
}

void startConfigAP() {
  if (portalRunning) return;

  const DeviceIdentity &identity = Identity::get();
  if (!identity.isProvisioned()) {
    // Jamais de point d'accès ouvert : sans mot de passe propre, pas de portail.
    LOGF("Portail désactivé : caméra non préparée");
    return;
  }

  // Liste des réseaux d'abord (en mode station), puis point d'accès + station pour pouvoir rescanner.
  WiFi.mode(WIFI_STA);
  scanNetworks();
  const String apName = configApName();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str(), identity.apPassword.c_str());  // mot de passe propre à cette caméra
  delay(500);
  LOGF("Portail de configuration démarré : %s", apName.c_str());

  dnsServer = new DNSServer();
  dnsServer->start(DNS_PORT, "*", WiFi.softAPIP());

  server = new WebServer(80);
  server->on("/", HTTP_ANY, redirectToForm);
  server->on("/auth", HTTP_ANY, handleAuth);
  server->on("/rescan", HTTP_GET, handleRescan);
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
