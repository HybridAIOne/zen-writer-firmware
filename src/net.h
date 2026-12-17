// Wi-Fi and HTTPS requests to the Hermes 3000 API.
#pragma once
#include <Arduino.h>
#include <string>
#include <vector>

namespace net {

constexpr const char *API_HOST = "hermes3000.ai";

struct Network {
  std::string ssid;
  int rssi;
  bool open;
};

struct Response {
  int status;  // HTTP status, or negative on connection errors
  std::string body;
  bool ok() const { return status >= 200 && status < 300; }
};

// Connects with the stored credentials, if any (in the background).
void begin();
bool online();
std::string ssid();
// Scans for networks (blocks ~3 s), strongest first, one entry per name.
std::vector<Network> scan();
// Connects and, on success, stores the credentials. Blocks up to timeoutMs.
bool connect(const std::string &ssid, const std::string &password, uint32_t timeoutMs = 15000);
void forget();

// JSON request to https://API_HOST/api<path>. token may be empty.
Response request(const char *method, const std::string &path, const std::string &json,
                 const std::string &token);
// Same with a binary body (the dictation's WAV) and its own timeout: an upload of a
// minute of audio plus the transcription takes longer than a JSON call.
Response requestBinary(const char *method, const std::string &path, const uint8_t *body, size_t size,
                       const char *contentType, const std::string &token, uint32_t timeoutMs);

}  // namespace net
