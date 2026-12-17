// Driver for the Seeed reTerminal E1001: 7.5" mono e-paper, 800x480, UC8179 (panel GDEY075T7).
// The controller protocol comes from GxEPD2's driver for this panel; we keep our own
// 1bpp frame buffer (1 = white, row-major, MSB first) so the rest of the firmware is unchanged.
// Pins from the Seeed wiki (reterminal_e10xx_with_arduino).
#include "epd.h"
#if defined(BOARD_RETERMINAL_E1001)
#include <SPI.h>
#include <gdey/GxEPD2_750_GDEY075T7.h>

namespace epd {

constexpr int PIN_SCK = 7, PIN_MOSI = 9, PIN_CS = 10, PIN_DC = 11, PIN_RST = 12, PIN_BUSY = 13;
// The microSD slot shares SCK/MOSI with the display: keep its chip select high.
constexpr int PIN_SD_CS = 14;

constexpr int ROW_BYTES = WIDTH / 8;
static uint8_t buffer[ROW_BYTES * HEIGHT];

static SPIClass spi(HSPI);
static GxEPD2_750_GDEY075T7 panel(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
// awake: controller initialised since the last sleep(). The controller forgets its
// "previous image" RAM in deep sleep, so the first update after waking is a full one.
static bool awake = false;

static void wake() {
  if (awake) return;
  panel.init(0, true, 2, false);  // initial: the first refresh is a full one
  awake = true;
}

void begin() {
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  spi.begin(PIN_SCK, -1, PIN_MOSI, -1);
  panel.selectSPI(spi, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  clearBuffer(true);
}

void clearBuffer(bool white) { memset(buffer, white ? 0xFF : 0x00, sizeof(buffer)); }

void setPixel(int x, int y, bool black) {
  if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;
  uint8_t &b = buffer[y * ROW_BYTES + x / 8];
  uint8_t mask = 0x80 >> (x % 8);
  if (black) b &= ~mask; else b |= mask;
}

void setPanelPixel(int x, int y, bool black) { setPixel(x, y, black); }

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
  panel.writeImageForFullRefresh(buffer, 0, 0, WIDTH, HEIGHT);
  panel.refresh(false);
}

// strong is a CrowPanel distinction (short vs long waveform); the UC8179's fast partial
// update already reaches full contrast, so both take the same path here.
void partialRefresh(bool strong) {
  (void)strong;
  if (!awake) {
    fullRefresh();
    return;
  }
  panel.writeImage(buffer, 0, 0, WIDTH, HEIGHT);
  panel.refresh(true);
}

// Nothing to settle: new ink already has full contrast. Ghosting is cleared by the full
// refresh main.cpp schedules after typing pauses.
void settle() {}

void sleep() {
  if (!awake) return;
  panel.hibernate();
  awake = false;
}

}  // namespace epd
#endif  // BOARD_RETERMINAL_E1001
