#include "demo.h"
#include <Arduino.h>
#include <vector>
#include "demo_frames.h"
#include "epd.h"
#include "lang.h"
#include "ota.h"
#include "text.h"

namespace demo {

constexpr int LINE_PITCH = 30;
constexpr int LINES_PER_PAGE = DEMO_LEFT_H / LINE_PITCH;

// Demo language: the device's language (German or English); a build can pin it with
// DEMO_LANG_EN or DEMO_LANG_FR (see the environments in platformio.ini).
// '\b' is a backspace: the demo makes a typo and corrects it.
static const char *const SCRIPT_EN =
    "The first sentence is always the hardest. So I simply begin, word by word, "
    "without distractino\b\bon. No inbox, no notifications \xE2\x80\x93 just the keys, "
    "the quiet paper and my thoughts.\n\nHermes 3000 is listening.";
static const char *const SCRIPT_DE =
    "Der erste Satz ist immer der schwerste. Also fange ich einfach an, Wort f\xC3\xBCr Wort, "
    "ohne Ablenkugn\b\bng. Kein Postfach, keine Benachrichtigungen \xE2\x80\x93 nur die Tasten, "
    "das leise Papier und meine Gedanken.\n\nHermes 3000 h\xC3\xB6rt zu.";
#if defined(DEMO_LANG_FR)
static const char *const SCRIPT_FR =
    "La premi\xC3\xA8re phrase est toujours la plus difficile. Alors je commence, mot apr\xC3\xA8s mot, "
    "sans distractino\b\bon. Pas de messagerie, pas de notifications \xE2\x80\x93 seulement les touches, "
    "le papier silencieux et mes pens\xC3\xA9" "es.\n\nHermes 3000 vous \xC3\xA9" "coute.";
static const uint8_t *splash() { return DEMO_SPLASH_FR; }
static const char *scriptText() { return SCRIPT_FR; }
#elif defined(DEMO_LANG_EN)
static const uint8_t *splash() { return DEMO_SPLASH_EN; }
static const char *scriptText() { return SCRIPT_EN; }
#else
static const uint8_t *splash() { return lang::en() ? DEMO_SPLASH_EN : DEMO_SPLASH_DE; }
static const char *scriptText() { return lang::en() ? SCRIPT_EN : SCRIPT_DE; }
#endif

static bool (*stopRequested)() = nullptr;

// Waits, polling for a stop request. Returns true if asked to stop.
static bool pause(uint32_t ms) {
  uint32_t end = millis() + ms;
  do {
    if (stopRequested()) return true;
    delay(20);
  } while (millis() < end);
  return false;
}

// The demo frames are 792x272, the CrowPanel's size; a larger panel shows them centred.
// A scaled panel (LilyGo: layout 640 wide) gets frame and typed text 1:1 in panel pixels,
// exactly as on the CrowPanel, just smaller — scaled up they would not fit.
constexpr bool PANEL_PIXELS = board::SCALE_NUM != board::SCALE_DEN;
constexpr int AREA_W = PANEL_PIXELS ? board::DISPLAY_WIDTH : epd::WIDTH;
constexpr int AREA_H = PANEL_PIXELS ? board::DISPLAY_HEIGHT : epd::HEIGHT;
constexpr int FRAME_W = 792, FRAME_H = 272;
constexpr int FRAME_X = (AREA_W - FRAME_W) / 2;
constexpr int FRAME_Y = (AREA_H - FRAME_H) / 2;

static void pixel(int x, int y, bool black) {
  if (PANEL_PIXELS) epd::setPanelPixel(x, y, black); else epd::setPixel(x, y, black);
}

static void drawFrame(const uint8_t *frame) {
  if (!PANEL_PIXELS) {
    epd::drawBitmap(frame, FRAME_X, FRAME_Y, FRAME_W, FRAME_H);
    return;
  }
  constexpr int rowBytes = (FRAME_W + 7) / 8;
  for (int y = 0; y < FRAME_H; y++)
    for (int x = 0; x < FRAME_W; x++)
      pixel(FRAME_X + x, FRAME_Y + y, !(frame[y * rowBytes + x / 8] & (0x80 >> (x % 8))));
}

// The book's text in the frame's own pixels: the 1x font, glyph by glyph.
static int glyphWidth(uint16_t cp) { return text::findGlyph(FONT_TEXT, cp)->advance; }

static int drawText(int x, int y, const uint16_t *cps, size_t n) {
  if (!PANEL_PIXELS) return text::drawRun(FONT_TEXT, x, y, cps, n);
  int start = x;
  for (size_t i = 0; i < n; i++) {
    const Glyph *g = text::findGlyph(FONT_TEXT, cps[i]);
    int rowBytes = (g->width + 7) / 8;
    const uint8_t *bits = FONT_TEXT.bits + g->offset;
    for (int row = 0; row < FONT_TEXT.height; row++)
      for (int col = 0; col < g->width; col++)
        if (bits[row * rowBytes + col / 8] & (0x80 >> (col % 8))) pixel(x + g->xoff + col, y + row, true);
    x += g->advance;
  }
  return x - start;
}

static void show(const uint8_t *frame, bool full) {
  epd::clearBuffer(true);
  drawFrame(frame);
  if (full) epd::fullRefresh(); else epd::partialRefresh();
}

struct Line {
  size_t start, end;
};

static std::vector<Line> wrap(const std::vector<uint16_t> &t, int width) {
  std::vector<Line> lines;
  size_t start = 0, lastBreak = 0;
  int x = 0;
  for (size_t i = 0; i < t.size(); i++) {
    if (t[i] == '\n') {
      lines.push_back({start, i});
      start = lastBreak = i + 1;
      x = 0;
      continue;
    }
    int w = glyphWidth(t[i]);
    if (x + w > width && i > start && t[i] != ' ') {
      size_t breakAt = lastBreak > start ? lastBreak : i;
      lines.push_back({start, breakAt});
      start = breakAt;
      x = 0;
      for (size_t j = start; j < i; j++) x += glyphWidth(t[j]);
    }
    x += w;
    if (t[i] == ' ') lastBreak = i + 1;
  }
  lines.push_back({start, t.size()});
  return lines;
}

// Draws the open book with the typed text flowing from the left page to the right one.
static void drawBook(const std::vector<uint16_t> &typed) {
  drawFrame(DEMO_BOOK);
  auto lines = wrap(typed, DEMO_LEFT_W);
  for (size_t li = 0; li < lines.size() && li < 2 * LINES_PER_PAGE; li++) {
    bool left = li < LINES_PER_PAGE;
    int x = FRAME_X + (left ? DEMO_LEFT_X : DEMO_RIGHT_X);
    int y = FRAME_Y + (left ? DEMO_LEFT_Y : DEMO_RIGHT_Y) + (li % LINES_PER_PAGE) * LINE_PITCH;
    x += drawText(x, y, typed.data() + lines[li].start, lines[li].end - lines[li].start);
    if (li == lines.size() - 1)  // cursor
      for (int cy = y + 2; cy < y + 1 + FONT_TEXT.height; cy++) pixel(x + 1, cy, true), pixel(x + 2, cy, true);
  }
}

// Human-ish typing rhythm: longer pauses after words, punctuation and paragraphs.
static uint32_t delayAfter(uint16_t c) {
  uint32_t d = random(60, 150);
  if (c == ' ') d += 60;
  if (c == ',' || c == 0x2013) d += 250;
  if (c == '.') d += 600;
  if (c == '\n') d += 700;
  if (c == '\b') d += 200;
  return d;
}

static bool typeScript() {
  std::vector<uint16_t> script = text::decodeUtf8(scriptText());
  std::vector<uint16_t> typed;
  size_t next = 0;
  uint32_t due = millis();
  while (next < script.size()) {
    // Apply every keystroke that is due; the refresh below takes longer than one keystroke.
    while (next < script.size() && millis() >= due) {
      uint16_t c = script[next++];
      if (c == '\b') {
        if (!typed.empty()) typed.pop_back();
      } else {
        typed.push_back(c);
      }
      due += delayAfter(c);
    }
    drawBook(typed);
    epd::partialRefresh();
    if (stopRequested()) return true;
    // Use the longer pauses (after sentences, paragraphs) to bring the text to full contrast.
    if (due > millis() + 500) epd::settle();
    if (millis() < due && pause(due - millis())) return true;
  }
  epd::settle();
  return false;
}

void showSplash() {
  epd::clearBuffer(true);
  drawFrame(splash());
  // Small, bottom right: which firmware is running (shows that an update arrived).
  std::string v = std::string("Version ") + ota::version();
  text::drawString(FONT_UI, epd::WIDTH - 18 - text::stringWidth(FONT_UI, v.c_str()), epd::HEIGHT - 24, v.c_str());
  epd::fullRefresh();
}

bool run(bool (*shouldStop)()) {
  stopRequested = shouldStop;
  epd::clearBuffer(true);
  show(splash(), true);
  if (pause(5000)) return true;

  // One full refresh at the scene change: fading out the splash with partial refreshes
  // instead left the panel in a state where the typing flickered noticeably.
  show(DEMO_BOOK, true);
  if (pause(1500)) return true;

  if (typeScript()) return true;
  return pause(10000);
}

}  // namespace demo
