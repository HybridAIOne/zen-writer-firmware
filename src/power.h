// Deep sleep after a long pause, on boards with a battery (reTerminal E1001). The
// e-paper keeps its picture without power, so the page stays readable while the chip
// draws almost nothing; a press on one of the device's buttons wakes it (Bluetooth is
// off in deep sleep, so a key on the keyboard cannot).
#pragma once
#include <Arduino.h>

namespace power {

void begin();            // first thing in setup(): holds the power latch where a board has one
bool autoSleep();        // this board sleeps after a pause
bool wokeFromSleep();    // this start is a wake-up from deep sleep
[[noreturn]] void deepSleep();  // waits until no button is held, then sleeps

}  // namespace power
