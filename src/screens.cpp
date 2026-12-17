#include "screens.h"
#include <cstdio>
#include "draw.h"
#include "epd.h"
#include "text.h"

namespace screens {

constexpr int T = draw::SCREEN_TOP;

void renderWelcome(uint32_t passkey, bool connecting) {
  epd::clearBuffer(true);
  draw::letterheadTitle(T + 22, "Willkommen beim ZEN-Writer");
  const int x = epd::WIDTH > 700 ? 120 : 24;  // the steps are long lines: less indent on a narrow layout
  text::drawString(FONT_UI, x, T + 72, "1.  Schalte deine Tastatur ein und bringe sie in den Kopplungsmodus");
  text::drawString(FONT_UI, x + 22, T + 94, "(meist eine Bluetooth-Taste ein paar Sekunden gedr\xC3\xBC" "ckt halten).");
  text::drawString(FONT_UI, x, T + 124, "2.  Fragt sie nach einem Code, tippe ihn auf der Tastatur und dr\xC3\xBC" "cke Enter:");

  char code[16];
  snprintf(code, sizeof(code), "%03lu %03lu", (unsigned long)(passkey / 1000), (unsigned long)(passkey % 1000));
  draw::centered(FONT_TEXT, T + 156, code);

  draw::centered(FONT_UI, T + 206,
                 connecting ? "Tastatur gefunden \xE2\x80\x93 verbinde \xE2\x80\xA6"
                            : "Der ZEN-Writer sucht nach deiner Tastatur \xE2\x80\xA6");
  draw::centered(FONT_UI, T + 240, "WLAN und Hermes-Ablage richtest du sp\xC3\xA4ter im Men\xC3\xBC ein (Esc).");
}

void renderResetQuestion() {
  epd::clearBuffer(true);
  draw::letterheadTitle(T + 40, "Werkseinstellungen");
  draw::centered(FONT_UI, T + 96, "Tastatur-Kopplung, WLAN und die Verbindung zu Hermes werden gel\xC3\xB6scht.");
  draw::centered(FONT_UI, T + 120, "Deine B\xC3\xBC" "cher und Texte bleiben erhalten.");
#if defined(BOARD_RETERMINAL_E1001)
  draw::centered(FONT_TEXT, T + 170, "Gr\xC3\xBCne Taste: zur\xC3\xBC" "cksetzen");
  draw::centered(FONT_UI, T + 212, "Mittlere Taste: abbrechen");
#elif defined(BOARD_LILYGO_T5_47_S3)
  draw::centered(FONT_TEXT, T + 170, "Taste kurz dr\xC3\xBC" "cken: zur\xC3\xBC" "cksetzen");
  draw::centered(FONT_UI, T + 212, "Nichts tun: abbrechen (nach 30 Sekunden)");
#else
  draw::centered(FONT_TEXT, T + 170, "Drehrad dr\xC3\xBC" "cken: zur\xC3\xBC" "cksetzen");
  draw::centered(FONT_UI, T + 212, "EXIT: abbrechen");
#endif
}

void renderResetDone() {
  epd::clearBuffer(true);
  draw::checkMark(epd::WIDTH / 2, T + 80);
  draw::letterheadTitle(T + 140, "Zur\xC3\xBC" "ckgesetzt");
  draw::centered(FONT_UI, T + 186, "Der ZEN-Writer startet neu.");
}

void showUpdateProgress(const std::string &version, int percent) {
  epd::clearBuffer(true);
  draw::letterheadTitle(T + 60, "Neue Version " + version);
  draw::centered(FONT_UI, T + 110, "Wird installiert \xE2\x80\x93 bitte nicht ausschalten.");
  const int w = 400, x = (epd::WIDTH - w) / 2, y = T + 150;
  epd::fillRect(x, y, w, 2, true);
  epd::fillRect(x, y + 20, w, 2, true);
  epd::fillRect(x, y, 2, 22, true);
  epd::fillRect(x + w - 2, y, 2, 22, true);
  epd::fillRect(x + 4, y + 4, (w - 8) * percent / 100, 14, true);
  char line[32];
  snprintf(line, sizeof(line), "%d %%", percent);
  draw::centered(FONT_UI, T + 190, line);
  draw::centered(FONT_UI, T + 236, "Deine Texte bleiben, wie sie sind.");
  epd::partialRefresh();
}

}  // namespace screens
