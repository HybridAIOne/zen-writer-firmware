// Full-screen views outside the editor and the menu.
#pragma once
#include <cstdint>
#include <string>

namespace screens {

// First start, no keyboard paired yet: how to pair it, with the passkey.
void renderWelcome(uint32_t passkey, bool connecting);
// Boot with MENU held: confirm the factory reset with the dial.
void renderResetQuestion();
void renderResetDone();
// Draws and shows the update progress at once (called from inside the download).
void showUpdateProgress(const std::string &version, int percent);

}  // namespace screens
