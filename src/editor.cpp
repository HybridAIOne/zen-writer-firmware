#include "editor.h"
#include "lang.h"
#include <algorithm>
#include <cstring>
#include <vector>
#include "epd.h"
#include "library.h"
#include "text.h"

namespace editor {

using keyboard::KeyEvent;

// Text is held as UTF-16 code units; large buffers land in PSRAM (8 MB).
constexpr size_t MAX_CHARS = 300000;

// Layout, derived from the panel size: 7 lines on the 272-px CrowPanel, 14 on the
// 480-px reTerminal. The taller panel gets wider margins so a line stays readable.
constexpr int MARGIN_X = epd::HEIGHT > 300 ? 56 : 22;
constexpr int TEXT_TOP = 8;
constexpr int LINE_PITCH = 31;
constexpr int STATUS_LINE_Y = epd::HEIGHT - 27;
constexpr int STATUS_TEXT_Y = epd::HEIGHT - 22;
constexpr int VISIBLE_LINES = (STATUS_LINE_Y - 2 * TEXT_TOP) / LINE_PITCH;
constexpr int TEXT_WIDTH = epd::WIDTH - 2 * MARGIN_X;
constexpr int TAB_SPACES = 4;

struct Line {
  size_t start, end;  // [start, end) into doc; end excludes a terminating '\n'
};

static std::vector<uint16_t> doc;
static size_t cursor = 0;
static int desiredX = -1;  // sticky column for up/down, -1 = unset
static int scrollTop = 0;
static bool isDirty = false;
static uint32_t lastEdit = 0;
static bool full = false;  // last insert was rejected because the document is full
static int openId = 0;     // library text being edited
// Read-only context above the text: the end of the Hermes chapter it continues.
static std::vector<uint16_t> context;
constexpr int CONTEXT_LINES = 4;
constexpr int CONTEXT_PITCH = 21;

static int charWidth(uint16_t cp) { return text::advance(FONT_TEXT, cp); }

// Word wrap of t in the given font to TEXT_WIDTH.
static std::vector<Line> wrap(const std::vector<uint16_t> &t, const Font &font) {
  auto charWidth = [&](uint16_t cp) { return text::advance(font, cp); };
  const std::vector<uint16_t> &doc = t;
  std::vector<Line> lines;
  size_t start = 0, lastBreak = 0;
  int x = 0;
  for (size_t i = 0; i < doc.size(); i++) {
    uint16_t c = doc[i];
    if (c == '\n') {
      lines.push_back({start, i});
      start = lastBreak = i + 1;
      x = 0;
      continue;
    }
    int w = charWidth(c);
    if (x + w > TEXT_WIDTH && i > start && c != ' ') {
      // Wrap after the last space on this line, or hard-wrap a word that is too long.
      size_t breakAt = lastBreak > start ? lastBreak : i;
      lines.push_back({start, breakAt});
      start = breakAt;
      x = 0;
      for (size_t j = start; j < i; j++) x += charWidth(doc[j]);
    }
    x += w;
    if (c == ' ') lastBreak = i + 1;
  }
  lines.push_back({start, doc.size()});
  return lines;
}

static std::vector<Line> layout() { return wrap(doc, FONT_TEXT); }

static int lineOf(const std::vector<Line> &lines, size_t pos) {
  int i = lines.size() - 1;
  while (i > 0 && lines[i].start > pos) i--;
  return i;
}

static int xOf(const Line &line, size_t pos) {
  size_t end = std::min(std::max(pos, line.start), line.end);
  return text::runWidth(FONT_TEXT, doc.data() + line.start, end - line.start);
}

static size_t posAtX(const Line &line, int targetX) {
  int x = 0;
  for (size_t i = line.start; i < line.end; i++) {
    int w = charWidth(doc[i]);
    if (x + w / 2 >= targetX) return i;
    x += w;
  }
  return line.end;
}

static void markEdited() {
  isDirty = true;
  lastEdit = millis();
  desiredX = -1;
}

static void insert(uint16_t c) {
  if (doc.size() >= MAX_CHARS) {
    full = true;
    return;
  }
  doc.insert(doc.begin() + cursor, c);
  cursor++;
  markEdited();
}

static Command pendingCommand = Command::None;

// "/diktat" or "/diktieren" directly before the cursor: removed, and true. Also right
// after punctuation ("today?/diktat"), but not glued to a letter or digit
// ("und/diktat", a URL), where it is text.
static bool takeSlashWord() {
  static const char *const WORDS[] = {"/diktat", "/diktieren", "/dictate"};
  for (const char *w : WORDS) {
    size_t n = strlen(w);
    if (cursor < n) continue;
    size_t from = cursor - n;
    if (from > 0 && (isalnum(doc[from - 1] < 128 ? doc[from - 1] : 'a'))) continue;
    bool match = true;
    for (size_t i = 0; i < n && match; i++) {
      uint16_t c = doc[from + i];
      match = (c < 128 ? tolower(c) : c) == (uint8_t)w[i];
    }
    if (!match) continue;
    doc.erase(doc.begin() + from, doc.begin() + cursor);
    cursor = from;
    markEdited();
    return true;
  }
  return false;
}

Command takeCommand() {
  Command c = pendingCommand;
  pendingCommand = Command::None;
  return c;
}

static bool isSpace(uint16_t c) { return c == ' ' || c == '\n'; }
static bool isClosingPunct(uint16_t c) {
  return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == ')';
}

void insertText(const std::string &utf8) {
  std::vector<uint16_t> t = text::decodeUtf8(utf8);
  while (!t.empty() && isSpace(t.front())) t.erase(t.begin());
  while (!t.empty() && isSpace(t.back())) t.pop_back();
  if (t.empty()) return;
  full = false;
  if (cursor > 0 && !isSpace(doc[cursor - 1]) && !isClosingPunct(t.front())) insert(' ');
  for (uint16_t c : t) insert(c);
  if (cursor < doc.size() && !isSpace(doc[cursor]) && !isClosingPunct(doc[cursor])) insert(' ');
}

std::string textBeforeCursor(size_t maxChars) {
  size_t from = cursor > maxChars ? cursor - maxChars : 0;
  return text::encodeUtf8(std::vector<uint16_t>(doc.begin() + from, doc.begin() + cursor));
}

static void moveVertical(int delta) {
  auto lines = layout();
  int li = lineOf(lines, cursor);
  if (desiredX < 0) desiredX = xOf(lines[li], cursor);
  int target = constrain(li + delta, 0, (int)lines.size() - 1);
  if (target == li) {
    cursor = delta < 0 ? 0 : doc.size();
    return;
  }
  cursor = posAtX(lines[target], desiredX);
}

bool handleKey(const KeyEvent &ev) {
  bool ctrl = ev.mods & (keyboard::MOD_LCTRL | keyboard::MOD_RCTRL | keyboard::MOD_LGUI | keyboard::MOD_RGUI);
  if (ctrl) {
    if (ev.usage != 0x16) return false;  // only Ctrl/Cmd+S
    save();
    return true;
  }
  full = false;
  switch (ev.usage) {
    case keyboard::KEY_ENTER:
    case keyboard::KEY_KP_ENTER:
      if (takeSlashWord()) {
        pendingCommand = Command::Dictate;
        return true;
      }
      insert('\n');
      return true;
    case keyboard::KEY_TAB:
      for (int i = 0; i < TAB_SPACES; i++) insert(' ');
      return true;
    case keyboard::KEY_BACKSPACE:
      if (cursor == 0) return false;
      doc.erase(doc.begin() + --cursor);
      markEdited();
      return true;
    case keyboard::KEY_DELETE:
      if (cursor >= doc.size()) return false;
      doc.erase(doc.begin() + cursor);
      markEdited();
      return true;
    case keyboard::KEY_LEFT:
      if (cursor > 0) cursor--;
      desiredX = -1;
      return true;
    case keyboard::KEY_RIGHT:
      if (cursor < doc.size()) cursor++;
      desiredX = -1;
      return true;
    case keyboard::KEY_UP:
      moveVertical(-1);
      return true;
    case keyboard::KEY_DOWN:
      moveVertical(1);
      return true;
    case keyboard::KEY_PAGEUP:
      moveVertical(-(VISIBLE_LINES - 1));
      return true;
    case keyboard::KEY_PAGEDOWN:
      moveVertical(VISIBLE_LINES - 1);
      return true;
    case keyboard::KEY_HOME: {
      auto lines = layout();
      cursor = lines[lineOf(lines, cursor)].start;
      desiredX = -1;
      return true;
    }
    case keyboard::KEY_END: {
      auto lines = layout();
      cursor = lines[lineOf(lines, cursor)].end;
      desiredX = -1;
      return true;
    }
  }
  if (ev.ch) {
    insert(ev.ch);
    return true;
  }
  return false;
}

static int wordCount() {
  int words = 0;
  bool inWord = false;
  for (uint16_t c : doc) {
    bool space = c == ' ' || c == '\n' || c == '\t';
    if (!space && !inWord) words++;
    inWord = !space;
  }
  return words;
}

// Draws the last lines of the context in the small font, then a fine rule. Returns
// the height used.
static int drawContext() {
  auto lines = wrap(context, FONT_UI);
  // Skip trailing empty lines, then keep the last CONTEXT_LINES.
  int end = lines.size();
  while (end > 0 && lines[end - 1].start == lines[end - 1].end) end--;
  int first = std::max(0, end - CONTEXT_LINES);
  int y = TEXT_TOP;
  for (int li = first; li < end; li++, y += CONTEXT_PITCH) {
    int x = MARGIN_X;
    text::drawRun(FONT_UI, x, y, context.data() + lines[li].start, lines[li].end - lines[li].start);
  }
  y += 4;
  for (int x = MARGIN_X; x < MARGIN_X + 120; x += 6) epd::fillRect(x, y, 3, 1, true);  // dotted rule
  return y + 8 - TEXT_TOP;
}

static int contextHeight() {
  if (context.empty()) return 0;
  auto lines = wrap(context, FONT_UI);
  int end = lines.size();
  while (end > 0 && lines[end - 1].start == lines[end - 1].end) end--;
  return std::min(end, CONTEXT_LINES) * CONTEXT_PITCH + 12;
}

void render(const char *statusRight) {
  epd::clearBuffer(true);
  auto lines = layout();
  int cl = lineOf(lines, cursor);

  // While the cursor is near the top, the context stays in view above the text.
  int top = TEXT_TOP;
  int rows = VISIBLE_LINES;
  int ctxH = contextHeight();
  int rowsWithContext = (STATUS_LINE_Y - 4 - TEXT_TOP - ctxH) / LINE_PITCH;
  if (ctxH && cl < rowsWithContext) {
    scrollTop = 0;
    top += drawContext();
    rows = rowsWithContext;
  } else {
    if (cl < scrollTop) scrollTop = cl;
    if (cl >= scrollTop + VISIBLE_LINES) scrollTop = cl - VISIBLE_LINES + 1;
  }

  if (doc.empty()) {
    const char *hint = ctxH ? L("Hier weiterschreiben \xE2\x80\x93 dein Text kommt als neuer Abschnitt ans Kapitelende.",
                                "Continue here \xE2\x80\x93 your text is added as a new section at the end of the chapter.")
                            : L("Losschreiben. Speichert automatisch.", "Start writing. Saves automatically.");
    text::drawString(FONT_UI, MARGIN_X + 6, top + (ctxH ? LINE_PITCH + 6 : LINE_PITCH * 3 + 6), hint);
  }

  for (int row = 0; row < rows; row++) {
    int li = scrollTop + row;
    if (li >= (int)lines.size()) break;
    int y = top + row * LINE_PITCH;
    int x = MARGIN_X;
    text::drawRun(FONT_TEXT, x, y, doc.data() + lines[li].start, lines[li].end - lines[li].start);
    if (li == cl) {
      int cx = MARGIN_X + xOf(lines[li], cursor);
      epd::fillRect(cx - 1, y + 2, 2, FONT_TEXT.height - 1, true);
    }
  }

  epd::fillRect(MARGIN_X, STATUS_LINE_Y, TEXT_WIDTH, 1, true);
  const library::Text *t = library::text(openId);
  const library::Book *b = t ? library::book(t->bookId) : nullptr;
  int words = wordCount();
  const char *wordLabel = words == 1 ? L("Wort", "word") : L("W\xC3\xB6rter", "words");
  const char *saved = isDirty ? "" : L("  \xC2\xB7  gespeichert", "  \xC2\xB7  saved");
  const char *isFull = full ? L("  \xC2\xB7  Text voll", "  \xC2\xB7  text full") : "";
  const char *bookTitle = b ? b->title.c_str() : "";
  const char *textTitle = t ? t->title.c_str() : "";
  int w = text::stringWidth(FONT_UI, statusRight);
  // The right side (keyboard, clock, battery) always stands whole; the left side gives
  // way step by step: book title, then "gespeichert", then it is cut with an ellipsis.
  // Before, it only dropped the book title and then drew over the right side.
  const int room = TEXT_WIDTH - w - 24;
  char left[200];
  snprintf(left, sizeof(left), "%s  \xC2\xB7  %s  \xC2\xB7  %d %s%s%s", bookTitle, textTitle, words,
           wordLabel, saved, isFull);
  if (text::stringWidth(FONT_UI, left) > room)
    snprintf(left, sizeof(left), "%s  \xC2\xB7  %d %s%s%s", textTitle, words, wordLabel, saved, isFull);
  if (text::stringWidth(FONT_UI, left) > room)
    snprintf(left, sizeof(left), "%s  \xC2\xB7  %d %s%s", textTitle, words, wordLabel, isFull);
  if (text::stringWidth(FONT_UI, left) > room) {
    const char *ellipsis = "\xE2\x80\xA6";
    int ew = text::stringWidth(FONT_UI, ellipsis);
    size_t len = strlen(left);
    while (len > 0) {
      do len--;  // never cut inside a UTF-8 sequence
      while (len > 0 && (static_cast<uint8_t>(left[len]) & 0xC0) == 0x80);
      left[len] = '\0';
      if (text::stringWidth(FONT_UI, left) + ew <= room) break;
    }
    strlcat(left, ellipsis, sizeof(left));
  }
  text::drawString(FONT_UI, MARGIN_X, STATUS_TEXT_Y, left);
  text::drawString(FONT_UI, epd::WIDTH - MARGIN_X - w, STATUS_TEXT_Y, statusRight);
}

bool dirty() { return isDirty; }
uint32_t lastEditMillis() { return lastEdit; }

bool save() {
  if (!isDirty) return true;
  if (!library::storeText(openId, text::encodeUtf8(doc), wordCount())) return false;
  isDirty = false;
  return true;
}

void open(int textId) {
  if (isDirty) save();
  openId = textId;
  doc = text::decodeUtf8(library::loadText(textId));
  context = text::decodeUtf8(library::loadContext(textId));
  if (doc.size() > MAX_CHARS) doc.resize(MAX_CHARS);
  cursor = doc.size();
  desiredX = -1;
  scrollTop = 0;
  full = false;
  library::setCurrentText(textId);
  Serial.printf("editor: opened text %d, %u chars\n", textId, (unsigned)doc.size());
}

int openTextId() { return openId; }

}  // namespace editor
