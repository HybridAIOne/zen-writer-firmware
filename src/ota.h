// Firmware updates over Wi-Fi, served by Hermes to paired devices
// (GET /api/zen-writer/firmware, see tools/release_firmware.py).
#pragma once
#include <functional>
#include <string>

#ifndef FW_VERSION
#define FW_VERSION "0.0.0"
#endif

namespace ota {

const char *version();
// Version Hermes offers if newer than this one, else "". Cached from the last check.
const std::string &available();
// Asks Hermes for the current version (one HTTPS request). False if offline or unpaired.
bool check();
// Checks now and then and installs an update once the writer has been away a while;
// call from loop() with the time since the last key press.
void update(uint32_t idleMs, const std::function<void(int percent)> &progress);
// Downloads, verifies and installs the available version, then restarts. Returns
// only on failure.
bool install(const std::function<void(int percent)> &progress);

}  // namespace ota
