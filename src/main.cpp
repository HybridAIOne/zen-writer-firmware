// ZEN-Writer by Hermes 3000: a distraction-free typewriter on an e-paper board (CrowPanel
// 5.79" or reTerminal E1001, see board.h) with a Bluetooth keyboard. Starts with the splash and goes straight back to the last
// text, like paper left in a typewriter; on the very first start it explains pairing the
// keyboard. Esc (or the MENU button) opens the menu: texts, books, Wi-Fi, Hermes,
// software, demo. Texts are kept in Hermes when paired (cloud.cpp).
#include <Arduino.h>
#include "lang.h"
#include "board.h"
#include "buttons.h"
#include "cloud.h"
#include "demo.h"
#include "dictation.h"
#include "editor.h"
#include "gift.h"
#include "epd.h"
#include "hermes.h"
#include "improv.h"
#include "keyboard.h"
#include "library.h"
#include "menu.h"
#include "net.h"
#include "ota.h"
#include "peripherals.h"
#include "power.h"
#include "screens.h"

constexpr uint32_t SPLASH_MS = 2000;
// Deep sleep after this long without a key (boards with a battery, power.cpp).
#ifndef SLEEP_AFTER_S
#define SLEEP_AFTER_S (15 * 60)  // a test build passes -DSLEEP_AFTER_S=60
#endif
constexpr uint32_t SLEEP_AFTER_MS = SLEEP_AFTER_S * 1000UL;
constexpr uint32_t FACTORY_RESET_HOLD_MS = 2000;
constexpr uint32_t AUTOSAVE_AFTER_MS = 3000;
// Partial refreshes leave faint ghosts; clean up with a full refresh now and then.
constexpr int PARTIALS_BEFORE_FULL = board::PARTIALS_BEFORE_FULL;
constexpr uint32_t FULL_AFTER_PAUSE_MS = 2000;
constexpr uint32_t FULL_AFTER_IDLE_MS = 60000;
// After a typing pause, give freshly drawn text its full contrast (see epd::settle).
constexpr uint32_t SETTLE_AFTER_MS = 700;

enum class Mode { Greeting, Welcome, Editor, Menu, Demo };

static Mode mode = Mode::Editor;
static int partialsSinceFull = 0;
static uint32_t lastActivity = 0;
static bool wantFull = false;
static bool needsSettle = false;
static char lastStatus[128] = "";
// The idle clean-up (FULL_AFTER_IDLE_MS) is for ghosts of typing and menus. Without
// this flag the clock's minute tick would trigger it, and the panel would flash every
// minute while nobody writes.
static bool inputSinceFull = false;
// A short message in the status line (dictation results), until noticeUntil.
static std::string notice;
static uint32_t noticeUntil = 0;
constexpr uint32_t NOTICE_MS = 6000;

static void showNotice(const std::string &text) {
  notice = text;
  noticeUntil = millis() + NOTICE_MS;
}
static bool welcomeConnecting = false;

static void statusText(char *out, size_t n) {
  if (dictation::recording()) {
    // Every second: the panel refreshes during a dictation anyway (the text arrives
    // piece by piece), and the recording runs on the other core. In 5-second steps a
    // short dictation sat at 0:00 and looked stuck.
    uint32_t sec = dictation::elapsedMs() / 1000;
    snprintf(out, n, L("Diktat l\xC3\xA4uft  \xC2\xB7  %lu:%02lu  \xC2\xB7  Enter beendet, Esc bricht ab",
                       "Dictating  \xC2\xB7  %lu:%02lu  \xC2\xB7  Enter stops, Esc cancels"),
             (unsigned long)(sec / 60), (unsigned long)(sec % 60));
    return;
  }
  if (dictation::active()) {
    snprintf(out, n, "%s", L("Diktat: der letzte Satz kommt \xE2\x80\xA6", "Dictation: the last sentence is on its way \xE2\x80\xA6"));
    return;
  }
  if (!notice.empty() && (int32_t)(noticeUntil - millis()) > 0) {
    snprintf(out, n, "%s", notice.c_str());
    return;
  }
  switch (keyboard::state()) {
    case keyboard::State::Scanning:
      if (keyboard::hasBond())
        snprintf(out, n, "%s", L("Tastatur: zum Aufwecken eine Taste dr\xC3\xBC" "cken", "Keyboard: press a key to wake it"));
      else
        snprintf(out, n, L("Tastatur koppeln \xE2\x80\x93 Code: %06lu", "Pair keyboard \xE2\x80\x93 code: %06lu"), (unsigned long)keyboard::passkey());
      break;
    case keyboard::State::Connecting:
      // A second keyboard pairs from the editor, not the welcome screen: the code has to
      // stand here, or nobody can type it.
      if (keyboard::pairingNew())
        snprintf(out, n, L("%s koppeln \xE2\x80\x93 Code: %06lu, dann Enter", "Pair %s \xE2\x80\x93 code: %06lu, then Enter"), keyboard::deviceName(),
                 (unsigned long)keyboard::passkey());
      else
        snprintf(out, n, L("Verbinde mit %s \xE2\x80\xA6", "Connecting to %s \xE2\x80\xA6"), keyboard::deviceName());
      break;
    case keyboard::State::Connected:
      if (hermes::paired())
        snprintf(out, n, L("%s  \xC2\xB7  Hermes: %s", "%s  \xC2\xB7  Library: %s"), keyboard::deviceName(), cloud::status().c_str());
      else
        snprintf(out, n, "%s", keyboard::deviceName());
      break;
  }
  // Boards with a clock and a battery (reTerminal): time and charge on the right.
  struct tm now;
  if (peripherals::localTime(now)) {
    size_t len = strlen(out);
    snprintf(out + len, n - len, "  \xC2\xB7  %02d:%02d", now.tm_hour, now.tm_min);
  }
  int battery = peripherals::batteryPercent();
  if (battery >= 0) {
    size_t len = strlen(out);
    snprintf(out + len, n - len, "  \xC2\xB7  %d %%", battery);
  }
}

// Next byte of debug text from the USB serial port. Improv packets from the
// browser installer are answered on the way and never reach the editor.
static bool nextSerialByte(uint8_t &b) {
  static uint8_t queue[8];
  static size_t queueLen = 0, queuePos = 0;
  while (queuePos == queueLen) {
    if (!Serial.available()) return false;
    queueLen = improv::feed(Serial.read(), queue);
    queuePos = 0;
  }
  b = queue[queuePos++];
  return true;
}

// Debug input: text sent over the USB serial port is typed into the editor.
static bool nextSerialEvent(keyboard::KeyEvent &ev) {
  static uint16_t pendingCp = 0;
  static int pendingBytes = 0;
  uint8_t b;
  while (nextSerialByte(b)) {
    if (pendingBytes > 0) {
      pendingCp = (pendingCp << 6) | (b & 0x3F);
      if (--pendingBytes > 0) continue;
      ev = {0, 0, pendingCp};
      return true;
    }
    if (b == 0x02) {  // STX: a setup command from tools/gift.py, not text
      gift::serialCommand();
      continue;
    }
#if !defined(BOARD_RETERMINAL_E1001)
    if (b == 0x13) {  // Ctrl+S: frame buffer to Serial, for a look from the computer
      epd::dump();
      continue;
    }
#endif
    if (b >= 0xE0) { pendingCp = b & 0x0F; pendingBytes = 2; continue; }
    if (b >= 0xC0) { pendingCp = b & 0x1F; pendingBytes = 1; continue; }
    if (b == '\r' || b == '\n') ev = {keyboard::KEY_ENTER, 0, 0};
    else if (b == 0x7F || b == 0x08) ev = {keyboard::KEY_BACKSPACE, 0, 0};
    else if (b == 0x1B) ev = {keyboard::KEY_ESC, 0, 0};
    else if (b == 0x10) ev = {keyboard::KEY_UP, 0, 0};    // Ctrl+P
    else if (b == 0x0E) ev = {keyboard::KEY_DOWN, 0, 0};  // Ctrl+N
    else if (b == 0x04) ev = {keyboard::KEY_DELETE, 0, 0};  // Ctrl+D
    else if (b >= 0x20 && b < 0x7F) ev = {0, 0, b};
    else continue;
    return true;
  }
  return false;
}

static bool nextInput(keyboard::KeyEvent &ev) {
  if (keyboard::nextEvent(ev)) return true;
  if (buttons::nextEvent(ev)) {
    if (mode == Mode::Editor) buttons::forEditor(ev);
    return true;
  }
  return nextSerialEvent(ev);
}

// The Vorführmodus runs until any key or button is pressed.
static bool demoShouldStop() {
  keyboard::update();
  keyboard::KeyEvent ev;
  return nextInput(ev);
}

static void redraw(bool full) {
  switch (mode) {
    case Mode::Menu: menu::render(); break;
    case Mode::Welcome: screens::renderWelcome(keyboard::passkey(), welcomeConnecting); break;
    case Mode::Greeting: gift::render(); break;
    default: editor::render(lastStatus);
  }
  uint32_t t = millis();
  if (full) {
    epd::fullRefresh();
    partialsSinceFull = 0;
    inputSinceFull = false;
    needsSettle = false;
  } else {
    // Typing gets the fast pass plus a settle in the pause; menus and the other
    // full-screen views one strong pass (see epd::partialRefresh).
    bool typing = mode == Mode::Editor;
    epd::partialRefresh(!typing);
    partialsSinceFull++;
    needsSettle = typing;
  }
  Serial.printf("display: %s refresh in %lu ms\n", full ? "full" : "partial", (unsigned long)(millis() - t));
}

// "/diktat" + Enter in the editor.
static void startDictation() {
  if (!dictation::supported()) {
    showNotice(L("Dieses Ger\xC3\xA4t hat kein Mikrofon", "This device has no microphone"));
  } else if (!dictation::enabled()) {
    showNotice(L("Diktieren ist aus \xE2\x80\x93 einschalten im Men\xC3\xBC unter \xE2\x80\x9E" "Diktieren\xE2\x80\x9C",
                 "Dictation is off \xE2\x80\x93 switch it on in the menu under \xE2\x80\x9C" "Dictation\xE2\x80\x9D"));
  } else if (!net::online() || !hermes::paired()) {
    showNotice(L("Diktieren braucht WLAN und die Verbindung zu Hermes", "Dictation needs Wi-Fi and the online library"));
  } else if (!dictation::start(editor::textBeforeCursor(300))) {
    showNotice(L("Das Mikrofon startet nicht", "The microphone does not start"));
  }
}

// While a dictation runs: put each recognised piece at the cursor as it arrives.
static bool collectDictation() {
  static bool wasActive = false;
  bool changed = false;
  std::string piece;
  while (dictation::takeText(piece)) {
    editor::insertText(piece);
    changed = true;
  }
  while (dictation::takeNotice(piece)) {
    showNotice(piece);
    changed = true;
  }
  bool active = dictation::active();
  if (wasActive && !active) {
    int left = dictation::remainingSeconds();
    if (left >= 0 && left < 10 * 60)
      showNotice(L("Diktat fertig  \xC2\xB7  noch ", "Dictation done  \xC2\xB7  ") + std::to_string(left / 60) +
                 L(" Minuten in diesem Monat", " minutes left this month"));
    lastActivity = millis();
    changed = true;
  }
  wasActive = active;
  return changed;
}

// Boot with MENU held: ask, then forget keyboard, Wi-Fi and Hermes. Texts stay.
static void factoryResetIfAsked() {
  uint32_t start = millis();
  while (buttons::menuHeld()) {
    if (millis() - start > FACTORY_RESET_HOLD_MS) break;
    delay(20);
  }
  if (!buttons::menuHeld()) return;
  screens::renderResetQuestion();
  epd::fullRefresh();
  while (buttons::menuHeld()) delay(20);  // let go first
  uint32_t asked = millis();
  while (millis() - asked < 30000) {
    if (buttons::exitPressed()) return;
    if (buttons::okPressed()) {
      keyboard::forgetBonds();
      net::forget();
      hermes::unpair();
      gift::arm();  // a present is handed over as it came: with its greeting
      screens::renderResetDone();
      epd::fullRefresh();
      delay(1500);
      ESP.restart();
    }
    delay(20);
  }
}

// Without a paired or connected keyboard the welcome screen (with the pairing code) is
// the place to be, not the editor.
static bool keyboardReady() {
  return keyboard::hasBond() || keyboard::state() == keyboard::State::Connected;
}

// Editor, or on a device without a keyboard the welcome screen — preceded on a new device
// by the choice of language, so the welcome is already in that language.
static void enterStartMode() {
  if (keyboardReady()) {
    mode = Mode::Editor;
  } else if (!lang::chosen()) {
    menu::openLanguage();
    mode = Mode::Menu;
  } else {
    mode = Mode::Welcome;
  }
}

void setup() {
  power::begin();
  Serial.begin(115200);
  if (board::PIN_LED >= 0) {
    pinMode(board::PIN_LED, OUTPUT);
    digitalWrite(board::PIN_LED, board::LED_ACTIVE_LOW ? LOW : HIGH);
  }
  Serial.printf("ZEN-Writer %s on %s starting\n", ota::version(), board::NAME);
  Serial.printf("heap %u, psram %u\n", ESP.getFreeHeap(), ESP.getPsramSize());

  lang::begin();  // before the splash and the library: both speak the device's language
  epd::begin();
  buttons::begin();
  peripherals::begin();
  bool woke = power::wokeFromSleep();
  if (woke) Serial.println("power: woke from sleep");
  else demo::showSplash();  // waking up goes straight back to the text
  uint32_t splashShown = millis();

  library::begin();
  editor::open(library::currentTextId());
  hermes::begin();
  net::begin();
  keyboard::begin();
  factoryResetIfAsked();
  buttons::flush();  // the presses that answered the reset question are not editor input
  while (!woke && millis() - splashShown < SPLASH_MS) delay(20);

  // A device that already had a keyboard paired before languages existed was German.
  if (!lang::chosen() && keyboard::hasBond()) lang::set(lang::Lang::De);

  // Straight back to the last text — unless no keyboard was ever paired.
  enterStartMode();
  if (gift::pending()) mode = Mode::Greeting;
  statusText(lastStatus, sizeof(lastStatus));
  redraw(true);
}

static void handleMenuResult(menu::Result r, bool menuChanged, bool &changed) {
  switch (r) {
    case menu::Result::Stay:
      changed |= menuChanged;
      break;
    case menu::Result::OpenText:
      editor::open(library::currentTextId());
      mode = keyboardReady() ? Mode::Editor : Mode::Welcome;
      changed = true;
      break;
    case menu::Result::Close:
      // Also the end of the first-start language choice: on to the welcome screen.
      mode = keyboardReady() ? Mode::Editor : Mode::Welcome;
      changed = true;
      break;
    case menu::Result::FullRefresh:
      mode = Mode::Editor;
      wantFull = true;
      break;
    case menu::Result::Demo:
      mode = Mode::Demo;
      break;
  }
}

// Saves, syncs once more, leaves a note on the page and sleeps until a button is
// pressed. The greeting and welcome screens stay as they are; they show again on waking.
static void goToSleep() {
  if (editor::dirty()) editor::save();
  if (hermes::paired() && net::online()) cloud::syncAll();
  if (mode == Mode::Menu) mode = Mode::Editor;
  if (mode == Mode::Editor) {
    strlcpy(lastStatus, L("Schl\xC3\xA4" "ft \xE2\x80\x93 zum Weiterschreiben eine Taste oben am Ger\xC3\xA4t dr\xC3\xBC" "cken",
                          "Asleep \xE2\x80\x93 press a button on top of the device to continue"),
            sizeof(lastStatus));
    redraw(true);
  }
  epd::sleep();
  power::deepSleep();
}

static void sleepIfIdle() {
  if (!power::autoSleep() || millis() - lastActivity < SLEEP_AFTER_MS) return;
  if (dictation::active() || keyboard::keyHeld()) return;
  goToSleep();
}

void loop() {
  keyboard::update();

  if (mode == Mode::Demo) {
    while (!demo::run(demoShouldStop)) {
    }
    mode = Mode::Editor;
    lastActivity = millis();
    redraw(true);
    return;
  }

  if (mode == Mode::Greeting) {
    sleepIfIdle();
    keyboard::KeyEvent ev;
    if (nextInput(ev)) {  // any key or device button
      gift::markShown();
      enterStartMode();
      lastActivity = millis();
      redraw(true);
    }
    delay(20);
    return;
  }

  if (mode == Mode::Welcome) {
    sleepIfIdle();
    bool connecting = keyboard::state() == keyboard::State::Connecting;
    if (keyboard::state() == keyboard::State::Connected) {
      mode = Mode::Editor;
      redraw(true);
    } else if (connecting != welcomeConnecting) {
      welcomeConnecting = connecting;
      redraw(false);
    }
    keyboard::KeyEvent ev;
    while (buttons::nextEvent(ev) || nextSerialEvent(ev)) {
      buttons::forEditor(ev);  // one-button board: held = Esc here too
      // The menu (Wi-Fi, Hermes) is reachable from the welcome screen via the buttons.
      if (ev.usage == keyboard::KEY_ESC) {
        menu::open();
        mode = Mode::Menu;
        redraw(false);
      }
    }
    delay(20);
    return;
  }

  bool changed = false;
  keyboard::KeyEvent ev;
  while (nextInput(ev)) {
    lastActivity = millis();
    if (mode == Mode::Editor && dictation::active()) {
      // While dictating only Enter (stop listening) and Esc (discard the rest) count:
      // typing would land between the pieces still on their way.
      if ((ev.usage == keyboard::KEY_ENTER || ev.usage == keyboard::KEY_KP_ENTER) && dictation::recording()) {
        dictation::stop();
        changed = true;
      } else if (ev.usage == keyboard::KEY_ESC) {
        dictation::cancel();
        showNotice(L("Diktat beendet, der Rest verworfen", "Dictation stopped, the rest discarded"));
        changed = true;
      }
      continue;
    }
    if (mode == Mode::Editor) {
      if (ev.usage == keyboard::KEY_ESC) {
        editor::save();
        menu::open();
        mode = Mode::Menu;
        changed = true;
      } else {
        changed |= editor::handleKey(ev);
        if (editor::takeCommand() == editor::Command::Dictate) startDictation();
      }
      continue;
    }
    bool menuChanged = false;
    handleMenuResult(menu::handleKey(ev, &menuChanged), menuChanged, changed);
    if (mode == Mode::Demo) return;
  }

  if (editor::dirty() && millis() - editor::lastEditMillis() > AUTOSAVE_AFTER_MS) {
    editor::save();
    changed = true;  // status bar shows "gespeichert"
  }

  if (mode == Mode::Editor) changed |= collectDictation();
  if (changed) inputSinceFull = true;
  peripherals::update();
  char status[128];
  statusText(status, sizeof(status));
  if (strcmp(status, lastStatus) != 0) {
    strlcpy(lastStatus, status, sizeof(lastStatus));
    changed = true;
  }

  uint32_t idle = millis() - lastActivity;
  // No sync or update during a dictation: it uploads too, and a second TLS session
  // at the same time is more memory than the device likes to spare.
  if (mode == Mode::Editor && !dictation::active()) {
    cloud::update(idle);
    ota::update(idle, [](int percent) { screens::showUpdateProgress(ota::available(), percent); });
  }

  if (mode != Mode::Demo) sleepIfIdle();

  bool cleanup = partialsSinceFull > 0 &&
                 ((partialsSinceFull >= PARTIALS_BEFORE_FULL && idle > FULL_AFTER_PAUSE_MS) ||
                  (inputSinceFull && idle > FULL_AFTER_IDLE_MS));
  if (wantFull || cleanup) {
    wantFull = false;
    redraw(true);
  } else if (changed) {
    redraw(false);
    // A "please wait" screen is up now: do the slow work behind it, then show the result.
    if (mode == Mode::Menu && menu::tick()) {
      bool ignored = false;
      handleMenuResult(menu::takePendingResult(), true, ignored);
      redraw(false);
    }
  } else if (needsSettle && idle > SETTLE_AFTER_MS && !keyboard::keyHeld()) {
    epd::settle();
    needsSettle = false;
  }
  delay(5);
}
