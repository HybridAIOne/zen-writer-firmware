#include "hermes.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include "net.h"
#include "ota.h"

namespace hermes {

static Preferences prefs;
static std::string deviceToken;
static std::string accountEmail;

void begin() {
  prefs.begin("hermes", false);
  deviceToken = prefs.getString("token", "").c_str();
  accountEmail = prefs.getString("email", "").c_str();
}

bool paired() { return !deviceToken.empty(); }
std::string email() { return accountEmail; }
const std::string &token() { return deviceToken; }

PairResult pair(const std::string &code) {
  if (!net::online()) return PairResult::Offline;
  JsonDocument body;
  body["code"] = code;
  body["platform"] = "zenwriter";
  body["deviceName"] = "ZEN-Writer";
  body["appVersion"] = FW_VERSION;
  std::string json;
  serializeJson(body, json);
  net::Response r = net::request("POST", "/auth/device-link/claim", json, "");
  if (r.status == 400) return PairResult::InvalidCode;
  if (!r.ok()) return r.status < 0 ? PairResult::Offline : PairResult::Failed;

  JsonDocument doc;
  if (deserializeJson(doc, r.body) || !doc["token"].is<const char *>()) return PairResult::Failed;
  deviceToken = doc["token"].as<std::string>();
  accountEmail = doc["user"]["email"] | "";
  prefs.putString("token", deviceToken.c_str());
  prefs.putString("email", accountEmail.c_str());
  return PairResult::Ok;
}

void unpair() {
  deviceToken.clear();
  accountEmail.clear();
  prefs.remove("token");
  prefs.remove("email");
}

bool refresh() {
  if (!paired() || !net::online()) return false;
  net::Response r = net::request("GET", "/auth/refresh", "", deviceToken);
  if (r.status == 401) {
    tokenRejected();
    return false;
  }
  if (!r.ok()) return false;
  JsonDocument doc;
  if (deserializeJson(doc, r.body) || !doc["token"].is<const char *>()) return false;
  deviceToken = doc["token"].as<std::string>();
  prefs.putString("token", deviceToken.c_str());
  return true;
}

void tokenRejected() {
  Serial.println("hermes: token rejected, unpairing");
  unpair();
}

}  // namespace hermes
