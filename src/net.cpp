#include "net.h"
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <WiFi.h>
#include <algorithm>
#include "ota.h"
#include "root_ca.h"

namespace net {

constexpr const char *USER_AGENT = "Hermes3000/" FW_VERSION " (zenwriter; CrowPanel 5.79)";

static Preferences prefs;

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  prefs.begin("wifi", false);
  String ssid = prefs.getString("ssid", "");
  if (ssid.length()) WiFi.begin(ssid.c_str(), prefs.getString("pass", "").c_str());
}

bool online() { return WiFi.status() == WL_CONNECTED; }

std::string ssid() {
  if (online()) return WiFi.SSID().c_str();
  return prefs.getString("ssid", "").c_str();
}

std::vector<Network> scan() {
  std::vector<Network> out;
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    std::string name = WiFi.SSID(i).c_str();
    if (name.empty()) continue;
    auto same = std::find_if(out.begin(), out.end(), [&](const Network &x) { return x.ssid == name; });
    if (same != out.end()) {
      same->rssi = std::max(same->rssi, (int)WiFi.RSSI(i));
      continue;
    }
    out.push_back({name, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();
  std::sort(out.begin(), out.end(), [](const Network &a, const Network &b) { return a.rssi > b.rssi; });
  return out;
}

bool connect(const std::string &ssid, const std::string &password, uint32_t timeoutMs) {
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), password.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(100);
  Serial.printf("net: wifi %s %s\n", ssid.c_str(), online() ? "connected" : "failed");
  if (!online()) return false;
  prefs.putString("ssid", ssid.c_str());
  prefs.putString("pass", password.c_str());
  return true;
}

void forget() {
  prefs.remove("ssid");
  prefs.remove("pass");
  WiFi.disconnect();
}

Response request(const char *method, const std::string &path, const std::string &json,
                 const std::string &token) {
  if (!online()) return {-1, ""};
  NetworkClientSecure client;
  client.setCACert(ROOT_CA_PEM);
  HTTPClient http;
  http.setTimeout(15000);
  http.setUserAgent(USER_AGENT);
  std::string url = std::string("https://") + API_HOST + "/api" + path;
  if (!http.begin(client, url.c_str())) return {-2, ""};
  http.addHeader("Accept", "application/json");
  if (!json.empty()) http.addHeader("Content-Type", "application/json");
  if (!token.empty()) http.addHeader("Authorization", ("Bearer " + token).c_str());
  int status = http.sendRequest(method, (uint8_t *)json.data(), json.size());
  Response r{status, status > 0 ? http.getString().c_str() : ""};
  http.end();
  Serial.printf("net: %s %s -> %d\n", method, path.c_str(), status);
  return r;
}

Response requestBinary(const char *method, const std::string &path, const uint8_t *body, size_t size,
                       const char *contentType, const std::string &token, uint32_t timeoutMs) {
  if (!online()) return {-1, ""};
  NetworkClientSecure client;
  client.setCACert(ROOT_CA_PEM);
  HTTPClient http;
  http.setTimeout(timeoutMs);
  http.setUserAgent(USER_AGENT);
  std::string url = std::string("https://") + API_HOST + "/api" + path;
  if (!http.begin(client, url.c_str())) return {-2, ""};
  http.addHeader("Accept", "application/json");
  http.addHeader("Content-Type", contentType);
  if (!token.empty()) http.addHeader("Authorization", ("Bearer " + token).c_str());
  int status = http.sendRequest(method, const_cast<uint8_t *>(body), size);
  Response r{status, status > 0 ? http.getString().c_str() : ""};
  http.end();
  Serial.printf("net: %s %s (%u bytes) -> %d\n", method, path.c_str(), (unsigned)size, status);
  return r;
}

}  // namespace net
