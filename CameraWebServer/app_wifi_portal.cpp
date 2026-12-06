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
// Vérification des identifiants : délai maximal, et délai laissé au téléphone pour afficher
// « Connectée » avant le redémarrage.
constexpr uint32_t WIFI_TEST_TIMEOUT_MS = 20000;
constexpr uint32_t RESTART_AFTER_SUCCESS_MS = 8000;
// Un échec d'authentification n'est conclu qu'après ce délai (la box peut refuser la 1re tentative).
constexpr uint32_t AUTH_FAILURE_GRACE_MS = 5000;

struct ScannedNetwork {
  String ssid;
  int32_t rssi;
  int32_t channel;
  bool open;
};

// Essai de connexion à la box avant tout enregistrement : une faute de frappe se corrige sur place,
// sans redémarrer la caméra ni rescanner le QR code.
enum class WifiTest { Idle, Testing, Succeeded, WrongPassword, NotFound, Failed };

struct PendingWifi {
  String ssid;
  String password;
  uint32_t startedAt = 0;
};

WebServer *server = nullptr;
DNSServer *dnsServer = nullptr;
TaskHandle_t portalTask = nullptr;
volatile bool portalRunning = false;
bool retryHomeWiFiOnTimeout = false;
std::vector<ScannedNetwork> networks;
volatile WifiTest wifiTest = WifiTest::Idle;
volatile uint8_t lastDisconnectReason = 0;  // écrit par l'évènement Wi-Fi (autre tâche)
PendingWifi pending;
uint32_t restartAt = 0;
wifi_event_id_t disconnectHandler = 0;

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
    networks.push_back({ssid, WiFi.RSSI(i), WiFi.channel(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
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

// Raison de la dernière déconnexion de la box (évènement Wi-Fi, tâche réseau).
void onStationDisconnected(arduino_event_id_t, arduino_event_info_t info) {
  lastDisconnectReason = info.wifi_sta_disconnected.reason;
}

void startWifiTest(const String &ssid, const String &password) {
  pending = {ssid, password, static_cast<uint32_t>(millis())};
  lastDisconnectReason = 0;
  wifiTest = WifiTest::Testing;
  WiFi.setAutoReconnect(false);  // un seul essai à la fois, piloté par checkWifiTest()
  WiFi.disconnect(false, false);  // garde le point d'accès : le téléphone reste connecté
  WiFi.begin(ssid.c_str(), password.c_str());
  LOGF("Essai de connexion à « %s »", ssid.c_str());
}

void endWifiTest(WifiTest outcome) {
  wifiTest = outcome;
  if (outcome == WifiTest::Succeeded) {
    saveWiFi(pending.ssid, pending.password);
    restartAt = millis() + RESTART_AFTER_SUCCESS_MS;
    LOGF("Wi-Fi vérifié et enregistré ; redémarrage imminent");
    return;
  }
  WiFi.disconnect(false, false);
  pending.password = "";
  LOGF("Échec de la connexion Wi-Fi (raison %u)", (unsigned)lastDisconnectReason);
}

bool isAuthFailure(uint8_t reason) {
  return reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
         reason == WIFI_REASON_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_AUTH_EXPIRE ||
         reason == WIFI_REASON_MIC_FAILURE;
}

// Appelé en boucle par la tâche du portail.
void checkWifiTest() {
  if (wifiTest != WifiTest::Testing) return;
  const uint32_t elapsed = millis() - pending.startedAt;
  const uint8_t reason = lastDisconnectReason;
  if (WiFi.status() == WL_CONNECTED) endWifiTest(WifiTest::Succeeded);
  else if (reason == WIFI_REASON_NO_AP_FOUND && elapsed > AUTH_FAILURE_GRACE_MS) endWifiTest(WifiTest::NotFound);
  else if (isAuthFailure(reason) && elapsed > AUTH_FAILURE_GRACE_MS) endWifiTest(WifiTest::WrongPassword);
  else if (elapsed > WIFI_TEST_TIMEOUT_MS) endWifiTest(WifiTest::Failed);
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
                  "details{margin-top:14px}summary{cursor:pointer;color:#82453c;font-size:14px}"
                  "label.check{display:flex;gap:8px;align-items:center;font-weight:400;font-size:14px}"
                  "label.check input{width:auto}"
                  ".info{background:#fff4ef;border:1px solid #e0c6bd;padding:10px 12px;border-radius:10px;margin:12px 0;"
                  "font-size:14px}.error{border-color:#ff4757;color:#c0392b}.hint{font-size:13px;color:#82453c}"
                  "</style></head><body><div class=\"wrap\">");
  page += body;
  page += F("</div></body></html>");
  server->sendHeader("Cache-Control", "no-store");
  server->sendHeader("X-Frame-Options", "DENY");
  server->send(status, "text/html; charset=utf-8", page);
}

String networkOptions(const String &selected) {
  String options;
  for (const ScannedNetwork &network : networks) {
    const String name = htmlEscape(network.ssid);
    options += "<option value=\"" + name + "\"" + (network.ssid == selected ? " selected" : "") + ">" + name +
               "  " + signalBars(network.rssi) + (network.open ? "  (ouvert)" : "") + "</option>";
  }
  return options;
}

// Formulaire : le réseau choisi est conservé après une erreur ; seul le mot de passe est à retaper.
void sendForm(const String &error = "", const String &selectedSsid = "") {
  String body = F("<h2>📷 Connecter la caméra</h2><p class=\"sub\">Choisissez le Wi-Fi de la maison.</p>");
  if (error.length()) body += "<div class=\"info error\" role=\"alert\">" + htmlEscape(error) + "</div>";
  body += F("<form method=\"POST\" action=\"/auth\">");
  if (!networks.empty()) {
    body += F("<label for=\"ssid\">Réseau Wi-Fi</label><select id=\"ssid\" name=\"ssid\">");
    body += networkOptions(selectedSsid);
    body += F("</select>");
  }
  // Saisie manuelle repliée (réseau masqué ou hors liste) ; dépliée d'office si aucun réseau n'est visible.
  body += networks.empty() ? F("<details open>") : F("<details>");
  body += F("<summary>Mon réseau n'est pas dans la liste</summary>"
            "<label for=\"ssid_manual\">Nom exact du réseau</label>"
            "<input id=\"ssid_manual\" name=\"ssid_manual\" maxlength=\"32\" autocomplete=\"off\" "
            "autocapitalize=\"none\" spellcheck=\"false\">"
            "<p class=\"hint\">Les réseaux 5 GHz ne sont pas pris en charge : choisissez celui sans « 5G ».</p>"
            "<p class=\"hint\"><a href=\"/rescan\">↻ Actualiser la liste des réseaux</a></p></details>"
            "<label for=\"pass\">Mot de passe du Wi-Fi</label>"
            "<input id=\"pass\" name=\"pass\" type=\"password\" maxlength=\"63\" autocomplete=\"off\" "
            "autocapitalize=\"none\" spellcheck=\"false\">"
            "<label class=\"check\"><input type=\"checkbox\" "
            "onchange=\"document.getElementById('pass').type=this.checked?'text':'password'\"> "
            "Afficher le mot de passe</label>"
            "<p class=\"hint\">C'est la clé Wi-Fi de votre box, souvent écrite dessous.</p>"
            "<button type=\"submit\">Connecter la caméra</button></form>");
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
  if (wifiTest == WifiTest::Testing || wifiTest == WifiTest::Succeeded) {
    server->sendHeader("Location", "/result");
    server->send(303);
    return;
  }

  const String manualSsid = server->arg("ssid_manual");
  const String ssid = manualSsid.length() ? manualSsid : server->arg("ssid");
  const String password = server->arg("pass");
  if (!isValidSsid(ssid)) {
    sendForm("Choisissez un réseau dans la liste, ou saisissez son nom.");
    return;
  }
  if (!isValidWifiPassword(password)) {
    sendForm("Le mot de passe d'un Wi-Fi compte entre 8 et 63 caractères. Vérifiez-le sous la box.", ssid);
    return;
  }

  startWifiTest(ssid, password);
  server->sendHeader("Location", "/result");
  server->send(303);
}

// Page d'attente puis résultat. Rafraîchissement HTML (sans JavaScript) : fonctionne aussi dans la
// mini-fenêtre « portail captif » d'iOS et d'Android.
void handleResult() {
  const String ssid = htmlEscape(pending.ssid);
  switch (wifiTest) {
    case WifiTest::Testing:
      server->sendHeader("Refresh", "2");
      sendPage(200, "<h2>⏳ Connexion à " + ssid + "…</h2><p>La caméra vérifie le mot de passe. "
                    "Cela prend quelques secondes.</p><p class=\"hint\">Si cette page ne bouge plus, "
                    "touchez <a href=\"/result\">Actualiser</a>.</p>");
      return;
    case WifiTest::Succeeded:
      sendPage(200, "<h2>✅ Caméra connectée à " + ssid + "</h2><p>C'est terminé : vous pouvez fermer cette "
                    "page. Votre téléphone va revenir tout seul sur votre Wi-Fi.</p><p class=\"hint\">Dans "
                    "une minute, la caméra apparaîtra « En ligne » dans l'application MyCam.</p>");
      return;
    case WifiTest::WrongPassword:
      sendForm("Mot de passe incorrect pour « " + pending.ssid + " ». Vérifiez les majuscules et réessayez.",
               pending.ssid);
      return;
    case WifiTest::NotFound:
      sendForm("La caméra ne capte pas « " + pending.ssid + " ». Rapprochez-la de la box, ou choisissez un "
               "autre réseau.", pending.ssid);
      return;
    case WifiTest::Failed:
      sendForm("La connexion à « " + pending.ssid + " » n'a pas abouti. Vérifiez le mot de passe et que la "
               "box est allumée, puis réessayez.", pending.ssid);
      return;
    case WifiTest::Idle:
      break;
  }
  sendForm();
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
    checkWifiTest();
    if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();
    if (retryHomeWiFiOnTimeout && wifiTest == WifiTest::Idle && millis() - start > AP_TIMEOUT_MS &&
        WiFi.softAPgetStationNum() == 0) {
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
  // Une seule radio : en se connectant à la box, le point d'accès passe sur le canal de la box et le
  // téléphone décroche. On démarre donc sur le canal du réseau le plus fort (en général la box).
  const int32_t channel = networks.empty() ? 1 : networks.front().channel;
  WiFi.softAP(apName.c_str(), identity.apPassword.c_str(), channel);  // mot de passe propre à cette caméra
  delay(500);
  LOGF("Portail de configuration démarré : %s", apName.c_str());

  dnsServer = new DNSServer();
  dnsServer->start(DNS_PORT, "*", WiFi.softAPIP());

  server = new WebServer(80);
  server->on("/", HTTP_ANY, redirectToForm);
  server->on("/auth", HTTP_ANY, handleAuth);
  server->on("/rescan", HTTP_GET, handleRescan);
  server->on("/result", HTTP_GET, handleResult);
  server->on("/generate_204", HTTP_ANY, redirectToForm);        // Android
  server->on("/hotspot-detect.html", HTTP_ANY, redirectToForm); // Apple
  server->on("/fwlink", HTTP_ANY, redirectToForm);              // Windows
  server->onNotFound(redirectToForm);
  // Plus de page /login : la création de comptes n'est plus possible depuis une caméra (audit H6).
  server->begin();
  disconnectHandler = WiFi.onEvent(onStationDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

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
  if (disconnectHandler) {
    WiFi.removeEvent(disconnectHandler);
    disconnectHandler = 0;
  }
  WiFi.softAPdisconnect(true);
}
