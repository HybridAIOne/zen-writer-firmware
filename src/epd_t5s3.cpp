// Driver for the LilyGo T5 4.7" E-Paper S3: ED047TC1, 960x540, no display controller — the
// ESP32 drives the panel's source and gate lines itself (LilyGo-EPD47, esp32s3 branch).
// We keep our own 1bpp frame buffer (1 = white, row-major, MSB first) like the other boards
// and push only what changed: pixels that turned black get darkening pulses, pixels that
// turned white lightening ones, rows without a change are skipped. So a keystroke costs a
// few dozen rows instead of the whole panel.
//
// Pulse strength measured on the device (2026-12-14, 110-row band): 8 passes of 100 µs reach
// the black of LilyGo's own grayscale draw; 4 passes are close to it at half the time.
// Fully driven: ~80 ms per keystroke for a line of text.
#include "epd.h"
#if defined(BOARD_LILYGO_T5_47_S3)
#include <esp_heap_caps.h>
#include "ed047tc1.h"
#include "epd_driver.h"

extern "C" void ckv_wait_idle(void);  // epd_t5s3_rmt.c

namespace epd {

// Panel pixels; WIDTH/HEIGHT (epd.h) are layout pixels, 3/2 times fewer (board.h).
constexpr int PANEL_W = board::DISPLAY_WIDTH, PANEL_H = board::DISPLAY_HEIGHT;
static_assert(PANEL_W == EPD_WIDTH && PANEL_H == EPD_HEIGHT, "board.h does not match the panel");

constexpr int ROW_BYTES = PANEL_W / 8;
// One pass = every changed row driven for PASS_TIME (in 1/10 µs).
constexpr int PASS_TIME = 1000;
constexpr int PASSES_FAST = 4;    // typing: nearly black, ~half the time
constexpr int PASSES_STRONG = 8;  // menus, settle, full refresh: full black

static uint8_t *buffer = nullptr;  // what the firmware draws
static uint8_t *shown = nullptr;   // what the panel shows (as far as we drove it)
static bool known = false;         // shown is valid (false at boot and after sleep)
// Rows typed with the fast pass since the last settle; [settleTop, settleBottom).
static int settleTop = PANEL_H, settleBottom = 0;

static uint16_t pulseLut[256];  // 8 pixels (LSB = first) -> 2 bits each, 01 = darken
static uint8_t reversed[256];   // our MSB-first bytes -> LSB-first

enum class Drive { Diff, Full };

// Fills one output row. Byte n of the output holds pixels 4n..4n+3, pixel 0 in bits 0-1
// (the S3 path; the original ESP32 one swaps 16-bit halves). 01 darkens, 10 lightens.
static void fillRow(uint8_t *out, int y, Drive drive) {
  const uint8_t *t = buffer + y * ROW_BYTES, *s = shown + y * ROW_BYTES;
  uint16_t *out16 = (uint16_t *)out;
  for (int j = 0; j < ROW_BYTES; j++) {
    uint8_t white = reversed[t[j]];
    uint8_t dark, light;
    if (drive == Drive::Full) {
      dark = ~white;
      light = white;
    } else {
      uint8_t was = reversed[s[j]];
      dark = was & ~white;
      light = white & ~was;
    }
    out16[j] = pulseLut[dark] | (pulseLut[light] << 1);
  }
}

// One frame over rows [y0, y1); the rest is skipped with bare gate pulses. Two line buffers
// alternate: while one is shifted out, the next row is written into the other. So leaving
// the band, each buffer is blanked only when it is the one being written (LilyGo's skip_row
// blanks both at once, including the one still shifting out the band's last row — that row
// was then never driven, and a moved menu bar left its edge behind as a thin line).
static void pushFrame(int y0, int y1, Drive drive) {
  epd_start_frame();
  int skipping = 0;
  for (int y = 0; y < PANEL_H; y++) {
    if (y < y0 || y >= y1) {
      ckv_wait_idle();
      if (skipping < 2) {
        // First: latches the band's last row with the full drive time. Second: latches the
        // blank row. After that both buffers are blank and rows can be skipped.
        memset(epd_get_current_buffer(), 0, PANEL_W / 4);
        epd_output_row(skipping == 0 ? PASS_TIME : 10);
      } else {
        epd_skip();
      }
      skipping++;
      continue;
    }
    skipping = 0;
    fillRow(epd_get_current_buffer(), y, drive);
    ckv_wait_idle();
    epd_output_row(PASS_TIME);
  }
  ckv_wait_idle();
  if (!skipping) epd_output_row(PASS_TIME);
  ckv_wait_idle();
  epd_end_frame();
}

static void drive(int y0, int y1, Drive how, int passes) {
  if (y0 >= y1) return;
  epd_poweron();
  for (int p = 0; p < passes; p++) pushFrame(y0, y1, how);
  epd_poweroff();
}

// First and last+1 row where buffer and shown differ; y0 == y1 when nothing changed.
static void changedRows(int &y0, int &y1) {
  y0 = 0;
  while (y0 < PANEL_H && !memcmp(buffer + y0 * ROW_BYTES, shown + y0 * ROW_BYTES, ROW_BYTES)) y0++;
  y1 = PANEL_H;
  while (y1 > y0 && !memcmp(buffer + (y1 - 1) * ROW_BYTES, shown + (y1 - 1) * ROW_BYTES, ROW_BYTES))
    y1--;
}

void begin() {
  for (int v = 0; v < 256; v++) {
    uint16_t pulse = 0;
    uint8_t rev = 0;
    for (int b = 0; b < 8; b++)
      if (v & (1 << b)) {
        pulse |= 1 << (2 * b);
        rev |= 0x80 >> b;
      }
    pulseLut[v] = pulse;
    reversed[v] = rev;
  }
  // 2 x 64.8 KB: PSRAM, internal RAM is needed for Wi-Fi, BLE and TLS.
  buffer = (uint8_t *)heap_caps_malloc(ROW_BYTES * PANEL_H, MALLOC_CAP_SPIRAM);
  shown = (uint8_t *)heap_caps_malloc(ROW_BYTES * PANEL_H, MALLOC_CAP_SPIRAM);
  epd_init();
  clearBuffer(true);
}

void clearBuffer(bool white) { memset(buffer, white ? 0xFF : 0x00, ROW_BYTES * PANEL_H); }

void setPanelPixel(int x, int y, bool black) {
  if (x < 0 || x >= PANEL_W || y < 0 || y >= PANEL_H) return;
  uint8_t &b = buffer[y * ROW_BYTES + x / 8];
  uint8_t mask = 0x80 >> (x % 8);
  if (black) b &= ~mask; else b |= mask;
}

// A layout pixel covers the panel pixels from toPanel(x) up to toPanel(x + 1): one or two.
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
  epd_poweron();
  epd_clear();  // LilyGo's dark/white cycles over the whole panel: clears ghosting
  epd_poweroff();
  memset(shown, 0xFF, ROW_BYTES * PANEL_H);
  int y0, y1;
  changedRows(y0, y1);
  drive(y0, y1, Drive::Diff, PASSES_STRONG);
  memcpy(shown, buffer, ROW_BYTES * PANEL_H);
  known = true;
  settleTop = PANEL_H;
  settleBottom = 0;
}

// strong: full black at once (menus). Otherwise the fast pass for typing; settle() later
// drives those rows to full contrast. Neither flashes the panel.
void partialRefresh(bool strong) {
  if (!known) {
    fullRefresh();
    return;
  }
  int y0, y1;
  changedRows(y0, y1);
  if (y0 >= y1) return;
  drive(y0, y1, Drive::Diff, strong ? PASSES_STRONG : PASSES_FAST);
  // A whole new screen (menu, welcome): drive the full image over the changed rows once
  // more, so what the diff pulses left of the old text is pushed to white.
  if (strong) drive(y0, y1, Drive::Full, PASSES_STRONG - PASSES_FAST);
  memcpy(shown + y0 * ROW_BYTES, buffer + y0 * ROW_BYTES, (y1 - y0) * ROW_BYTES);
  if (!strong) {
    settleTop = min(settleTop, y0);
    settleBottom = max(settleBottom, y1);
  }
}

// Drives the rows typed since the last settle with the full image: black pixels darker,
// white ones whiter. No flash, only those rows.
void settle() {
  if (!known || settleTop >= settleBottom) return;
  drive(settleTop, settleBottom, Drive::Full, PASSES_STRONG - PASSES_FAST);
  settleTop = PANEL_H;
  settleBottom = 0;
}

void dump() {
  Serial.printf("FB %d %d\n", PANEL_W, PANEL_H);
  for (int y = 0; y < PANEL_H; y++) {
    for (int i = 0; i < ROW_BYTES; i++) Serial.printf("%02X", buffer[y * ROW_BYTES + i]);
    Serial.println();
  }
  Serial.println("FBEND");
}

void sleep() {
  epd_poweroff_all();
  known = false;
}

}  // namespace epd
#endif  // BOARD_LILYGO_T5_47_S3
