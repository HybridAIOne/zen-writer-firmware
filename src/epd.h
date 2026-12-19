// E-paper driver interface. Implementations: epd.cpp (CrowPanel 5.79", 2x SSD1683),
// epd_uc8179.cpp (reTerminal E1001), epd_ssd1677.cpp (reTerminal Sticky) and epd_t5s3.cpp (LilyGo T5 4.7" S3); board.h picks the board.
#pragma once
#include <Arduino.h>
#include "board.h"

namespace epd {

// Layout pixels: the panel's divided by board::SCALE_NUM / SCALE_DEN (1 on most boards).
constexpr int WIDTH = board::DISPLAY_WIDTH * board::SCALE_DEN / board::SCALE_NUM;
constexpr int HEIGHT = board::DISPLAY_HEIGHT * board::SCALE_DEN / board::SCALE_NUM;
// Layout coordinate -> panel coordinate.
constexpr int toPanel(int v) { return v * board::SCALE_NUM / board::SCALE_DEN; }

void begin();
void clearBuffer(bool white = true);
void setPixel(int x, int y, bool black);
// One panel pixel, in panel coordinates (toPanel). Same as setPixel on unscaled boards.
void setPanelPixel(int x, int y, bool black);
void fillRect(int x, int y, int w, int h, bool black);
// Draws a row-major 1bpp bitmap (MSB first, 1 = white) at (x0, y0).
void drawBitmap(const uint8_t *bmp, int x0, int y0, int w, int h);

// Full update: flashes the panel, clears ghosting (~3 s).
void fullRefresh();
// Partial update: fast and calm, but new ink comes out grey and ghosting builds up over time.
// strong = one pass with the long waveform instead: full contrast at once, but the whole
// panel pulses once — right for menus, where a settle pass afterwards would make large
// black areas (the selection bar) visibly jump back and forth.
void partialRefresh(bool strong = false);
// Redrives the current image with the strong waveform so it reaches full contrast. The whole
// panel pulses briefly, so call it in pauses, not on every keystroke.
void settle();
// Debug: writes the frame buffer to Serial as hex rows ("FB w h" ... "FBEND"); a set bit is white.
// CrowPanel and LilyGo.
void dump();
// Puts the controller into deep sleep; the next refresh re-initializes it.
void sleep();

}  // namespace epd
