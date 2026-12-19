#include "cloud.h"
#include "lang.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include "hermes.h"
#include "library.h"
#include "net.h"

namespace cloud {

// Sync only while the writer pauses, one text per round, so the device stays
// responsive (an HTTPS request blocks for a second or two).
constexpr uint32_t IDLE_BEFORE_SYNC_MS = 8000;
constexpr uint32_t RETRY_AFTER_ERROR_MS = 60000;
constexpr uint32_t REFRESH_EVERY_MS = 24UL * 60 * 60 * 1000;

enum class Step { Done, Pending, Error, NotPaired };

static uint32_t lastError = 0;
static uint32_t lastRefresh = 0;
static bool refreshed = false;
static bool failed = false;

static std::string newUuid() {
  uint8_t b[16];
  esp_fill_random(b, sizeof(b));
  b[6] = (b[6] & 0x0F) | 0x40;  // version 4
  b[8] = (b[8] & 0x3F) | 0x80;  // RFC 4122 variant
  char out[37];
  snprintf(out, sizeof(out), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0],
           b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
  return out;
}

static size_t pendingCount() {
  size_t n = 0;
  for (const library::Text &t : library::texts())
    if (t.needsSync || t.titleChanged) n++;
  return n;
}

// The book was deleted in Hermes. That deletion stands: the texts are not sent
// again — except `changed`, which was written after it. Writing more in another
// text of the book later brings that one back too (and the book with it).
static void forgetRemoteBook(library::Book &book, const library::Text &changed) {
  book.remoteId.clear();
  for (library::Text &t : library::texts()) {
    if (t.bookId != book.id) continue;
    t.chapterUuid.clear();
    t.contentId.clear();
    t.remoteUpdated.clear();
    t.needsSync = t.id == changed.id;
    t.titleChanged = false;
  }
  library::save();
}

static bool ensureBook(library::Book &book) {
  if (!book.remoteId.empty()) return true;
  JsonDocument body;
  body["title"] = book.title;
  std::string json;
  serializeJson(body, json);
  net::Response r = net::request("POST", "/zen-writer/books", json, hermes::token());
  if (r.status == 401) hermes::tokenRejected();
  if (!r.ok()) return false;
  JsonDocument doc;
  if (deserializeJson(doc, r.body) || !doc["id"].is<int>()) return false;
  book.remoteId = std::to_string(doc["id"].as<int>());
  library::save();
  return true;
}

static std::string hashOf(const std::string &s) { return std::to_string(std::hash<std::string>{}(s)); }

static Step markSynced(library::Text &text, const std::string &body) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) return Step::Error;
  text.remoteUpdated = doc["updatedAt"] | "";
  text.contentId = std::to_string(doc["contentId"] | 0);
  if (doc["chapterUuid"].is<const char *>()) text.chapterUuid = doc["chapterUuid"].as<std::string>();
  text.needsSync = false;
  text.titleChanged = false;
  library::save();
  return Step::Done;
}

// A text in an ordinary Hermes book is a section the device appended to a chapter
// (or the start of a new chapter). It never overwrites text it did not write: when
// its section was edited or deleted in the web, it appends its version anew.
static Step syncSection(library::Text &text, library::Book &book) {
  std::string local = library::loadText(text.id);
  text.titleChanged = false;  // chapter titles belong to Hermes
  // Only the part after sectionStart is the device's section. If the part before
  // it was changed on the device, that change cannot go anywhere sensible: the
  // whole text then goes up as a new section (nothing is lost, it may repeat).
  if (text.sectionStart > 0 &&
      (local.size() < text.sectionStart || hashOf(local.substr(0, text.sectionStart)) != text.prefixHash)) {
    text.sectionStart = 0;
    text.prefixHash.clear();
    text.contentId.clear();
  }
  std::string content = local.substr(text.sectionStart);
  size_t lead = content.find_first_not_of(" \n");
  content = lead == std::string::npos ? "" : content.substr(lead);
  if (text.contentId.empty() && content.empty()) {
    text.needsSync = false;  // nothing to append yet
    library::save();
    return Step::Done;
  }
  JsonDocument body;
  body["content"] = content;
  std::string base = "/zen-writer/hermes-books/" + book.remoteId + "/sections";
  net::Response r;
  if (text.contentId.empty()) {
    if (!text.chapterUuid.empty()) body["chapterUuid"] = text.chapterUuid;
    else body["chapterTitle"] = text.title;
    std::string json;
    serializeJson(body, json);
    r = net::request("POST", base, json, hermes::token());
  } else {
    body["baseUpdatedAt"] = text.remoteUpdated;
    std::string json;
    serializeJson(body, json);
    r = net::request("PUT", base + "/" + text.contentId, json, hermes::token());
  }
  if (r.status == 401) {
    hermes::tokenRejected();
    return Step::NotPaired;
  }
  if (r.status == 409 || (r.status == 404 && r.body.find("CONTENT_DELETED") != std::string::npos)) {
    // The section was edited (or deleted) in the web and belongs to Hermes now.
    // What was typed on the device since the last sync becomes a new section;
    // what was synced before stays where it is.
    if (text.syncedLen > text.sectionStart && text.syncedLen <= local.size()) {
      text.sectionStart = text.syncedLen;
      text.prefixHash = hashOf(local.substr(0, text.sectionStart));
    }
    text.contentId.clear();
    text.remoteUpdated.clear();
    library::save();
    return Step::Pending;
  }
  if (r.status == 404 && r.body.find("CHAPTER_NOT_FOUND") != std::string::npos) {
    text.chapterUuid.clear();  // the chapter is gone: start a new one with this text
    library::save();
    return Step::Pending;
  }
  if (r.status == 404) {
    // The book is gone (or no longer the user's): keep writing, as a ZEN-Writer book.
    book.kind = "zen";
    forgetRemoteBook(book, text);
    return Step::Pending;
  }
  if (!r.ok()) return Step::Error;
  text.syncedLen = local.size();
  return markSynced(text, r.body);
}

static Step syncText(library::Text &text) {
  library::Book *book = library::book(text.bookId);
  if (!book) return Step::Done;
  if (book->hermes()) return syncSection(text, *book);
  if (!ensureBook(*book)) return Step::Error;
  if (text.chapterUuid.empty()) {
    text.chapterUuid = newUuid();
    text.remoteUpdated.clear();
    library::save();
  }

  JsonDocument body;
  body["title"] = text.title;
  body["content"] = library::loadText(text.id);
  if (!text.remoteUpdated.empty()) body["baseUpdatedAt"] = text.remoteUpdated;
  else body["baseUpdatedAt"] = nullptr;
  std::string json;
  serializeJson(body, json);
  std::string path = "/zen-writer/books/" + book->remoteId + "/texts/" + text.chapterUuid;
  net::Response r = net::request("PUT", path, json, hermes::token());

  if (r.status == 401) {
    hermes::tokenRejected();
    return Step::NotPaired;
  }
  if (r.status == 404) {  // the book was deleted in Hermes
    forgetRemoteBook(*book, text);
    return Step::Pending;
  }
  if (r.status == 409) {
    // Changed in Hermes since our last write: keep both. The device's version
    // goes up as a new text next round, the one in Hermes stays untouched.
    text.chapterUuid.clear();
    text.contentId.clear();
    text.remoteUpdated.clear();
    text.title += " (ZEN-Writer)";
    library::save();
    return Step::Pending;
  }
  if (!r.ok()) return Step::Error;
  return markSynced(text, r.body);
}

// One unit of work: a token refresh or one text. Returns what is left.
static Step step() {
  if (!hermes::paired()) return Step::NotPaired;
  if (!refreshed || millis() - lastRefresh > REFRESH_EVERY_MS) {
    hermes::refresh();
    refreshed = true;
    lastRefresh = millis();
    if (!hermes::paired()) return Step::NotPaired;
  }
  for (library::Text &t : library::texts()) {
    if (!t.needsSync && !t.titleChanged) continue;
    Step s = syncText(t);
    if (s == Step::Error || s == Step::NotPaired) return s;
    return pendingCount() ? Step::Pending : Step::Done;
  }
  return Step::Done;
}

void update(uint32_t idleMs) {
  if (idleMs < IDLE_BEFORE_SYNC_MS || !net::online() || !hermes::paired()) return;
  if (pendingCount() == 0 && refreshed) return;
  if (failed && millis() - lastError < RETRY_AFTER_ERROR_MS) return;
  Step s = step();
  failed = s == Step::Error;
  if (failed) lastError = millis();
}

Outcome syncAll() {
  if (!net::online()) return {false, L("Kein WLAN.", "No Wi-Fi.")};
  if (!hermes::paired()) return {false, L("Nicht mit Hermes verbunden.", "Not connected to the online library.")};
  for (int round = 0; round < 200; round++) {
    Step s = step();
    if (s == Step::Done) {
      failed = false;
      return {true, L("Alle Texte sind in der Hermes-Ablage.", "All texts are in the online library.")};
    }
    if (s == Step::NotPaired) return {false, L("Hermes hat die Verbindung beendet. Bitte neu verbinden.", "The library ended the connection. Please connect again.")};
    if (s == Step::Error) {
      failed = true;
      lastError = millis();
      return {false, std::to_string(pendingCount()) + L(" Text(e) noch nicht \xC3\xBC" "bertragen. Sp\xC3\xA4ter erneut.",
                                                        " text(s) not sent yet. Will try again later.")};
    }
  }
  return {false, L("Abgleich abgebrochen.", "Sync stopped.")};
}

bool fetchHermesBooks(std::vector<RemoteBook> &out) {
  if (!net::online() || !hermes::paired()) return false;
  net::Response r = net::request("GET", "/zen-writer/hermes-books", "", hermes::token());
  if (r.status == 401) hermes::tokenRejected();
  if (!r.ok()) return false;
  JsonDocument doc;
  if (deserializeJson(doc, r.body)) return false;
  out.clear();
  for (JsonObject b : doc["books"].as<JsonArray>()) {
    RemoteBook book{std::to_string(b["id"].as<int>()), b["title"].as<std::string>(), {}};
    for (JsonObject c : b["chapters"].as<JsonArray>())
      book.chapters.push_back({c["uuid"].as<std::string>(), c["title"].as<std::string>()});
    out.push_back(book);
  }
  return true;
}

bool fetchChapterTail(const std::string &bookId, const std::string &chapterUuid, std::string &tail) {
  if (!net::online() || !hermes::paired()) return false;
  net::Response r = net::request(
      "GET", "/zen-writer/hermes-books/" + bookId + "/chapters/" + chapterUuid + "/tail", "", hermes::token());
  if (!r.ok()) return false;
  JsonDocument doc;
  if (deserializeJson(doc, r.body)) return false;
  tail = doc["tail"] | "";
  return true;
}

std::string status() {
  if (!hermes::paired()) return L("nicht verbunden", "not connected");
  if (!net::online()) return "offline";
  size_t n = pendingCount();
  if (failed && n) return L("Abgleich gest\xC3\xB6rt", "sync failing");
  if (n) return std::to_string(n) + L(" offen", " pending");
  return L("abgeglichen", "synced");
}

}  // namespace cloud
