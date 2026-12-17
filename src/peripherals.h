// What a board has besides display and buttons: battery, clock, climate sensor.
// On the reTerminal E1001 all three exist; on the CrowPanel none, and every query
// answers "unknown" so callers simply leave the value out.
#pragma once
#include <ctime>

namespace peripherals {

void begin();
// Sets the clock from the internet once Wi-Fi is up (NTP, Europe/Berlin) and
// writes it to the battery-backed RTC. Call from the main loop.
void update();

// Battery charge 0..100 in steps of 5, or -1 when the board has no battery gauge.
int batteryPercent();
// Local time, false while the clock was never set.
bool localTime(struct tm &out);
// Temperature (°C) and relative humidity (%), false without a sensor.
bool climate(float &celsius, float &humidity);

}  // namespace peripherals
