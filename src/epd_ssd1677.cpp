// Driver for the Seeed reTerminal Sticky: 3.97" mono e-paper, 800x480, SSD1677 (panel
// GDEM0397T81). The controller protocol comes from GxEPD2's driver for this panel; we keep our
// own 1bpp frame buffer at panel resolution (1 = white, row-major, MSB first) and draw the
// 5/4-scaled layout into it the way the LilyGo driver does (board.h).
// Pins from Seeed's factory firmware (main/boards/reterminal_e1005/config.h), as documented by
// the open ports (papyrix-reader docs/sticky-specifications.md).
#include "epd.h"
#if defined(BOARD_RETERMINAL_STICKY)
#include <SPI.h>
#include <gdem/GxEPD2_397_GDEM0397T81.h>

namespace epd {

constexpr int PIN_SCK = 13, PIN_MOSI = 14, PIN_CS = 15, PIN_DC = 16, PIN_RST = 17, PIN_BUSY = 18;
// The panel's supply rail, active high.
constexpr int PIN_POWER = 47;
// The microSD slot shares SCK/MOSI with the display: keep its chip select high.
constexpr int PIN_SD_CS = 8;

constexpr int PANEL_W = board::DISPLAY_WIDTH, PANEL_H = board::DISPLAY_HEIGHT;
constexpr int ROW_BYTES = PANEL_W / 8;
static uint8_t buffer[ROW_BYTES * PANEL_H];

static SPIClass spi(HSPI);
static GxEPD2_397_GDEM0397T81 panel(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
// awake: controller initialised since the last sleep(). The controller forgets its
// "previous image" RAM in deep sleep, so the first update after waking is a full one.
static bool awake = false;

static void wake() {
  if (awake) return;
  digitalWrite(PIN_POWER, HIGH);
  delay(10);
  panel.init(0, true, 2, false);  // initial: the first refresh is a full one
  // GxEPD2's fast full update fakes a high temperature (0x1A) and leaves the Sticky's
  // background grey, so old ink stands out lighter than the "white" around it. The normal
  // full update (0xF7) is what Seeed's ports use on this panel.
  panel.selectFastFullUpdate(false);
  awake = true;
}

void begin() {
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  pinMode(PIN_POWER, OUTPUT);
  digitalWrite(PIN_POWER, HIGH);
  spi.begin(PIN_SCK, -1, PIN_MOSI, -1);
  panel.selectSPI(spi, SPISettings(10000000, MSBFIRST, SPI_MODE0));
  clearBuffer(true);
}

void clearBuffer(bool white) { memset(buffer, white ? 0xFF : 0x00, sizeof(buffer)); }

void setPanelPixel(int x, int y, bool black) {
  if (x < 0 || x >= PANEL_W || y < 0 || y >= PANEL_H) return;
  uint8_t &b = buffer[y * ROW_BYTES + x / 8];
  uint8_t mask = 0x80 >> (x % 8);
  if (black) b &= ~mask; else b |= mask;
}

void setPixel(int x, int y, bool black) {
  if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;
  for (int py = toPanel(y); py < toPanel(y + 1); py++)
    for (int px = toPanel(x); px < toPanel(x + 1); px++) setPanelPixel(px, py, black);
}

void fillRect(int x, int y, int w, int h, bool black) {
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++) setPixel(xx, yy, black);
}

void drawBitmap(const uint8_t *bmp, int x0, int y0, int w, int h) {
  int rowBytes = (w + 7) / 8;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      bool white = bmp[y * rowBytes + x / 8] & (0x80 >> (x % 8));
      setPixel(x0 + x, y0 + y, !white);
    }
}

void fullRefresh() {
  wake();
  panel.writeImageForFullRefresh(buffer, 0, 0, PANEL_W, PANEL_H);
  panel.refresh(false);
}

// strong is a CrowPanel distinction (short vs long waveform); the SSD1677's fast partial
// update already reaches full contrast, so both take the same path here.
void partialRefresh(bool strong) {
  (void)strong;
  if (!awake) {
    fullRefresh();
    return;
  }
  panel.writeImage(buffer, 0, 0, PANEL_W, PANEL_H);
  panel.refresh(true);
  // The SSD1677 drives each pixel from its "previous" RAM to the new one. Without this the
  // previous RAM keeps the image of the last full refresh, and every later partial update
  // drives from that: the old screen shows through.
  panel.writeImageToPrevious(buffer, 0, 0, PANEL_W, PANEL_H);
}

// Nothing to settle: new ink already has full contrast. Ghosting is cleared by the full
// refresh main.cpp schedules after typing pauses.
void settle() {}

void dump() {
  Serial.printf("FB %d %d\n", PANEL_W, PANEL_H);
  for (int y = 0; y < PANEL_H; y++) {
    for (int i = 0; i < ROW_BYTES; i++) Serial.printf("%02X", buffer[y * ROW_BYTES + i]);
    Serial.println();
  }
  Serial.println("FBEND");
}

void sleep() {
  if (!awake) return;
  panel.hibernate();
  digitalWrite(PIN_POWER, LOW);
  digitalWrite(PIN_RST, LOW);  // no current into the unpowered controller
  awake = false;
}

}  // namespace epd
#endif  // BOARD_RETERMINAL_STICKY
