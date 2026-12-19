#include "menu.h"
#include <functional>
#include <string>
#include <vector>
#include "dictation.h"
#include "editor.h"
#include "epd.h"
#include "hermes.h"
#include "library.h"
#include "net.h"
#include "ota.h"
#include "peripherals.h"
#include "screens.h"
#include "cloud.h"
#include "draw.h"
#include "lang.h"
#include "text.h"

namespace menu {

using keyboard::KeyEvent;

// Layout
constexpr int MARGIN_X = 22;
constexpr int TITLE_Y = 8;
constexpr int INFO_TOP = 46;
constexpr int INFO_PITCH = 22;
constexpr int ROW_PITCH = 31;
constexpr int LIST_BOTTOM = epd::HEIGHT - 32;
constexpr int FOOTER_LINE_Y = epd::HEIGHT - 27;
constexpr int FOOTER_Y = epd::HEIGHT - 22;
constexpr int WIDTH = epd::WIDTH - 2 * MARGIN_X;

enum class Screen { List, Input, Message, Celebrate };

struct Item {
  std::string label;
  std::string hint;  // right-aligned, small
  std::function<Result()> select;
  std::function<void()> remove;  // Entf; empty if the item can't be deleted
};

static Screen screen = Screen::List;
static std::string title;
static std::vector<std::string> info;  // small lines above the list / input / message
static std::vector<Item> items;
static int selected = 0;
static int scrollTop = 0;
static std::string input;
static bool inputUpper = false;  // pairing codes are shown in capitals
static std::function<Result(const std::string &)> submit;
static std::function<void()> back;  // Esc
// Slow work (Wi-Fi scan, network calls) runs after the "please wait" screen is shown.
static std::function<void()> pending;
// Set by slow work that ends by leaving the menu (e.g. opening a fetched chapter).
static Result pendingResult = Result::Stay;

static void showMain();
static void showTexts();
static void showBooks();
static void showWifi();
static void showHermes();
static void showSoftware();
static void showDictation();
static void showHermesBooks();
static void showLanguage(bool firstStart);

static void list(const std::string &t, std::vector<std::string> lines, std::vector<Item> its,
                 std::function<void()> onBack) {
  screen = Screen::List;
  title = t;
  info = std::move(lines);
  // Without a keyboard there is no obvious way back on boards with few buttons (held green
  // button on the reTerminal, none on the LilyGo). A last entry makes it visible; the main
  // menu has "Weiterschreiben" for that. (Plain "Zurück": the fonts have no arrow glyph.)
  if (board::FEW_BUTTONS && onBack)
    its.push_back({L("Zur\xC3\xBC" "ck", "Back"), "", [] {
                     if (back) {
                       auto b = back;
                       b();
                     }
                     return Result::Stay;
                   },
                   nullptr});
  items = std::move(its);
  selected = 0;
  scrollTop = 0;
  back = std::move(onBack);
}

static void ask(const std::string &t, std::vector<std::string> lines, const std::string &initial,
                std::function<Result(const std::string &)> onSubmit, std::function<void()> onBack,
                bool upper = false) {
  screen = Screen::Input;
  title = t;
  info = std::move(lines);
  input = initial;
  inputUpper = upper;
  submit = std::move(onSubmit);
  back = std::move(onBack);
}

// A message; any key continues with `then`. A confirmation sets `submit` right after.
static void message(const std::string &t, std::vector<std::string> lines, std::function<void()> then) {
  submit = nullptr;  // else Enter here would re-run the input screen that led to it
  screen = Screen::Message;
  title = t;
  info = std::move(lines);
  back = std::move(then);
}

// A moment worth marking (Wi-Fi joined, paired with Hermes): a centred screen with a
// drawn check mark instead of the plain message. Any key continues with `then`.
static void celebrate(const std::string &t, std::vector<std::string> lines, std::function<void()> then) {
  message(t, std::move(lines), std::move(then));
  screen = Screen::Celebrate;
}

static void wait(const std::string &t, const std::string &line, std::function<void()> work) {
  message(t, {line}, nullptr);
  pending = std::move(work);
}

static std::string currentBookTitle() {
  library::Text *t = library::text(library::currentTextId());
  library::Book *b = t ? library::book(t->bookId) : nullptr;
  return b ? b->title : "";
}

static Result openText(int bookId, const std::string &title) {
  editor::save();
  library::Text &t = library::createText(bookId, title);
  library::setCurrentText(t.id);
  return Result::OpenText;
}

// In a ZEN book a new text is simply "Text n"; in an ordinary Hermes book it becomes
// a new chapter, so it asks for the chapter's title.
static Result openNewText(int bookId) {
  library::Book *b = library::book(bookId);
  if (!b || !b->hermes()) return openText(bookId, "");
  ask(L("Neues Kapitel", "New chapter"),
      {L("Titel des neuen Kapitels in \xE2\x80\x9E", "Title of the new chapter in \xE2\x80\x9C") + b->title +
       L("\xE2\x80\x9C, dann Enter.", "\xE2\x80\x9D, then Enter.")},
      "",
      [bookId](const std::string &v) { return v.empty() ? Result::Stay : openText(bookId, v); }, showMain);
  return Result::Stay;
}

// Continue a chapter of an ordinary Hermes book: a new text bound to that chapter,
// with the chapter's end as context above it.
static void continueChapter(const cloud::RemoteBook &rb, const cloud::RemoteChapter &ch) {
  wait(L("Aus Hermes holen", "Get from Hermes"),
       L("Lade das Ende von \xE2\x80\x9E", "Loading the end of \xE2\x80\x9C") + ch.title + L("\xE2\x80\x9C \xE2\x80\xA6", "\xE2\x80\x9D \xE2\x80\xA6"), [rb, ch] {
    std::string tail;
    if (!cloud::fetchChapterTail(rb.id, ch.uuid, tail)) {
      message(L("Aus Hermes holen", "Get from Hermes"), {L("Hermes ist gerade nicht erreichbar.", "Hermes cannot be reached right now.")}, showMain);
      return;
    }
    editor::save();
    library::Book &book = library::hermesBook(rb.id, rb.title);
    library::Text &t = library::createText(book.id, ch.title);
    t.chapterUuid = ch.uuid;
    library::save();
    library::storeContext(t.id, tail);
    library::setCurrentText(t.id);
    pendingResult = Result::OpenText;
  });
}

static void showHermesChapters(const cloud::RemoteBook &rb) {
  std::vector<Item> its;
  // Newest chapter first: that is usually where one continues.
  for (auto it = rb.chapters.rbegin(); it != rb.chapters.rend(); ++it) {
    cloud::RemoteChapter ch = *it;
    its.push_back({ch.title, "", [rb, ch] {
                     continueChapter(rb, ch);
                     return Result::Stay;
                   },
                   nullptr});
  }
  its.push_back({L("Neues Kapitel", "New chapter"), "", [rb] {
                   library::Book &book = library::hermesBook(rb.id, rb.title);
                   return openNewText(book.id);
                 },
                 nullptr});
  list(rb.title, {L("Am Kapitelende weiterschreiben \xE2\x80\x93 dein Text kommt als neuer Abschnitt dazu.",
                   "Continue at the end of a chapter \xE2\x80\x93 your text is added as a new section.")}, its,
       showHermesBooks);
}

static void showHermesBooks() {
  if (!net::online() || !hermes::paired()) {
    message(L("Aus Hermes holen", "Get from Hermes"),
            {L("Daf\xC3\xBCr braucht der ZEN-Writer WLAN und die Verbindung zu Hermes",
               "For this the ZEN-Writer needs Wi-Fi and the connection to Hermes"),
             L("(Men\xC3\xBC \xE2\x80\x93 Hermes-Ablage).", "(Menu \xE2\x80\x93 Online library).")},
            showBooks);
    return;
  }
  wait(L("Aus Hermes holen", "Get from Hermes"), L("Lade deine Hermes-B\xC3\xBC" "cher \xE2\x80\xA6", "Loading your Hermes books \xE2\x80\xA6"), [] {
    std::vector<cloud::RemoteBook> books;
    if (!cloud::fetchHermesBooks(books)) {
      message(L("Aus Hermes holen", "Get from Hermes"), {L("Hermes ist gerade nicht erreichbar.", "Hermes cannot be reached right now.")}, showBooks);
      return;
    }
    std::vector<Item> its;
    for (const cloud::RemoteBook &rb : books) {
      size_t n = rb.chapters.size();
      its.push_back({rb.title, std::to_string(n) + L(" Kapitel", n == 1 ? " chapter" : " chapters"), [rb] {
                       showHermesChapters(rb);
                       return Result::Stay;
                     },
                     nullptr});
    }
    if (its.empty()) {
      message(L("Aus Hermes holen", "Get from Hermes"), {L("In deinem Hermes-Konto gibt es noch keine B\xC3\xBC" "cher.", "There are no books in your Hermes account yet.")}, showBooks);
      return;
    }
    list(L("Aus Hermes holen", "Get from Hermes"), {}, its, showBooks);
  });
}

// ---- Screens ---------------------------------------------------------------

static void showMain() {
  int bookId = library::text(library::currentTextId())->bookId;
  std::string wifi = net::online() ? net::ssid() : L("nicht verbunden", "not connected");
  std::string hermesHint = hermes::paired() ? cloud::status() : L("nicht verbunden", "not connected");
  std::vector<Item> its = {
           {L("Weiterschreiben", "Continue writing"), "", [] { return Result::Close; }, nullptr},
           {L("Neuer Text", "New text"), "", [bookId] { return openNewText(bookId); }, nullptr},
           {L("Texte in \xE2\x80\x9E", "Texts in \xE2\x80\x9C") + currentBookTitle() + L("\xE2\x80\x9C", "\xE2\x80\x9D"), "",
            [] {
              showTexts();
              return Result::Stay;
            },
            nullptr},
           {L("B\xC3\xBC" "cher", "Books"), "",
            [] {
              showBooks();
              return Result::Stay;
            },
            nullptr},
           {L("Text umbenennen", "Rename text"), "",
            [] {
              editor::save();
              int id = library::currentTextId();
              ask(L("Text umbenennen", "Rename text"), {L("Neuer Titel, dann Enter.", "New title, then Enter.")}, library::text(id)->title,
                  [id](const std::string &v) {
                    library::renameText(id, v);
                    return Result::Close;
                  },
                  showMain);
              return Result::Stay;
            },
            nullptr},
           {L("Hermes-Ablage", "Online library"), hermesHint,
            [] {
              showHermes();
              return Result::Stay;
            },
            nullptr},
           {L("WLAN", "Wi-Fi"), wifi,
            [] {
              showWifi();
              return Result::Stay;
            },
            nullptr},
           {L("Bildschirm auffrischen", "Refresh the screen"), "", [] { return Result::FullRefresh; }, nullptr},
           {L("Sprache und Tastatur", "Language and keyboard"), L("Deutsch", "English"),
            [] {
              showLanguage(false);
              return Result::Stay;
            },
            nullptr},
           {"Software", ota::available().empty() ? ota::version() : L("Update bereit", "Update ready"),
            [] {
              showSoftware();
              return Result::Stay;
            },
            nullptr},
           {L("Vorf\xC3\xBChrmodus", "Demo mode"), "", [] { return Result::Demo; }, nullptr},
  };
  // Boards with a microphone: Diktieren, before Software (the last two entries).
  if (dictation::supported())
    its.insert(its.end() - 2, {L("Diktieren", "Dictation"), dictation::enabled() ? L("an", "on") : L("aus", "off"), [] {
                                 showDictation();
                                 return Result::Stay;
                               },
                               nullptr});
  list(L("Men\xC3\xBC", "Menu"), {}, its, nullptr);
}

static void showTexts() {
  editor::save();
  int bookId = library::text(library::currentTextId())->bookId;
  std::vector<Item> its;
  for (library::Text *t : library::textsOf(bookId)) {
    int id = t->id;
    std::string hint = std::to_string(t->words) +
                       (t->words == 1 ? L(" Wort", " word") : L(" W\xC3\xB6rter", " words"));
    if (id == library::currentTextId()) hint = L("offen  \xC2\xB7  ", "open  \xC2\xB7  ") + hint;
    its.push_back({t->title, hint,
                   [id] {
                     library::setCurrentText(id);
                     return Result::OpenText;
                   },
                   [id] {
                     std::string name = library::text(id)->title;
                     message(L("Text l\xC3\xB6schen?", "Delete text?"),
                             {L("\xE2\x80\x9E", "\xE2\x80\x9C") + name +
                                  L("\xE2\x80\x9C wird vom Ger\xC3\xA4t gel\xC3\xB6scht.", "\xE2\x80\x9D will be deleted from the device."),
                              L("In der Hermes-Ablage bleibt er erhalten.", "It stays in the online library."), "",
                              L("Enter: l\xC3\xB6schen    Esc: abbrechen", "Enter: delete    Esc: cancel")},
                             showTexts);
                     // Enter on this message confirms; see handleKey.
                     submit = [id](const std::string &) {
                       int bookId = library::text(id)->bookId;
                       library::deleteText(id);
                       if (library::currentTextId() == id || !library::text(library::currentTextId())) {
                         auto rest = library::textsOf(bookId);
                         if (rest.empty()) return openNewText(bookId);
                         library::setCurrentText(rest.front()->id);
                         return Result::OpenText;
                       }
                       showTexts();
                       return Result::Stay;
                     };
                   }});
  }
  its.push_back({L("Neuer Text", "New text"), "", [bookId] { return openNewText(bookId); }, nullptr});
  list(L("Texte in \xE2\x80\x9E", "Texts in \xE2\x80\x9C") + currentBookTitle() + L("\xE2\x80\x9C", "\xE2\x80\x9D"), {}, its, showMain);
}

static void showBooks() {
  editor::save();
  std::vector<Item> its;
  for (library::Book &b : library::books()) {
    int id = b.id;
    size_t n = library::textsOf(id).size();
    std::string hint = std::string(b.hermes() ? "Hermes  \xC2\xB7  " : "") + std::to_string(n) + (n == 1 ? " Text" : L(" Texte", " texts"));
    its.push_back({b.title, hint, [id] {
                     auto texts = library::textsOf(id);
                     if (texts.empty()) return openNewText(id);
                     library::setCurrentText(texts.front()->id);
                     return Result::OpenText;
                   },
                   nullptr});
  }
  its.push_back({L("Aus Hermes holen \xE2\x80\xA6", "Get from Hermes \xE2\x80\xA6"), "",
                 [] {
                   showHermesBooks();
                   return Result::Stay;
                 },
                 nullptr});
  its.push_back({L("Neues Buch", "New book"), "",
                 [] {
                   ask(L("Neues Buch", "New book"), {L("Titel des Buchs, dann Enter.", "Title of the book, then Enter.")}, "",
                       [](const std::string &v) {
                         if (v.empty()) return Result::Stay;
                         return openNewText(library::createBook(v).id);
                       },
                       showBooks);
                   return Result::Stay;
                 },
                 nullptr});
  list(L("B\xC3\xBC" "cher", "Books"), {}, its, showMain);
}

static void connectWifi(const std::string &ssid, const std::string &password) {
  wait(L("WLAN", "Wi-Fi"), L("Verbinde mit \xE2\x80\x9E", "Connecting to \xE2\x80\x9C") + ssid + L("\xE2\x80\x9C \xE2\x80\xA6", "\xE2\x80\x9D \xE2\x80\xA6"), [ssid, password] {
    if (net::connect(ssid, password))
      celebrate(L("Verbunden", "Connected"),
                {L("Der ZEN-Writer ist jetzt mit \xE2\x80\x9E", "The ZEN-Writer is now online via \xE2\x80\x9C") + ssid +
                 L("\xE2\x80\x9C im Netz.", "\xE2\x80\x9D.")},
                showMain);
    else
      message(L("WLAN", "Wi-Fi"),
              {L("Verbindung fehlgeschlagen.", "Could not connect."),
               L("Stimmt das Passwort? Ist das Netz in Reichweite?", "Is the password right? Is the network in range?")},
              showWifi);
  });
}

static void showWifi() {
  wait(L("WLAN", "Wi-Fi"), L("Suche Netze \xE2\x80\xA6", "Looking for networks \xE2\x80\xA6"), [] {
    std::vector<Item> its;
    for (const net::Network &n : net::scan()) {
      std::string ssid = n.ssid;
      const char *strength = n.rssi > -60 ? L("stark", "strong") : n.rssi > -75 ? L("mittel", "medium") : L("schwach", "weak");
      std::string hint = std::string(strength) + (n.open ? L("  \xC2\xB7  offen", "  \xC2\xB7  open") : "");
      bool open = n.open;
      its.push_back({ssid, hint,
                     [ssid, open] {
                       if (open) {
                         connectWifi(ssid, "");
                         return Result::Stay;
                       }
                       ask(L("WLAN-Passwort", "Wi-Fi password"),
                           {L("F\xC3\xBCr \xE2\x80\x9E", "For \xE2\x80\x9C") + ssid + L("\xE2\x80\x9C, dann Enter.", "\xE2\x80\x9D, then Enter.")}, "",
                           [ssid](const std::string &v) {
                             connectWifi(ssid, v);
                             return Result::Stay;
                           },
                           showWifi);
                       return Result::Stay;
                     },
                     nullptr});
    }
    std::vector<std::string> lines;
    if (net::online())
      lines.push_back(L("Verbunden mit \xE2\x80\x9E", "Connected to \xE2\x80\x9C") + net::ssid() + L("\xE2\x80\x9C.", "\xE2\x80\x9D."));
    if (its.empty()) lines.push_back(L("Keine Netze gefunden.", "No networks found."));
    list(L("WLAN", "Wi-Fi"), lines, its, showMain);
  });
}

static void enterCode() {
  ask(L("Mit Hermes verbinden", "Connect the online library"),
      {L("Auf hermes3000.ai/zen-writer: \xE2\x80\x9EZEN-Writer verbinden\xE2\x80\x9C klicken",
         "At hermes3000.ai/zen-writer click \xE2\x80\x9C" "Connect ZEN-Writer\xE2\x80\x9D"),
       L("und den angezeigten Code hier eintippen, dann Enter.", "and type the code shown there, then Enter.")},
      "",
      [](const std::string &v) {
        std::string code = v;
        wait(L("Mit Hermes verbinden", "Connect the online library"), L("Pr\xC3\xBC" "fe den Code \xE2\x80\xA6", "Checking the code \xE2\x80\xA6"), [code] {
          switch (hermes::pair(code)) {
            case hermes::PairResult::Ok:
              celebrate(L("Willkommen in der Ablage", "Welcome to the library"),
                        {L("Verbunden mit ", "Connected with ") + hermes::email() + ".",
                         L("Deine Texte sind ab jetzt in guten H\xC3\xA4nden.", "Your texts are in good hands now.")},
                      showMain);
              break;
            case hermes::PairResult::InvalidCode:
              message(L("Code ung\xC3\xBCltig", "Invalid code"),
                      {L("Der Code ist abgelaufen oder falsch.", "The code has expired or is wrong."),
                       L("Erzeuge im Browser einen neuen.", "Create a new one in the browser.")},
                      enterCode);
              break;
            case hermes::PairResult::Offline:
              message(L("Keine Verbindung", "No connection"), {L("Bitte zuerst das WLAN einrichten.", "Please set up Wi-Fi first.")}, showMain);
              break;
            default:
              message(L("Fehler", "Error"),
                      {L("Das hat nicht geklappt. Bitte sp\xC3\xA4ter noch einmal versuchen.", "That did not work. Please try again later.")},
                      showHermes);
          }
        });
        return Result::Stay;
      },
      showHermes, true);
}

static void showHermes() {
  if (!net::online()) {
    list(L("Hermes-Ablage", "Online library"), {L("Daf\xC3\xBCr braucht der ZEN-Writer WLAN.", "For this the ZEN-Writer needs Wi-Fi.")},
         {{L("WLAN einrichten", "Set up Wi-Fi"), "",
           [] {
             showWifi();
             return Result::Stay;
           },
           nullptr}},
         showMain);
    return;
  }
  if (!hermes::paired()) {
    list(L("Hermes-Ablage", "Online library"),
         {L("Deine Texte und B\xC3\xBC" "cher werden dort gesichert, und du kannst sie",
            "Your texts and books are backed up there, and you can read and"),
          L("lesen und herunterladen: hermes3000.ai/zen-writer", "download them: hermes3000.ai/zen-writer")},
         {{L("Code eingeben", "Enter code"), "",
           [] {
             enterCode();
             return Result::Stay;
           },
           nullptr}},
         showMain);
    return;
  }
  list(L("Hermes-Ablage", "Online library"), {L("Verbunden mit ", "Connected with ") + hermes::email() + "  \xC2\xB7  " + cloud::status()},
       {{L("Jetzt abgleichen", "Sync now"), "",
         [] {
           editor::save();
           wait(L("Hermes-Ablage", "Online library"), L("Gleiche ab \xE2\x80\xA6", "Syncing \xE2\x80\xA6"), [] {
             cloud::Outcome o = cloud::syncAll();
             message(o.ok ? L("Abgeglichen", "Synced") : L("Abgleich unvollst\xC3\xA4ndig", "Sync incomplete"), {o.message}, showHermes);
           });
           return Result::Stay;
         },
         nullptr},
        {L("Verbindung trennen", "Disconnect"), "",
         [] {
           message(L("Verbindung trennen?", "Disconnect?"),
                   {L("Der ZEN-Writer sendet dann keine Texte mehr an Hermes.", "The ZEN-Writer then stops sending texts to the library."),
                    L("Was schon in der Ablage ist, bleibt dort.", "What is already there stays there."), "",
                    L("Enter: trennen    Esc: abbrechen", "Enter: disconnect    Esc: cancel")},
                   showHermes);
           submit = [](const std::string &) {
             hermes::unpair();
             showHermes();
             return Result::Stay;
           };
           return Result::Stay;
         },
         nullptr}},
       showMain);
}

static void installUpdate() {
  editor::save();
  std::string v = ota::available();
  wait("Software", L("Lade Version ", "Downloading version ") + v + " \xE2\x80\xA6", [v] {
    ota::install([v](int percent) { screens::showUpdateProgress(v, percent); });
    // Only back here if it failed (on success the device restarts).
    message(L("Update fehlgeschlagen", "Update failed"),
            {L("Die neue Version lie\xC3\x9F sich nicht installieren.", "The new version could not be installed."),
             L("Der ZEN-Writer l\xC3\xA4uft mit der bisherigen weiter.", "The ZEN-Writer keeps running the previous one.")},
            showSoftware);
  });
}

// Opt-in: says where the recording goes before anything is sent.
static void showDictation() {
  bool on = dictation::enabled();
  std::vector<std::string> lines = {
      L("Tippe /diktat und Enter: der ZEN-Writer h\xC3\xB6rt zu, bis du Enter",
        "Type /dictate and Enter: the ZEN-Writer listens until you press"),
      L("dr\xC3\xBC" "ckst. Der Text erscheint Satz f\xC3\xBCr Satz, w\xC3\xA4hrend du sprichst.",
        "Enter. The text appears sentence by sentence while you speak."),
      L("Die Aufnahme geht \xC3\xBC" "ber Hermes zur Spracherkennung an OpenAI.",
        "The recording goes through Hermes to OpenAI for transcription."),
      L("Hermes speichert sie nicht. 60 Minuten im Monat.", "Hermes does not keep it. 60 minutes a month."),
  };
  std::vector<Item> its = {{on ? L("Ausschalten", "Switch off") : L("Einschalten", "Switch on"), on ? L("Diktieren ist an", "Dictation is on") : "", [on] {
                              dictation::setEnabled(!on);
                              showDictation();
                              return Result::Stay;
                            },
                            nullptr}};
  list(L("Diktieren", "Dictation"), lines, its, showMain);
}

static void showSoftware() {
  std::vector<std::string> lines = {std::string("ZEN-Writer ") + ota::version() + "  \xC2\xB7  Hermes 3000"};
  std::vector<Item> its;
  if (!ota::available().empty()) {
    lines.push_back("Version " + ota::available() + L(" ist verf\xC3\xBC" "gbar.", " is available."));
    its.push_back({L("Jetzt installieren", "Install now"), "", [] {
                     installUpdate();
                     return Result::Stay;
                   },
                   nullptr});
  }
  if (!hermes::paired())
    lines.push_back(L("Updates gibt es, sobald der ZEN-Writer mit Hermes verbunden ist.",
                      "Updates arrive once the ZEN-Writer is connected to the online library."));
  // Boards with battery and sensor (reTerminal): one line about the device itself.
  std::string device;
  int battery = peripherals::batteryPercent();
  if (battery >= 0) device = L("Akku ", "Battery ") + std::to_string(battery) + " %";
  float celsius, humidity;
  if (peripherals::climate(celsius, humidity)) {
    char climate[64];
    snprintf(climate, sizeof(climate), L("%.1f \xC2\xB0" "C, Luftfeuchte %.0f %%", "%.1f \xC2\xB0" "C, humidity %.0f %%"),
             celsius, humidity);
    std::string c = climate;
    size_t dot = c.find('.');
    if (!lang::en() && dot != std::string::npos && dot < 4) c[dot] = ',';  // German decimal comma
    device += (device.empty() ? "" : "  \xC2\xB7  ") + c;
  }
  if (!device.empty()) lines.push_back(device);
  its.push_back({L("Nach Updates suchen", "Check for updates"), "", [] {
                   wait("Software", L("Frage Hermes nach Updates \xE2\x80\xA6", "Checking for updates \xE2\x80\xA6"), [] {
                     if (!ota::check())
                       message("Software", {L("Hermes ist gerade nicht erreichbar.", "Hermes cannot be reached right now.")}, showSoftware);
                     else if (ota::available().empty())
                       message("Software", {L("Der ZEN-Writer ist auf dem neuesten Stand.", "The ZEN-Writer is up to date.")}, showSoftware);
                     else
                       showSoftware();
                   });
                   return Result::Stay;
                 },
                 nullptr});
  list("Software", lines, its, showMain);
}

// Language and keyboard layout. On a new device's first start the same list without a
// way back: the choice comes before anything else is read.
static void showLanguage(bool firstStart) {
  auto choose = [firstStart](lang::Lang l) {
    lang::set(l);  // also the matching layout
    if (firstStart) return Result::Close;
    showLanguage(false);
    return Result::Stay;
  };
  const char *chosen = L("gew\xC3\xA4hlt", "selected");
  bool known = lang::chosen() || !firstStart;
  std::vector<Item> its = {
      {"Deutsch", known && !lang::en() ? chosen : "", [choose] { return choose(lang::Lang::De); }, nullptr},
      {"English", known && lang::en() ? chosen : "", [choose] { return choose(lang::Lang::En); }, nullptr},
  };
  if (firstStart) {
    list("Sprache \xC2\xB7 Language", {}, its, nullptr);
    return;
  }
  bool us = lang::layout() == lang::Layout::Us;
  its.push_back({L("Tastaturbelegung", "Keyboard layout"), us ? "US (QWERTY)" : L("Deutsch (QWERTZ)", "German (QWERTZ)"),
                 [us] {
                   lang::setLayout(us ? lang::Layout::De : lang::Layout::Us);
                   showLanguage(false);
                   return Result::Stay;
                 },
                 nullptr});
  list(L("Sprache und Tastatur", "Language and keyboard"),
       {L("Die Tastaturbelegung folgt der Sprache und l\xC3\xA4sst sich hier umstellen.",
          "The keyboard layout follows the language and can be changed here.")},
       its, showMain);
}

void openLanguage() {
  submit = nullptr;
  showLanguage(true);
}

// ---- Input and drawing -------------------------------------------------------

void open() {
  submit = nullptr;
  showMain();
}

static int visibleRows() {
  int top = INFO_TOP + info.size() * INFO_PITCH + (info.empty() ? 0 : 8);
  return (LIST_BOTTOM - top) / ROW_PITCH;
}

Result handleKey(const KeyEvent &ev, bool *changed) {
  *changed = true;
  if (screen == Screen::Message || screen == Screen::Celebrate) {
    if (pending) return Result::Stay;  // still working
    if (submit && (ev.usage == keyboard::KEY_ENTER || ev.usage == keyboard::KEY_KP_ENTER)) {
      auto confirm = submit;
      submit = nullptr;
      return confirm("");
    }
    submit = nullptr;
    if (back) back();
    return Result::Stay;
  }
  if (ev.usage == keyboard::KEY_ESC) {
    if (!back) return Result::Close;
    auto b = back;
    b();
    return Result::Stay;
  }
  if (screen == Screen::Input) {
    switch (ev.usage) {
      case keyboard::KEY_ENTER:
      case keyboard::KEY_KP_ENTER:
        return submit ? submit(input) : Result::Stay;
      case keyboard::KEY_BACKSPACE:
        if (input.empty()) return Result::Stay;
        // Remove one UTF-8 character.
        do input.pop_back();
        while (!input.empty() && (static_cast<uint8_t>(input.back()) & 0xC0) == 0x80);
        return Result::Stay;
    }
    if (ev.ch && input.size() < 120) {
      uint16_t c = ev.ch;
      if (inputUpper && c >= 'a' && c <= 'z') c -= 32;
      input += text::encodeUtf8({c});
      return Result::Stay;
    }
    *changed = false;
    return Result::Stay;
  }
  // List
  int n = items.size();
  switch (ev.usage) {
    case keyboard::KEY_UP:
      selected = (selected + n - 1) % n;
      break;
    case keyboard::KEY_DOWN:
      selected = (selected + 1) % n;
      break;
    case keyboard::KEY_ENTER:
    case keyboard::KEY_KP_ENTER:
    case keyboard::KEY_RIGHT:
      // A copy: most entries open another list, which replaces `items` — and with it
      // the function that is still running.
      {
        auto select = items[selected].select;
        return select();
      }
    case keyboard::KEY_DELETE:
    case keyboard::KEY_BACKSPACE:
      if (items[selected].remove) items[selected].remove();
      else *changed = false;
      return Result::Stay;
    default:
      *changed = false;
      return Result::Stay;
  }
  int rows = visibleRows();
  if (selected < scrollTop) scrollTop = selected;
  if (selected >= scrollTop + rows) scrollTop = selected - rows + 1;
  return Result::Stay;
}

// Runs pending slow work; returns true if the screen changed.
bool tick() {
  if (!pending) return false;
  auto work = pending;
  pending = nullptr;
  work();
  return true;
}

Result takePendingResult() {
  Result r = pendingResult;
  pendingResult = Result::Stay;
  return r;
}

static void renderCelebration() {
  constexpr int T = draw::SCREEN_TOP;
  draw::checkMark(epd::WIDTH / 2, T + 70);
  draw::letterheadTitle(T + 128, title);
  int y = T + 172;
  for (const std::string &line : info) {
    draw::centered(FONT_UI, y, line);
    y += 22;
  }
  draw::centered(FONT_UI, T + 246, L("Weiter mit einer beliebigen Taste", "Press any key to continue"));
}

static void footer(const char *hint) {
  epd::fillRect(MARGIN_X, FOOTER_LINE_Y, WIDTH, 1, true);
  text::drawString(FONT_UI, MARGIN_X, FOOTER_Y, hint);
}

void render() {
  epd::clearBuffer(true);
  if (screen == Screen::Celebrate) {
    renderCelebration();
    return;
  }
  text::drawString(FONT_TEXT, MARGIN_X, TITLE_Y, title.c_str());
  int y = INFO_TOP;
  for (const std::string &line : info) {
    text::drawString(FONT_UI, MARGIN_X, y, line.c_str());
    y += INFO_PITCH;
  }
  if (!info.empty()) y += 8;

  if (screen == Screen::Message) {
    if (!pending) footer(submit ? "" : L("Weiter mit einer beliebigen Taste", "Press any key to continue"));
    return;
  }
  if (screen == Screen::Input) {
    y += 6;
    epd::fillRect(MARGIN_X, y, WIDTH, 2, true);
    epd::fillRect(MARGIN_X, y + 40, WIDTH, 2, true);
    int x = MARGIN_X + 10 + text::drawString(FONT_TEXT, MARGIN_X + 10, y + 7, input.c_str());
    epd::fillRect(x + 1, y + 9, 2, FONT_TEXT.height - 1, true);
    footer(L("Enter: \xC3\xBC" "bernehmen    Esc: zur\xC3\xBC" "ck", "Enter: confirm    Esc: back"));
    return;
  }
  int rows = visibleRows();
  for (int i = 0; i < rows && scrollTop + i < (int)items.size(); i++) {
    const Item &it = items[scrollTop + i];
    bool sel = scrollTop + i == selected;
    int rowY = y + i * ROW_PITCH;
    if (sel) epd::fillRect(MARGIN_X - 6, rowY, WIDTH + 12, ROW_PITCH - 2, true);
    text::drawString(FONT_TEXT, MARGIN_X + 4, rowY, it.label.c_str(), !sel);
    if (!it.hint.empty()) {
      int w = text::stringWidth(FONT_UI, it.hint.c_str());
      text::drawString(FONT_UI, MARGIN_X + WIDTH - w - 4, rowY + 7, it.hint.c_str(), !sel);
    }
  }
  if (scrollTop + rows < (int)items.size())
    text::drawString(FONT_UI, MARGIN_X + WIDTH - 40, y + rows * ROW_PITCH - 6, "\xE2\x80\xA6");
  bool canDelete = items[selected].remove != nullptr;
  footer(canDelete ? L("Pfeiltasten: w\xC3\xA4hlen    Enter: \xC3\xB6" "ffnen    Entf: l\xC3\xB6schen    Esc: zur\xC3\xBC" "ck",
                       "Arrows: choose    Enter: open    Del: delete    Esc: back")
                   : L("Pfeiltasten: w\xC3\xA4hlen    Enter: \xC3\xB6" "ffnen    Esc: zur\xC3\xBC" "ck",
                       "Arrows: choose    Enter: open    Esc: back"));
}

}  // namespace menu
