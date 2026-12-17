// Text editor for one library text at a time: word-wrapped, cursor-based, autosaved.
#pragma once
#include <Arduino.h>
#include <string>
#include "keyboard.h"

namespace editor {

void open(int textId);      // saves the current text, then loads this one
int openTextId();
// Applies a key press. Returns true if the screen content changed.
bool handleKey(const keyboard::KeyEvent &ev);

// Slash commands: typed in the text and confirmed with Enter, then removed from it.
enum class Command { None, Dictate };
// The command the last Enter confirmed (once), else None.
Command takeCommand();
// Inserts text at the cursor (UTF-8), with a space before or after where the
// neighbouring characters need one. Used for dictation.
void insertText(const std::string &utf8);
// Up to maxChars of text before the cursor (UTF-8): what a dictation continues.
std::string textBeforeCursor(size_t maxChars);
bool dirty();
uint32_t lastEditMillis();
bool save();
// Draws the editor into the e-paper buffer; statusRight is shown in the status bar.
void render(const char *statusRight);

}  // namespace editor
