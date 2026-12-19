#include "text.h"
#include "epd.h"
#if defined(BOARD_RETERMINAL_STICKY)
#include "fonts_panel_125.h"
#elif defined(BOARD_PANEL_FONTS)
#include "fonts_panel.h"
#endif

namespace text {

#if defined(BOARD_PANEL_FONTS)
// The panel-resolution face of a font. Fonts are header statics, so every file has its own
// copy: match by metrics, not by address. Unknown fonts (none today) draw scaled up.
static const Font *panelFont(const Font &f) {
  if (f.height == FONT_TEXT.height && f.baseline == FONT_TEXT.baseline) return &FONT_TEXT_PANEL;
  if (f.height == FONT_UI.height && f.baseline == FONT_UI.baseline) return &FONT_UI_PANEL;
  return nullptr;
}
#endif

const Glyph *findGlyph(const Font &font, uint16_t cp) {
  int lo = 0, hi = font.count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    uint16_t c = font.glyphs[mid].cp;
    if (c == cp) return &font.glyphs[mid];
    if (c < cp) lo = mid + 1; else hi = mid - 1;
  }
  return cp == '?' ? &font.glyphs[0] : findGlyph(font, '?');
}

#if defined(BOARD_PANEL_FONTS)
// Panel pixels -> layout pixels, rounded up so a measured run is never narrower than drawn.
static int toLayout(int panel) {
  return (panel * board::SCALE_DEN + board::SCALE_NUM - 1) / board::SCALE_NUM;
}

static const Glyph *panelGlyph(const Font *pf, const Font &font, const Glyph *g) {
  return &pf->glyphs[g - font.glyphs];
}
#endif

int advance(const Font &font, uint16_t cp) {
  const Glyph *g = findGlyph(font, cp);
#if defined(BOARD_PANEL_FONTS)
  if (const Font *pf = panelFont(font)) return toLayout(panelGlyph(pf, font, g)->advance);
#endif
  return g->advance;
}

#if defined(BOARD_PANEL_FONTS)
// One glyph of a panel face with its origin at panel pixel (px, py).
static void drawPanelGlyph(const Font &pf, const Glyph *pg, int px, int py, bool ink) {
  int rb = (pg->width + 7) / 8;
  const uint8_t *pb = pf.bits + pg->offset;
  px += pg->xoff;
  for (int row = 0; row < pf.height; row++)
    for (int col = 0; col < pg->width; col++)
      if (pb[row * rb + col / 8] & (0x80 >> (col % 8))) epd::setPanelPixel(px + col, py + row, ink);
}
#endif

int drawGlyph(const Font &font, int x, int y, uint16_t cp, bool ink) {
  const Glyph *g = findGlyph(font, cp);
#if defined(BOARD_PANEL_FONTS)
  // Layout in font's metrics, ink from the panel face at panel resolution: same codepoint
  // order, so the glyph sits at the same index.
  if (const Font *pf = panelFont(font)) {
    drawPanelGlyph(*pf, panelGlyph(pf, font, g), epd::toPanel(x), epd::toPanel(y), ink);
    return toLayout(panelGlyph(pf, font, g)->advance);
  }
#endif
  int rowBytes = (g->width + 7) / 8;
  const uint8_t *bits = font.bits + g->offset;
  for (int row = 0; row < font.height; row++)
    for (int col = 0; col < g->width; col++)
      if (bits[row * rowBytes + col / 8] & (0x80 >> (col % 8)))
        epd::setPixel(x + g->xoff + col, y + row, ink);
  return g->advance;
}

// Iterates over the codepoints of a UTF-8 string (BMP only; invalid bytes become '?').
template <typename F>
static void forEachCodepoint(const char *s, F f) {
  const uint8_t *p = reinterpret_cast<const uint8_t *>(s);
  while (*p) {
    uint32_t cp;
    if (*p < 0x80) {
      cp = *p++;
    } else if ((*p & 0xE0) == 0xC0 && p[1]) {
      cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
      p += 2;
    } else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
      cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
      p += 3;
    } else {
      cp = '?';
      p++;
      while ((*p & 0xC0) == 0x80) p++;
    }
    f(static_cast<uint16_t>(cp));
  }
}

// A run of text keeps its pen in panel pixels on a scaled board, so the letter spacing is
// the panel face's own; per-glyph layout positions would round every advance.
int drawRun(const Font &font, int x, int y, const uint16_t *cps, size_t n, bool ink) {
#if defined(BOARD_PANEL_FONTS)
  if (const Font *pf = panelFont(font)) {
    int start = epd::toPanel(x), pen = start, py = epd::toPanel(y);
    for (size_t i = 0; i < n; i++) {
      const Glyph *pg = panelGlyph(pf, font, findGlyph(font, cps[i]));
      drawPanelGlyph(*pf, pg, pen, py, ink);
      pen += pg->advance;
    }
    return toLayout(pen - start);
  }
#endif
  int start = x;
  for (size_t i = 0; i < n; i++) x += drawGlyph(font, x, y, cps[i], ink);
  return x - start;
}

int runWidth(const Font &font, const uint16_t *cps, size_t n) {
#if defined(BOARD_PANEL_FONTS)
  if (const Font *pf = panelFont(font)) {
    int w = 0;
    for (size_t i = 0; i < n; i++) w += panelGlyph(pf, font, findGlyph(font, cps[i]))->advance;
    return toLayout(w);
  }
#endif
  int w = 0;
  for (size_t i = 0; i < n; i++) w += advance(font, cps[i]);
  return w;
}

int drawString(const Font &font, int x, int y, const char *utf8, bool ink) {
  std::vector<uint16_t> cps;
  forEachCodepoint(utf8, [&](uint16_t cp) { cps.push_back(cp); });
  return drawRun(font, x, y, cps.data(), cps.size(), ink);
}

int stringWidth(const Font &font, const char *utf8) {
  std::vector<uint16_t> cps;
  forEachCodepoint(utf8, [&](uint16_t cp) { cps.push_back(cp); });
  return runWidth(font, cps.data(), cps.size());
}

std::vector<uint16_t> decodeUtf8(const std::string &s) {
  std::vector<uint16_t> out;
  out.reserve(s.size());
  forEachCodepoint(s.c_str(), [&](uint16_t cp) { out.push_back(cp); });
  return out;
}

std::string encodeUtf8(const std::vector<uint16_t> &cps) {
  std::string out;
  out.reserve(cps.size());
  for (uint16_t cp : cps) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }
  return out;
}

}  // namespace text
