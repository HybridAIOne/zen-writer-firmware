// Small drawing helpers shared by the full-screen views (menu, welcome, update).
#pragma once
#include <string>
#include "epd.h"
#include "fonts.h"

namespace draw {

// The full-screen views (welcome, reset, update, celebration) are laid out for the 272-px
// CrowPanel; on a taller panel they sit vertically centred, shifted down by this much.
constexpr int SCREEN_TOP = (epd::HEIGHT - 272) / 2;

void centered(const Font &font, int y, const std::string &s);
void ring(int cx, int cy, int outer, int inner);
void thickLine(int x0, int y0, int x1, int y1, int w);
// A check mark in a circle, centred at (cx, cy).
void checkMark(int cx, int cy);
// A centred title between two fine rules, like a letterhead.
void letterheadTitle(int y, const std::string &title);

}  // namespace draw
