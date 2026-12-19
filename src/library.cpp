#include "library.h"
#include "lang.h"
#include <ArduinoJson.h>
#include <LittleFS.h>

namespace library {

constexpr const char *INDEX_PATH = "/library.json";
constexpr const char *INDEX_TMP = "/library.tmp";
constexpr const char *LEGACY_TEXT = "/text.txt";  // single document of the first firmware

static std::vector<Book> bookList;
static std::vector<Text> textList;
static int nextId = 1;
static int current = 0;

static std::string pathOf(int id) { return "/t/" + std::to_string(id) + ".txt"; }
static std::string contextPathOf(int id) { return "/t/" + std::to_string(id) + ".ctx"; }

// Writes via a temp file so a power cut never leaves a half-written file behind.
static bool writeFile(const std::string &path, const std::string &data) {
  std::string tmp = path + ".tmp";
  File f = LittleFS.open(tmp.c_str(), "w");
  if (!f) return false;
  size_t written = f.write(reinterpret_cast<const uint8_t *>(data.data()), data.size());
  f.close();
  if (written != data.size()) return false;
  LittleFS.remove(path.c_str());
  return LittleFS.rename(tmp.c_str(), path.c_str());
}

static std::string readFile(const std::string &path) {
  // A crash between removing the old file and renaming the new one leaves only the
  // (complete) temp file behind.
  std::string tmp = path + ".tmp";
  if (!LittleFS.exists(path.c_str()) && LittleFS.exists(tmp.c_str())) LittleFS.rename(tmp.c_str(), path.c_str());
  File f = LittleFS.open(path.c_str(), "r");
  if (!f) return "";
  std::string data(f.size(), '\0');
  data.resize(f.read(reinterpret_cast<uint8_t *>(&data[0]), data.size()));
  f.close();
  return data;
}

void save() {
  JsonDocument doc;
  doc["nextId"] = nextId;
  doc["current"] = current;
  JsonArray bs = doc["books"].to<JsonArray>();
  for (const Book &b : bookList) {
    JsonObject o = bs.add<JsonObject>();
    o["id"] = b.id;
    o["title"] = b.title;
    o["remoteId"] = b.remoteId;
    o["kind"] = b.kind;
  }
  JsonArray ts = doc["texts"].to<JsonArray>();
  for (const Text &t : textList) {
    JsonObject o = ts.add<JsonObject>();
    o["id"] = t.id;
    o["book"] = t.bookId;
    o["title"] = t.title;
    o["chapter"] = t.chapterUuid;
    o["content"] = t.contentId;
    o["updated"] = t.remoteUpdated;
    o["sync"] = t.needsSync;
    o["renamed"] = t.titleChanged;
    o["words"] = t.words;
    o["start"] = t.sectionStart;
    o["synced"] = t.syncedLen;
    o["prefix"] = t.prefixHash;
  }
  std::string out;
  serializeJson(doc, out);
  if (!writeFile(INDEX_PATH, out)) Serial.println("library: saving index failed");
}

static void load() {
  JsonDocument doc;
  std::string data = readFile(INDEX_PATH);
  if (data.empty() || deserializeJson(doc, data)) return;
  nextId = doc["nextId"] | 1;
  current = doc["current"] | 0;
  for (JsonObject o : doc["books"].as<JsonArray>()) {
    Book b{o["id"], o["title"].as<std::string>(), o["remoteId"].as<std::string>()};
    b.kind = o["kind"] | "zen";
    bookList.push_back(b);
  }
  for (JsonObject o : doc["texts"].as<JsonArray>()) {
    Text t;
    t.id = o["id"];
    t.bookId = o["book"];
    t.title = o["title"].as<std::string>();
    t.chapterUuid = o["chapter"].as<std::string>();
    t.contentId = o["content"].as<std::string>();
    t.remoteUpdated = o["updated"].as<std::string>();
    t.needsSync = o["sync"] | true;
    t.titleChanged = o["renamed"] | false;
    t.words = o["words"] | 0;
    t.sectionStart = o["start"] | 0;
    t.syncedLen = o["synced"] | 0;
    t.prefixHash = o["prefix"].as<std::string>();
    textList.push_back(t);
  }
}

void begin() {
  if (!LittleFS.begin(true)) Serial.println("library: LittleFS mount failed");
  LittleFS.mkdir("/t");
  load();
  if (bookList.empty()) {
    Book &b = createBook(L("Mein Buch", "My book"));
    Text &t = createText(b.id);
    // Carry over the text written with the first, single-document firmware.
    std::string legacy = readFile(LEGACY_TEXT);
    if (!legacy.empty() && writeFile(pathOf(t.id), legacy)) LittleFS.remove(LEGACY_TEXT);
    current = t.id;
    save();
  }
  if (!text(current)) current = textList.empty() ? createText(bookList.front().id).id : textList.back().id;
  Serial.printf("library: %u books, %u texts\n", (unsigned)bookList.size(), (unsigned)textList.size());
}

std::vector<Book> &books() { return bookList; }
std::vector<Text> &texts() { return textList; }

Book *book(int id) {
  for (Book &b : bookList)
    if (b.id == id) return &b;
  return nullptr;
}

Text *text(int id) {
  for (Text &t : textList)
    if (t.id == id) return &t;
  return nullptr;
}

std::vector<Text *> textsOf(int bookId) {
  std::vector<Text *> out;
  for (auto it = textList.rbegin(); it != textList.rend(); ++it)
    if (it->bookId == bookId) out.push_back(&*it);
  return out;
}

int currentTextId() { return current; }

void setCurrentText(int id) {
  current = id;
  save();
}

Book &createBook(const std::string &title) {
  bookList.push_back({nextId++, title, ""});
  save();
  return bookList.back();
}

Book &hermesBook(const std::string &remoteId, const std::string &title) {
  for (Book &b : bookList)
    if (b.hermes() && b.remoteId == remoteId) return b;
  Book b{nextId++, title, remoteId};
  b.kind = "hermes";
  bookList.push_back(b);
  save();
  return bookList.back();
}

Text &createText(int bookId, const std::string &title) {
  int n = textsOf(bookId).size() + 1;
  Text t;
  t.id = nextId++;
  t.bookId = bookId;
  t.title = title.empty() ? "Text " + std::to_string(n) : title;
  textList.push_back(t);
  save();
  return textList.back();
}

void deleteText(int id) {
  for (auto it = textList.begin(); it != textList.end(); ++it) {
    if (it->id != id) continue;
    textList.erase(it);
    LittleFS.remove(pathOf(id).c_str());
    LittleFS.remove(contextPathOf(id).c_str());
    break;
  }
  save();
}

void renameText(int id, const std::string &title) {
  Text *t = text(id);
  if (!t || title.empty() || t->title == title) return;
  t->title = title;
  t->titleChanged = !t->chapterUuid.empty();
  save();
}

void renameBook(int id, const std::string &title) {
  Book *b = book(id);
  if (!b || title.empty()) return;
  b->title = title;
  save();
}

std::string loadText(int id) { return readFile(pathOf(id)); }
std::string loadContext(int id) { return readFile(contextPathOf(id)); }
void storeContext(int id, const std::string &utf8) { writeFile(contextPathOf(id), utf8); }

bool storeText(int id, const std::string &utf8, uint32_t words) {
  Text *t = text(id);
  if (!t || !writeFile(pathOf(id), utf8)) return false;
  t->needsSync = true;
  t->words = words;
  save();
  return true;
}

}  // namespace library
