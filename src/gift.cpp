#include "gift.h"
#include "lang.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <string>
#include <vector>
#include "draw.h"
#include "epd.h"
#include "library.h"
#include "text.h"

namespace gift {

static const char *META_PATH = "/gift.json";
// Image file: width and height (uint16, little endian), then 1-bit rows, MSB first,
// a set bit is white (the format of epd::drawBitmap).
static const char *IMAGE_PATH = "/gift.img";

struct Meta {
  bool valid = false;
  std::string title, text;
  bool shown = true;
  int letterId = 0;
};

static Meta load() {
  Meta m;
  File f = LittleFS.open(META_PATH, "r");
  if (!f) return m;
  JsonDocument doc;
  if (deserializeJson(doc, f) == DeserializationError::Ok) {
    m.valid = true;
    m.title = doc["title"] | "";
    m.text = doc["text"] | "";
    m.shown = doc["shown"] | true;
    m.letterId = doc["letterId"] | 0;
  }
  f.close();
  return m;
}

static bool store(const Meta &m) {
  JsonDocument doc;
  doc["title"] = m.title;
  doc["text"] = m.text;
  doc["shown"] = m.shown;
  doc["letterId"] = m.letterId;
  File f = LittleFS.open(META_PATH, "w");
  if (!f) return false;
  bool ok = serializeJson(doc, f) > 0;
  f.close();
  return ok;
}

bool pending() {
  Meta m = load();
  return m.valid && !m.shown;
}

void markShown() {
  Meta m = load();
  if (!m.valid || m.shown) return;
  m.shown = true;
  store(m);
}

void arm() {
  Meta m = load();
  if (!m.valid) return;
  m.shown = false;
  store(m);
}

// ---- Drawing ------------------------------------------------------------------

static std::vector<std::string> wrap(const Font &font, const std::string &s, int width) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= s.size()) {
    size_t nl = s.find('\n', start);
    std::string para = s.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
    std::string line;
    size_t pos = 0;
    while (pos < para.size()) {
      size_t sp = para.find(' ', pos);
      std::string word = para.substr(pos, sp == std::string::npos ? std::string::npos : sp - pos);
      pos = sp == std::string::npos ? para.size() : sp + 1;
      if (word.empty()) continue;
      std::string candidate = line.empty() ? word : line + " " + word;
      if (!line.empty() && text::stringWidth(font, candidate.c_str()) > width) {
        lines.push_back(line);
        line = word;
      } else {
        line = candidate;
      }
    }
    lines.push_back(line);
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
  return lines;
}

// Returns the width of the drawn picture, 0 if there is none.
static int drawImage(int x, int maxH) {
  File f = LittleFS.open(IMAGE_PATH, "r");
  if (!f) return 0;
  uint8_t head[4];
  if (f.read(head, 4) != 4) return 0;
  int w = head[0] | (head[1] << 8), h = head[2] | (head[3] << 8);
  size_t bytes = (size_t)((w + 7) / 8) * h;
  if (w <= 0 || h <= 0 || w > epd::WIDTH / 2 || h > maxH || f.size() != bytes + 4) return 0;
  uint8_t *bmp = (uint8_t *)ps_malloc(bytes);
  if (!bmp) return 0;
  bool ok = f.read(bmp, bytes) == bytes;
  f.close();
  if (ok) epd::drawBitmap(bmp, x, (epd::HEIGHT - h) / 2, w, h);
  free(bmp);
  return ok ? w : 0;
}

void render() {
  Meta m = load();
  epd::clearBuffer(true);
  const int margin = epd::HEIGHT > 300 ? 36 : 20;
  int imgW = drawImage(margin, epd::HEIGHT - 2 * margin);
  int x0 = imgW ? margin + imgW + margin : margin * 3;
  int colW = epd::WIDTH - x0 - margin * (imgW ? 1 : 3);
  int cx = x0 + colW / 2;
  const char *hint = L("Weiter mit einer beliebigen Taste", "Press any key to continue");

  // The typewriter face if the text fits, the smaller UI face otherwise.
  const Font *font = &FONT_TEXT;
  std::vector<std::string> lines = wrap(*font, m.text, colW);
  int titleH = FONT_TEXT.height + 22, hintH = FONT_UI.height + 18;
  int avail = epd::HEIGHT - 2 * margin - titleH - hintH;
  if ((int)lines.size() * (font->height + 6) > avail) {
    font = &FONT_UI;
    lines = wrap(*font, m.text, colW);
  }
  int lineH = font->height + 6;
  int blockH = titleH + (int)lines.size() * lineH + hintH;
  int y = (epd::HEIGHT - blockH) / 2;

  int tw = text::stringWidth(FONT_TEXT, m.title.c_str());
  text::drawString(FONT_TEXT, cx - tw / 2, y, m.title.c_str());
  epd::fillRect(cx - 40, y + FONT_TEXT.height + 8, 80, 1, true);
  y += titleH;
  for (const auto &line : lines) {
    text::drawString(*font, x0, y, line.c_str());
    y += lineH;
  }
  int hw = text::stringWidth(FONT_UI, hint);
  text::drawString(FONT_UI, cx - hw / 2, y + 18, hint);
}

// ---- Setup over USB -------------------------------------------------------------

static bool readLine(std::string &out, uint32_t timeoutMs) {
  uint32_t start = millis();
  out.clear();
  while (millis() - start < timeoutMs) {
    if (!Serial.available()) {
      delay(1);
      continue;
    }
    char c = Serial.read();
    if (c == '\n') return true;
    if (c != '\r') out += c;
    if (out.size() > 64) return false;
  }
  return false;
}

static bool readBytes(uint8_t *buf, size_t len, uint32_t timeoutMs) {
  size_t got = 0;
  uint32_t last = millis();
  while (got < len) {
    if (Serial.available()) {
      got += Serial.readBytes(buf + got, len - got);
      last = millis();
    } else if (millis() - last > timeoutMs) {
      return false;
    } else {
      delay(1);
    }
  }
  return true;
}

static uint32_t countWords(const std::string &s) {
  uint32_t words = 0;
  bool in = false;
  for (char c : s) {
    bool space = c == ' ' || c == '\n' || c == '\t';
    if (!space && !in) words++;
    in = !space;
  }
  return words;
}

static void setText(const uint8_t *data, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, data, len) != DeserializationError::Ok) {
    Serial.println("gift: error json");
    return;
  }
  Meta m = load();
  m.valid = true;
  m.title = doc["title"] | "";
  m.text = doc["text"] | "";
  m.shown = false;
  std::string letterTitle = doc["letterTitle"] | "";
  if (!letterTitle.empty()) {
    library::Text *letter = m.letterId ? library::text(m.letterId) : nullptr;
    if (!letter) {
      library::Text *current = library::text(library::currentTextId());
      int bookId = current ? current->bookId : (library::books().empty() ? 0 : library::books().front().id);
      if (bookId) letter = &library::createText(bookId, letterTitle);
    }
    if (letter) {
      if (letter->title != letterTitle) library::renameText(letter->id, letterTitle);
      library::storeText(letter->id, m.text, countWords(m.text));
      m.letterId = letter->id;
    }
  }
  Serial.println(store(m) ? "gift: ok text" : "gift: error store");
}

void serialCommand() {
  std::string line;
  if (!readLine(line, 2000)) {
    Serial.println("gift: error header");
    return;
  }
  size_t sp = line.find(' ');
  std::string cmd = line.substr(0, sp);
  size_t len = sp == std::string::npos ? 0 : strtoul(line.c_str() + sp + 1, nullptr, 10);
  if (len > 64 * 1024) {
    Serial.println("gift: error too large");
    return;
  }
  uint8_t *data = nullptr;
  if (len) {
    // The host waits for this before sending: the UART buffer holds 256 bytes, an
    // image is ~48 KB, and the loop may be busy refreshing the display meanwhile.
    Serial.printf("gift: ready %s\n", cmd.c_str());
    data = (uint8_t *)ps_malloc(len);
    if (!data || !readBytes(data, len, 3000)) {
      free(data);
      Serial.println("gift: error payload");
      return;
    }
  }
  if (cmd == "text") {
    setText(data, len);
  } else if (cmd == "image") {
    File f = LittleFS.open(IMAGE_PATH, "w");
    bool ok = f && f.write(data, len) == len;
    if (f) f.close();
    Serial.println(ok ? "gift: ok image" : "gift: error image");
  } else if (cmd == "noimage") {
    LittleFS.remove(IMAGE_PATH);
    Serial.println("gift: ok noimage");
  } else if (cmd == "arm") {
    arm();
    Serial.println(pending() ? "gift: ok arm" : "gift: error no greeting");
  } else if (cmd == "clear") {
    LittleFS.remove(META_PATH);
    LittleFS.remove(IMAGE_PATH);
    Serial.println("gift: ok clear");
  } else {
    Serial.println("gift: error unknown command");
  }
  free(data);
}

}  // namespace gift
