// Improv Serial (improv-wifi.com/serial): the browser installer on
// hermes3000.ai/zen-writer/installieren (ESP Web Tools) asks the device over USB
// which firmware it runs and can hand it the Wi-Fi credentials.
#pragma once
#include <Arduino.h>

namespace improv {

// Feeds one byte from the USB serial port. Returns the number of bytes (0–7) that
// are not part of an Improv packet and belong to the debug text input; they are
// written to `passthrough`. Packets are answered right here.
size_t feed(uint8_t b, uint8_t *passthrough);

}  // namespace improv
