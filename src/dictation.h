// Dictation, sentence by sentence: the device records its microphone, cuts the
// recording at every short pause and sends each piece to Hermes (Whisper) while the
// author keeps talking; the recognised text arrives piece by piece at the cursor.
// Started with "/diktat" + Enter in the editor, ended with Enter, cancelled with Esc.
//
// Opt-in (Menü → Diktieren): the ZEN-Writer is for people who do not want AI, and the
// recording goes to OpenAI. Only boards with a microphone (reTerminal E1001).
#pragma once
#include <cstdint>
#include <string>

namespace dictation {

bool supported();  // the board has a microphone
bool enabled();    // switched on in the menu
void setEnabled(bool on);

// Starts listening. context = the text before the cursor, so the first piece is
// spelled like the text it continues. False if the microphone does not start.
bool start(const std::string &context);
bool recording();  // still listening
bool active();     // listening, or pieces still on their way to Hermes
uint32_t elapsedMs();
// Stops listening; the last piece still goes out and arrives through takeText().
void stop();
// Stops listening and drops what has not been transcribed yet.
void cancel();

// The next recognised piece, in speaking order (once each).
bool takeText(std::string &out);
// A problem to show in the status line (once each).
bool takeNotice(std::string &out);
// Seconds left this month as Hermes last reported them, -1 unknown.
int remainingSeconds();

}  // namespace dictation
