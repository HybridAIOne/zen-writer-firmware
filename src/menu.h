// The menu behind Esc: texts and books, Wi-Fi, Hermes pairing.
#pragma once
#include "keyboard.h"

namespace menu {

enum class Result {
  Stay,       // still in the menu
  Close,      // back to the editor (same text)
  OpenText,   // back to the editor with library::currentTextId()
  FullRefresh, // back to the editor, with a full refresh
  Demo         // play the demo (Vorführmodus)
};

void open();
// The language choice on a new device's first start (Deutsch / English). Choosing closes
// the menu (Result::Close); the welcome screen follows in that language.
void openLanguage();
// Applies a key press; *changed is set when the menu needs redrawing.
Result handleKey(const keyboard::KeyEvent &ev, bool *changed);
// Runs slow work (Wi-Fi scan, network calls) after its "please wait" screen is
// on the display; returns true if the menu needs redrawing.
bool tick();
// What that slow work decided (e.g. OpenText for a fetched chapter); Stay if nothing.
Result takePendingResult();
void render();

}  // namespace menu
