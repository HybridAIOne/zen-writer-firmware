#include "improv.h"
#include <WiFi.h>
#include <string>
#include <vector>
#include "net.h"

namespace improv {

static const char HEADER[] = "IMPROV";
constexpr size_t HEADER_LEN = 6;
constexpr uint8_t VERSION = 1;
constexpr const char *DEVICE_URL = "https://hermes3000.ai/zen-writer";

enum Type : uint8_t { CURRENT_STATE = 0x01, ERROR_STATE = 0x02, RPC = 0x03, RPC_RESULT = 0x04 };
enum State : uint8_t { READY = 0x02, PROVISIONING = 0x03, PROVISIONED = 0x04 };
enum Error : uint8_t { NONE = 0x00, INVALID_RPC = 0x01, UNKNOWN_RPC = 0x02, UNABLE_TO_CONNECT = 0x03 };
enum Command : uint8_t { WIFI_SETTINGS = 0x01, GET_STATE = 0x02, GET_INFO = 0x03, SCAN = 0x04 };

// Parser: header bytes matched so far, then version, type, length, data, checksum.
static size_t headerPos = 0;
static int field = -1;  // -1: in header; 0 version, 1 type, 2 length, 3 data, 4 checksum
static uint8_t type = 0, length = 0;
static uint8_t data[256];
static size_t dataPos = 0;
static uint8_t sum = 0;
static bool skipNewline = false;  // the browser ends each packet with '\n'

static void send(uint8_t packetType, const std::vector<uint8_t> &payload) {
  std::vector<uint8_t> out(HEADER, HEADER + HEADER_LEN);
  out.push_back(VERSION);
  out.push_back(packetType);
  out.push_back(payload.size());
  out.insert(out.end(), payload.begin(), payload.end());
  uint8_t checksum = 0;
  for (uint8_t b : out) checksum += b;
  out.push_back(checksum);
  out.push_back('\n');
  Serial.write(out.data(), out.size());
  Serial.flush();
}

static void sendState(State state) { send(CURRENT_STATE, {state}); }
static void sendError(Error error) { send(ERROR_STATE, {error}); }

static void sendResult(Command command, const std::vector<std::string> &strings) {
  std::vector<uint8_t> payload{command, 0};
  for (const std::string &s : strings) {
    payload.push_back(s.size());
    payload.insert(payload.end(), s.begin(), s.end());
  }
  payload[1] = payload.size() - 2;
  send(RPC_RESULT, payload);
}

static State currentState() { return net::online() ? PROVISIONED : READY; }

static void handleRpc() {
  if (length < 2 || data[1] != length - 2) return sendError(INVALID_RPC);
  const uint8_t *args = data + 2;
  size_t argsLen = data[1];
  switch (data[0]) {
    case GET_STATE:
      sendState(currentState());
      if (currentState() == PROVISIONED) sendResult(GET_STATE, {DEVICE_URL});
      break;
    case GET_INFO:
      sendResult(GET_INFO, {"ZEN-Writer", FW_VERSION, "ESP32-S3", "ZEN-Writer"});
      break;
    case SCAN: {
      for (const net::Network &n : net::scan())
        sendResult(SCAN, {n.ssid, std::to_string(n.rssi), n.open ? "NO" : "YES"});
      sendResult(SCAN, {});
      break;
    }
    case WIFI_SETTINGS: {
      if (argsLen < 1 || args[0] + 1u > argsLen) return sendError(INVALID_RPC);
      std::string ssid(reinterpret_cast<const char *>(args + 1), args[0]);
      size_t pwAt = 1 + args[0];
      if (pwAt >= argsLen || pwAt + 1 + args[pwAt] > argsLen) return sendError(INVALID_RPC);
      std::string password(reinterpret_cast<const char *>(args + pwAt + 1), args[pwAt]);
      sendState(PROVISIONING);
      if (net::connect(ssid, password)) {
        sendState(PROVISIONED);
        sendResult(WIFI_SETTINGS, {DEVICE_URL});
      } else {
        sendError(UNABLE_TO_CONNECT);
        sendState(READY);
      }
      break;
    }
    default:
      sendError(UNKNOWN_RPC);
  }
}

static void handlePacket() {
  if (type == RPC) handleRpc();
}

size_t feed(uint8_t b, uint8_t *passthrough) {
  if (field < 0) {
    if (skipNewline && headerPos == 0 && b == '\n') {
      skipNewline = false;
      return 0;
    }
    skipNewline = false;
    if (b == static_cast<uint8_t>(HEADER[headerPos])) {
      if (++headerPos == HEADER_LEN) {
        headerPos = 0;
        field = 0;
        sum = 0;
        for (size_t i = 0; i < HEADER_LEN; i++) sum += HEADER[i];
      }
      return 0;
    }
    // Not a packet after all: the bytes held back so far are typed text.
    size_t n = 0;
    for (size_t i = 0; i < headerPos; i++) passthrough[n++] = HEADER[i];
    headerPos = 0;
    if (b == static_cast<uint8_t>(HEADER[0])) {
      headerPos = 1;
    } else {
      passthrough[n++] = b;
    }
    return n;
  }

  if (field == 4) {  // checksum
    field = -1;
    skipNewline = true;
    if (b == sum) handlePacket();
    else sendError(INVALID_RPC);
    return 0;
  }
  sum += b;
  switch (field) {
    case 0:
      field = 1;  // version: any is accepted
      break;
    case 1:
      type = b;
      field = 2;
      break;
    case 2:
      length = b;
      dataPos = 0;
      field = length ? 3 : 4;
      break;
    case 3:
      data[dataPos++] = b;
      if (dataPos == length) field = 4;
      break;
  }
  return 0;
}

}  // namespace improv
