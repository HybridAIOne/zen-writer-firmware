// The board's own buttons: MENU, EXIT and the dial (up / down / press). They work
// like keys, so the menu can be used without the keyboard.
#pragma once
#include "keyboard.h"

namespace buttons {

void begin();
// Next button press as a key event: MENU and EXIT → Esc, dial → Up / Down / Enter.
// Presses are collected in the background, so none is lost while the display refreshes.
bool nextEvent(keyboard::KeyEvent &ev);
// Forgets queued presses (after the boot-time factory reset question).
void flush();
// True while MENU is held (checked at boot for the factory reset).
bool menuHeld();
bool okPressed();
bool exitPressed();
// Adjusts a button event for the editor: on a one-button board the long press opens the
// menu (Esc) instead of typing a new line. No change on the other boards.
void forEditor(keyboard::KeyEvent &ev);

}  // namespace buttons
