// BLE HID host for a Bluetooth (LE) keyboard, with German QWERTZ mapping.
#pragma once
#include <Arduino.h>

namespace keyboard {

enum class State { Scanning, Connecting, Connected };

// HID usage IDs of the non-character keys the editor cares about
enum Usage : uint8_t {
  KEY_ENTER = 0x28, KEY_ESC = 0x29, KEY_BACKSPACE = 0x2A, KEY_TAB = 0x2B,
  KEY_CAPSLOCK = 0x39, KEY_HOME = 0x4A, KEY_PAGEUP = 0x4B, KEY_DELETE = 0x4C,
  KEY_END = 0x4D, KEY_PAGEDOWN = 0x4E, KEY_RIGHT = 0x4F, KEY_LEFT = 0x50,
  KEY_DOWN = 0x51, KEY_UP = 0x52, KEY_KP_ENTER = 0x58,
};

enum Modifier : uint8_t {
  MOD_LCTRL = 0x01, MOD_LSHIFT = 0x02, MOD_LALT = 0x04, MOD_LGUI = 0x08,
  MOD_RCTRL = 0x10, MOD_RSHIFT = 0x20, MOD_RALT = 0x40, MOD_RGUI = 0x80,
};

struct KeyEvent {
  uint8_t usage;
  uint8_t mods;
  uint16_t ch;  // mapped character, 0 if the key produces none
};

void begin();
// Drives scanning/connecting; call from loop(). May block for a few seconds while connecting.
void update();
State state();
const char *deviceName();
// Passkey to type on the keyboard if it asks for one during pairing.
uint32_t passkey();
// True while connecting a keyboard without a bond: it will ask for the passkey.
bool pairingNew();
// Returns the next key press (including auto-repeat), false if none is pending.
bool nextEvent(KeyEvent &ev);
// True while any key is held (used to defer slow display updates).
bool keyHeld();
void forgetBonds();
// True once a keyboard has been paired (it reconnects by itself).
bool hasBond();

}  // namespace keyboard
