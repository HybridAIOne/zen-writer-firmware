// The device's books and texts, stored on LittleFS.
//
// Layout: /library.json holds the index, /t/<id>.txt the text of each text (UTF-8),
// /t/<id>.ctx the context shown above it (end of a Hermes chapter).
//
// Two kinds of book (see cloud.cpp):
// - "zen": a ZEN-Writer book in Hermes; each text is one chapter of it.
// - "hermes": an ordinary Hermes book fetched onto the device; each text is a section
//   appended to a chapter (chapterUuid) or a new chapter (chapterUuid empty).
#pragma once
#include <Arduino.h>
#include <string>
#include <vector>

namespace library {

struct Book {
  int id;
  std::string title;
  std::string remoteId;  // Hermes book id, empty until synced
  std::string kind = "zen";  // "zen" or "hermes"
  bool hermes() const { return kind == "hermes"; }
};

struct Text {
  int id;
  int bookId;
  std::string title;
  std::string chapterUuid;    // Hermes chapter, empty until synced (or: new chapter)
  std::string contentId;      // Hermes content block holding the text
  std::string remoteUpdated;  // updated_at of that block after our last write
  bool needsSync = true;
  bool titleChanged = false;  // chapter needs renaming in Hermes
  uint32_t words = 0;
  // Ordinary Hermes books only: the device's section starts at this byte of the
  // local text (earlier parts went into sections that were since edited in the web
  // and belong to Hermes now). prefixHash guards that part against local edits;
  // syncedLen is the local length at the last successful sync.
  uint32_t sectionStart = 0;
  uint32_t syncedLen = 0;
  std::string prefixHash;
};

void begin();
void save();  // writes the index

std::vector<Book> &books();
std::vector<Text> &texts();
Book *book(int id);
Text *text(int id);
std::vector<Text *> textsOf(int bookId);  // newest first

int currentTextId();
void setCurrentText(int id);

Book &createBook(const std::string &title);
// The local book for an ordinary Hermes book, created on first use.
Book &hermesBook(const std::string &remoteId, const std::string &title);
Text &createText(int bookId, const std::string &title = "");
void deleteText(int id);
void renameText(int id, const std::string &title);
void renameBook(int id, const std::string &title);

std::string loadText(int id);
std::string loadContext(int id);
void storeContext(int id, const std::string &utf8);
bool storeText(int id, const std::string &utf8, uint32_t words);

}  // namespace library
