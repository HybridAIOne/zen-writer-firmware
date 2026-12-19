// Driver for the Elecrow CrowPanel ESP32 5.79" e-paper (792x272, 2x SSD1683 master/slave).
// Command sequences and pixel mapping follow Elecrow's factory source.
#include "epd.h"
#if !defined(BOARD_RETERMINAL_E1001) && !defined(BOARD_RETERMINAL_STICKY) && !defined(BOARD_LILYGO_T5_47_S3)
#include <SPI.h>

namespace epd {

// Pins (from Elecrow spi.h / main.ino)
constexpr int PIN_SCK = 12, PIN_MOSI = 11, PIN_RST = 47, PIN_DC = 46, PIN_CS = 45, PIN_BUSY = 48;
constexpr int PIN_EPD_POWER = 7;

// The two controllers each address 400 columns, but only 396 are wired, so the
// buffer is 800 wide with an 8-column gap at the seam.
constexpr int BUF_W = 800;
constexpr int BUF_BYTES_PER_ROW = BUF_W / 8;
constexpr int HALF_BYTES = 50;  // byte columns per controller
static uint8_t buffer[BUF_BYTES_PER_ROW * HEIGHT];

static SPIClass spi(FSPI);
static const SPISettings spiSettings(10000000, MSBFIRST, SPI_MODE0);
static bool initialized = false;

static void cmd(uint8_t c) {
  digitalWrite(PIN_DC, LOW);
  digitalWrite(PIN_CS, LOW);
  spi.transfer(c);
  digitalWrite(PIN_CS, HIGH);
  digitalWrite(PIN_DC, HIGH);
}

static void data(uint8_t d) {
  digitalWrite(PIN_CS, LOW);
  spi.transfer(d);
  digitalWrite(PIN_CS, HIGH);
}

static void dataBlock(const uint8_t *d, size_t n) {
  digitalWrite(PIN_CS, LOW);
  spi.writeBytes(d, n);
  digitalWrite(PIN_CS, HIGH);
}

static void waitBusy() {
  uint32_t start = millis();
  while (digitalRead(PIN_BUSY) == HIGH) {
    if (millis() - start > 10000) {
      Serial.println("epd: busy timeout");
      return;
    }
    delay(1);
  }
}

static void hwReset() {
  delay(10);
  digitalWrite(PIN_RST, LOW);
  delay(10);
  digitalWrite(PIN_RST, HIGH);
  delay(10);
  waitBusy();
}

// Same sequence as Elecrow's EPD_FastMode1Init
static void initController() {
  hwReset();
  cmd(0x12);  // SWRESET
  waitBusy();
  cmd(0x18); data(0x80);             // internal temperature sensor
  cmd(0x22); data(0xB1); cmd(0x20);  // load temperature
  waitBusy();
  cmd(0x1A); data(0x64); data(0x00); // force temperature for fast LUT
  cmd(0x22); data(0x91); cmd(0x20);
  waitBusy();
  cmd(0x3C); data(0x03);             // border
  waitBusy();
  initialized = true;
}

// Master: X increments 0..49, Y decrements 271..0
static void setMasterWindow() {
  cmd(0x11); data(0x05);
  cmd(0x44); data(0x00); data(0x31);
  cmd(0x45); data(0x0F); data(0x01); data(0x00); data(0x00);
  cmd(0x4E); data(0x00);
  cmd(0x4F); data(0x0F); data(0x01);
}

// Slave: X decrements 49..0, Y decrements 271..0
static void setSlaveWindow() {
  cmd(0x91); data(0x04);
  cmd(0xC4); data(0x31); data(0x00);
  cmd(0xC5); data(0x0F); data(0x01); data(0x00); data(0x00);
  cmd(0xCE); data(0x31);
  cmd(0xCF); data(0x0F); data(0x01);
}

// Elecrow streams the buffer column-major: each byte column top to bottom.
static void writeHalf(uint8_t ramCmd, int firstCol) {
  static uint8_t column[HEIGHT];
  cmd(ramCmd);
  for (int col = firstCol; col < firstCol + HALF_BYTES; col++) {
    for (int row = 0; row < HEIGHT; row++) column[row] = buffer[row * BUF_BYTES_PER_ROW + col];
    dataBlock(column, HEIGHT);
  }
}

static void fillRam(uint8_t ramCmd, uint8_t value) {
  static uint8_t column[HEIGHT];
  memset(column, value, sizeof(column));
  cmd(ramCmd);
  for (int col = 0; col < HALF_BYTES; col++) dataBlock(column, HEIGHT);
}

// Writes the buffer into the "new" (0x24/0xA4) or "previous" (0x26/0xA6) RAM of both controllers.
static void writeBuffer(bool previous) {
  setMasterWindow();
  writeHalf(previous ? 0x26 : 0x24, 0);
  setSlaveWindow();
  writeHalf(previous ? 0xA6 : 0xA4, HALF_BYTES);
}

void begin() {
  pinMode(PIN_EPD_POWER, OUTPUT);
  digitalWrite(PIN_EPD_POWER, HIGH);
  pinMode(PIN_RST, OUTPUT);
  pinMode(PIN_DC, OUTPUT);
  pinMode(PIN_CS, OUTPUT);
  pinMode(PIN_BUSY, INPUT);
  digitalWrite(PIN_CS, HIGH);
  digitalWrite(PIN_DC, HIGH);
  spi.begin(PIN_SCK, -1, PIN_MOSI, -1);
  spi.beginTransaction(spiSettings);  // the bus is ours alone, keep it open
  delay(20);
  clearBuffer(true);
}

// Raw buffer, 800 wide (the 8-column gap at the seam included); a set bit is white.
void dump() {
  Serial.printf("FB %d %d\n", BUF_W, HEIGHT);
  for (int y = 0; y < HEIGHT; y++) {
    for (int i = 0; i < BUF_BYTES_PER_ROW; i++) Serial.printf("%02X", buffer[y * BUF_BYTES_PER_ROW + i]);
    Serial.println();
  }
  Serial.println("FBEND");
}

void clearBuffer(bool white) { memset(buffer, white ? 0xFF : 0x00, sizeof(buffer)); }

// Mirrors Elecrow's Paint_SetPixel with their default rotation of 180.
void setPixel(int x, int y, bool black) {
  if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;
  if (x >= 396) x += 8;  // skip the seam gap
  int bx = BUF_W - x - 1;
  int by = HEIGHT - y - 1;
  uint8_t &b = buffer[by * BUF_BYTES_PER_ROW + bx / 8];
  uint8_t mask = 0x80 >> (bx % 8);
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
  initController();
  // Clear the "previous" RAM like Elecrow's EPD_Display_Clear, then load the image.
  setMasterWindow();
  fillRam(0x26, 0x00);
  setSlaveWindow();
  fillRam(0xA6, 0x00);
  writeBuffer(false);
  cmd(0x22); data(0xF7); cmd(0x20);
  waitBusy();
  // Partial updates diff against the "previous" RAM, so it must hold what is on screen now.
  writeBuffer(true);
}

void partialRefresh(bool strong) {
  if (!initialized) {
    fullRefresh();
    return;
  }
  writeBuffer(false);
  // From GxEPD2's driver for this panel: border held at VCOM and the two controllers run as
  // a cascade. In a side-by-side test this pulsed the least of the variants tried.
  cmd(0x3C); data(0x80);
  cmd(0x21); data(0x00); data(0x10);
  if (strong) {
    cmd(0x22); data(0xFC); cmd(0x20);  // loads the real temperature: the long waveform
  } else {
    // Elecrow's EPD_PartUpdate, with the forced 100 °C temperature from init: a short,
    // calm waveform. New ink comes out somewhat grey; settle() fixes that afterwards.
    cmd(0x1A); data(0x64); data(0x00);
    cmd(0x22); data(0xDC); cmd(0x20);
  }
  waitBusy();
  writeBuffer(true);
}

void settle() {
  if (!initialized) return;
  // 0xFC also loads the real temperature, giving the long waveform: full contrast, but the
  // whole panel visibly pumps, so it is only used in typing pauses.
  for (int i = 0; i < 2; i++) {
    cmd(0x22); data(0xFC); cmd(0x20);
    waitBusy();
  }
}

void sleep() {
  cmd(0x10); data(0x01);
  delay(5);
  initialized = false;
}

}  // namespace epd
#endif  // CrowPanel
