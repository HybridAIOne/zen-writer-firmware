#include "draw.h"
#include <algorithm>
#include <cstdlib>
#include "epd.h"
#include "text.h"

namespace draw {

void centered(const Font &font, int y, const std::string &s) {
  int w = text::stringWidth(font, s.c_str());
  text::drawString(font, (epd::WIDTH - w) / 2, y, s.c_str());
}

void ring(int cx, int cy, int outer, int inner) {
  for (int y = -outer; y <= outer; y++)
    for (int x = -outer; x <= outer; x++) {
      int d = x * x + y * y;
      if (d <= outer * outer && d >= inner * inner) epd::setPixel(cx + x, cy + y, true);
    }
}

// Drawn as overlapping squares.
void thickLine(int x0, int y0, int x1, int y1, int w) {
  int steps = std::max(std::max(abs(x1 - x0), abs(y1 - y0)), 1);
  for (int i = 0; i <= steps; i++) {
    int x = x0 + (x1 - x0) * i / steps;
    int y = y0 + (y1 - y0) * i / steps;
    epd::fillRect(x - w / 2, y - w / 2, w, w, true);
  }
}

void checkMark(int cx, int cy) {
  ring(cx, cy, 42, 39);
  thickLine(cx - 19, cy + 1, cx - 6, cy + 15, 5);
  thickLine(cx - 6, cy + 15, cx + 21, cy - 15, 5);
}

void letterheadTitle(int y, const std::string &title) {
  int cx = epd::WIDTH / 2;
  int w = text::stringWidth(FONT_TEXT, title.c_str());
  int ruleY = y + 15;
  centered(FONT_TEXT, y, title);
  epd::fillRect(cx - w / 2 - 90, ruleY, 70, 1, true);
  epd::fillRect(cx + w / 2 + 20, ruleY, 70, 1, true);
  epd::fillRect(cx - w / 2 - 98, ruleY - 2, 5, 5, true);
  epd::fillRect(cx + w / 2 + 93, ruleY - 2, 5, 5, true);
}

}  // namespace draw
