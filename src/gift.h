// A greeting shown once, when a ZEN-Writer that is a present is switched on for the
// first time: a title, a few lines and optionally a dithered picture. It lives in
// files on LittleFS, not in the firmware, so an update over Wi-Fi keeps it; a factory
// reset arms it again (back to the state in which the present was handed over).
//
// Set up over USB with tools/gift.py, which also stores the text as a letter in the
// library, where it can be read again later.
#pragma once
#include <Arduino.h>

namespace gift {

bool pending();     // a greeting exists and has not been shown since it was armed
void markShown();
void arm();         // show it again at the next start (factory reset, tools/gift.py)
void render();      // draws into the frame buffer; the caller refreshes

// Serial command after an STX byte: "<cmd> <len>\n"; for len > 0 the device answers
// "gift: ready <cmd>" and then reads <len> raw bytes.
// Commands: text (JSON {title, text, letterTitle}), image (gift image file),
// noimage, arm, clear. Answers "gift: ok <cmd>" or "gift: error <reason>".
void serialCommand();

}  // namespace gift
