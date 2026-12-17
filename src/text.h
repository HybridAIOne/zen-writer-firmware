// Text rendering with the generated bitmap fonts, plus small UTF-8 helpers.
#pragma once
#include <Arduino.h>
#include <string>
#include <vector>
#include "fonts.h"

namespace text {

const Glyph *findGlyph(const Font &font, uint16_t cp);  // falls back to '?'
int advance(const Font &font, uint16_t cp);
// Draws one glyph with its line box top at y; returns the advance. ink = false draws
// white, for text on a black background.
int drawGlyph(const Font &font, int x, int y, uint16_t cp, bool ink = true);
int drawString(const Font &font, int x, int y, const char *utf8, bool ink = true);
int stringWidth(const Font &font, const char *utf8);
// A run of codepoints, drawn and measured as one piece: on a scaled panel (LilyGo) the
// letter spacing stays even, which glyph-by-glyph drawing with layout advances cannot do.
int drawRun(const Font &font, int x, int y, const uint16_t *cps, size_t n, bool ink = true);
int runWidth(const Font &font, const uint16_t *cps, size_t n);

std::vector<uint16_t> decodeUtf8(const std::string &s);
std::string encodeUtf8(const std::vector<uint16_t> &cps);

}  // namespace text
