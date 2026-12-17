#include "ota.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include "board.h"
#include "hermes.h"
#include "net.h"
#include "root_ca.h"

namespace ota {

constexpr uint32_t CHECK_EVERY_MS = 6UL * 60 * 60 * 1000;
constexpr uint32_t FIRST_CHECK_IDLE_MS = 30 * 1000;
// Install only when nobody has typed for a while: the screen is taken over for a
// minute and the device restarts.
constexpr uint32_t INSTALL_IDLE_MS = 5 * 60 * 1000;

static std::string offered;
static std::string offeredMd5;
static uint32_t lastCheck = 0;
static bool checkedOnce = false;
static bool failedInstall = false;

const char *version() { return FW_VERSION; }
const std::string &available() { return offered; }

// "1.10.0" > "1.9.2"
static bool newer(const std::string &a, const std::string &b) {
  int x[3] = {0}, y[3] = {0};
  sscanf(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
  sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
  for (int i = 0; i < 3; i++)
    if (x[i] != y[i]) return x[i] > y[i];
  return false;
}

bool check() {
  if (!net::online() || !hermes::paired()) return false;
  lastCheck = millis();
  checkedOnce = true;
  // Name the board: both are ESP32-S3s, and the other board's image would install
  // without complaint and leave a blank screen.
  std::string path = std::string("/zen-writer/firmware?board=") + board::ID;
  net::Response r = net::request("GET", path.c_str(), "", hermes::token());
  if (r.status == 404) {  // nothing published
    offered.clear();
    return true;
  }
  if (!r.ok()) return false;
  JsonDocument doc;
  if (deserializeJson(doc, r.body)) return false;
  // A release for another board would install and leave the screen blank. The CrowPanel
  // also accepts an answer without a board: servers from before boards existed send none.
  std::string forBoard = doc["board"] | "";
  bool legacyOk = forBoard.empty() && std::string(board::ID) == "crowpanel579";
  if (forBoard != board::ID && !legacyOk) {
    Serial.printf("ota: release is for board '%s', not %s; ignored\n", forBoard.c_str(), board::ID);
    offered.clear();
    return true;
  }
  std::string v = doc["version"] | "";
  offered = newer(v, FW_VERSION) ? v : "";
  offeredMd5 = doc["md5"] | "";
  if (!offered.empty()) Serial.printf("ota: %s available (running %s)\n", offered.c_str(), FW_VERSION);
  return true;
}

bool install(const std::function<void(int)> &progress) {
  if (offered.empty() || !net::online() || !hermes::paired()) return false;
  NetworkClientSecure client;
  client.setCACert(ROOT_CA_PEM);
  HTTPClient http;
  http.setTimeout(30000);
  std::string url = std::string("https://") + net::API_HOST + "/api/zen-writer/firmware/download?board=" + board::ID;
  if (!http.begin(client, url.c_str())) return false;
  http.addHeader("Authorization", ("Bearer " + hermes::token()).c_str());
  int status = http.GET();
  int size = http.getSize();
  if (status != 200 || size <= 0 || !Update.begin(size)) {
    Serial.printf("ota: download failed (%d, %d bytes)\n", status, size);
    http.end();
    failedInstall = true;
    return false;
  }
  if (!offeredMd5.empty()) Update.setMD5(offeredMd5.c_str());

  NetworkClient *stream = http.getStreamPtr();
  uint8_t buf[2048];
  int written = 0, lastPercent = -1;
  uint32_t lastData = millis();
  while (written < size && millis() - lastData < 20000) {
    size_t n = stream->available();
    if (!n) {
      delay(5);
      continue;
    }
    n = stream->readBytes(buf, std::min(n, sizeof(buf)));
    if (Update.write(buf, n) != n) break;
    written += n;
    lastData = millis();
    int percent = written * 100 / size;
    if (percent / 10 != lastPercent / 10) {
      lastPercent = percent;
      progress(percent);
    }
  }
  http.end();
  // end(true) also checks the MD5 and only then switches to the new image.
  if (written != size || !Update.end(true)) {
    Serial.printf("ota: install failed: %s\n", Update.errorString());
    Update.abort();
    failedInstall = true;
    return false;
  }
  Serial.printf("ota: installed %s, restarting\n", offered.c_str());
  delay(200);
  ESP.restart();
  return true;
}

void update(uint32_t idleMs, const std::function<void(int)> &progress) {
  if (!net::online() || !hermes::paired()) return;
  bool due = checkedOnce ? millis() - lastCheck > CHECK_EVERY_MS : idleMs > FIRST_CHECK_IDLE_MS;
  if (due) check();
  // One failed attempt is enough until the next restart; retrying in a loop would
  // keep taking the screen away.
  if (!offered.empty() && !failedInstall && idleMs > INSTALL_IDLE_MS) install(progress);
}

}  // namespace ota
