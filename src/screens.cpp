#include "screens.h"
#include "lang.h"
#include <cstdio>
#include "draw.h"
#include "epd.h"
#include "text.h"

namespace screens {

constexpr int T = draw::SCREEN_TOP;

void renderWelcome(uint32_t passkey, bool connecting) {
  epd::clearBuffer(true);
  draw::letterheadTitle(T + 22, L("Willkommen beim ZEN-Writer", "Welcome to the ZEN-Writer"));
  const int x = epd::WIDTH > 700 ? 120 : 24;  // the steps are long lines: less indent on a narrow layout
  text::drawString(FONT_UI, x, T + 72, L("1.  Schalte deine Tastatur ein und bringe sie in den Kopplungsmodus",
                                             "1.  Switch your keyboard on and put it into pairing mode"));
  text::drawString(FONT_UI, x + 22, T + 94, L("(meist eine Bluetooth-Taste ein paar Sekunden gedr\xC3\xBC" "ckt halten).",
                                                  "(usually by holding a Bluetooth key for a few seconds)."));
  text::drawString(FONT_UI, x, T + 124, L("2.  Fragt sie nach einem Code, tippe ihn auf der Tastatur und dr\xC3\xBC" "cke Enter:",
                                              "2.  If it asks for a code, type it on the keyboard and press Enter:"));

  char code[16];
  snprintf(code, sizeof(code), "%03lu %03lu", (unsigned long)(passkey / 1000), (unsigned long)(passkey % 1000));
  draw::centered(FONT_TEXT, T + 156, code);

  draw::centered(FONT_UI, T + 206,
                 connecting ? L("Tastatur gefunden \xE2\x80\x93 verbinde \xE2\x80\xA6", "Keyboard found \xE2\x80\x93 connecting \xE2\x80\xA6")
                            : L("Der ZEN-Writer sucht nach deiner Tastatur \xE2\x80\xA6", "The ZEN-Writer is looking for your keyboard \xE2\x80\xA6"));
  draw::centered(FONT_UI, T + 240, L("WLAN und Hermes-Ablage richtest du sp\xC3\xA4ter im Men\xC3\xBC ein (Esc).",
                                     "Wi-Fi and the online library can be set up later in the menu (Esc)."));
}

void renderResetQuestion() {
  epd::clearBuffer(true);
  draw::letterheadTitle(T + 40, L("Werkseinstellungen", "Factory reset"));
  draw::centered(FONT_UI, T + 96, L("Tastatur-Kopplung, WLAN und die Verbindung zu Hermes werden gel\xC3\xB6scht.",
                                     "Keyboard pairing, Wi-Fi and the library connection are cleared."));
  draw::centered(FONT_UI, T + 120, L("Deine B\xC3\xBC" "cher und Texte bleiben erhalten.", "Your books and texts stay."));
#if defined(BOARD_RETERMINAL_E1001)
  draw::centered(FONT_TEXT, T + 170, L("Gr\xC3\xBCne Taste: zur\xC3\xBC" "cksetzen", "Green button: reset"));
  draw::centered(FONT_UI, T + 212, L("Mittlere Taste: abbrechen", "Middle button: cancel"));
#elif defined(BOARD_RETERMINAL_STICKY)
  draw::centered(FONT_TEXT, T + 170, L("Einschalttaste: zur\xC3\xBC" "cksetzen", "Power button: reset"));
  draw::centered(FONT_UI, T + 212, L("Taste runter: abbrechen", "Down button: cancel"));
#elif defined(BOARD_LILYGO_T5_47_S3)
  draw::centered(FONT_TEXT, T + 170, L("Taste kurz dr\xC3\xBC" "cken: zur\xC3\xBC" "cksetzen", "Press the button briefly: reset"));
  draw::centered(FONT_UI, T + 212, L("Nichts tun: abbrechen (nach 30 Sekunden)", "Do nothing: cancel (after 30 seconds)"));
#else
  draw::centered(FONT_TEXT, T + 170, L("Drehrad dr\xC3\xBC" "cken: zur\xC3\xBC" "cksetzen", "Press the dial: reset"));
  draw::centered(FONT_UI, T + 212, L("EXIT: abbrechen", "EXIT: cancel"));
#endif
}

void renderResetDone() {
  epd::clearBuffer(true);
  draw::checkMark(epd::WIDTH / 2, T + 80);
  draw::letterheadTitle(T + 140, L("Zur\xC3\xBC" "ckgesetzt", "Reset done"));
  draw::centered(FONT_UI, T + 186, L("Der ZEN-Writer startet neu.", "The ZEN-Writer restarts."));
}

void showUpdateProgress(const std::string &version, int percent) {
  epd::clearBuffer(true);
  draw::letterheadTitle(T + 60, L("Neue Version ", "New version ") + version);
  draw::centered(FONT_UI, T + 110, L("Wird installiert \xE2\x80\x93 bitte nicht ausschalten.", "Installing \xE2\x80\x93 please do not switch off."));
  const int w = 400, x = (epd::WIDTH - w) / 2, y = T + 150;
  epd::fillRect(x, y, w, 2, true);
  epd::fillRect(x, y + 20, w, 2, true);
  epd::fillRect(x, y, 2, 22, true);
  epd::fillRect(x + w - 2, y, 2, 22, true);
  epd::fillRect(x + 4, y + 4, (w - 8) * percent / 100, 14, true);
  char line[32];
  snprintf(line, sizeof(line), "%d %%", percent);
  draw::centered(FONT_UI, T + 190, line);
  draw::centered(FONT_UI, T + 236, L("Deine Texte bleiben, wie sie sind.", "Your texts stay as they are."));
  epd::partialRefresh();
}

}  // namespace screens
