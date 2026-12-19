#include "peripherals.h"
#include <Arduino.h>
#include <sys/time.h>
#include "board.h"
#include "net.h"

#if defined(BOARD_RETERMINAL_E1001) || defined(BOARD_RETERMINAL_STICKY) || defined(BOARD_LILYGO_T5_47_S3)
#include <Wire.h>
#if defined(BOARD_LILYGO_T5_47_S3)
#include "epd_driver.h"
#endif

namespace peripherals {

#if defined(BOARD_RETERMINAL_E1001)
// Seeed wiki (reterminal_e10xx_with_arduino_peripherals): I2C on 19/20, SHT40 at 0x44,
// PCF8563 RTC at 0x51; battery on GPIO1 behind a 1:2 divider, measured while GPIO21 is high.
constexpr int PIN_SDA = 19, PIN_SCL = 20;
constexpr int PIN_BATTERY_ADC = 1, PIN_BATTERY_ENABLE = 21;
static void batteryOn() { digitalWrite(PIN_BATTERY_ENABLE, HIGH); }
static void batteryOff() { digitalWrite(PIN_BATTERY_ENABLE, LOW); }
#elif defined(BOARD_RETERMINAL_STICKY)
// Seeed factory firmware (reterminal_e1005): sensor bus on SDA 1 / SCL 0 with the SHT40, the
// PCF8563 RTC and a BQ27220 fuel gauge at 0x55, which reports the charge itself.
constexpr int PIN_SDA = 1, PIN_SCL = 0;
constexpr int PIN_BATTERY_ADC = -1, PIN_BATTERY_ENABLE = -1;
constexpr uint8_t ADDR_GAUGE = 0x55;
#else
// LilyGo-EPD47 utilities.h (esp32s3): I2C on 18/17 (touch connector; an RTC if fitted),
// battery on GPIO14 behind a 1:2 divider that is only powered while the display is on.
constexpr int PIN_SDA = 18, PIN_SCL = 17;
constexpr int PIN_BATTERY_ADC = 14, PIN_BATTERY_ENABLE = -1;
static void batteryOn() { epd_poweron(); }
static void batteryOff() { epd_poweroff(); }
#endif
constexpr uint8_t ADDR_SHT40 = 0x44, ADDR_RTC = 0x51;
constexpr const char *TZ_BERLIN = "CET-1CEST,M3.5.0,M10.5.0/3";
constexpr uint32_t BATTERY_EVERY_MS = 60 * 1000;

static bool hasRtc = false, hasSht = false;
static bool clockSet = false;   // system time valid (from RTC or NTP)
static bool ntpStarted = false, rtcWritten = false;
static int battery = -1;
static uint32_t batteryReadAt = 0;

static bool present(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t bin2bcd(int v) { return ((v / 10) << 4) | (v % 10); }

// PCF8563: registers 0x02..0x08 hold seconds..years in BCD; bit 7 of the seconds (VL)
// says the clock lost power and its time is not to be trusted. It keeps UTC.
static bool readRtc(time_t &out) {
  Wire.beginTransmission(ADDR_RTC);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ADDR_RTC, (uint8_t)7) != 7) return false;
  uint8_t r[7];
  for (uint8_t &b : r) b = Wire.read();
  if (r[0] & 0x80) return false;  // VL: never set, or the backup ran dry
  struct tm t = {};
  t.tm_sec = bcd2bin(r[0] & 0x7F);
  t.tm_min = bcd2bin(r[1] & 0x7F);
  t.tm_hour = bcd2bin(r[2] & 0x3F);
  t.tm_mday = bcd2bin(r[3] & 0x3F);
  t.tm_mon = bcd2bin(r[5] & 0x1F) - 1;
  t.tm_year = bcd2bin(r[6]) + 100;  // 20xx
  if (t.tm_year < 125) return false;  // before 2025: not a time anybody set
  setenv("TZ", "UTC0", 1);
  tzset();
  out = mktime(&t);
  setenv("TZ", TZ_BERLIN, 1);
  tzset();
  return true;
}

static void writeRtc(time_t now) {
  struct tm t;
  gmtime_r(&now, &t);
  Wire.beginTransmission(ADDR_RTC);
  Wire.write(0x02);
  Wire.write(bin2bcd(t.tm_sec));  // clears VL
  Wire.write(bin2bcd(t.tm_min));
  Wire.write(bin2bcd(t.tm_hour));
  Wire.write(bin2bcd(t.tm_mday));
  Wire.write(t.tm_wday);
  Wire.write(bin2bcd(t.tm_mon + 1));
  Wire.write(bin2bcd(t.tm_year % 100));
  Wire.endTransmission();
}

// Li-ion open-circuit voltage to charge, roughly; under load and while charging it reads
// a little off, which a 5 % step hides.
[[maybe_unused]] static int percentFromMillivolts(int mv) {
  static const int curve[][2] = {{3300, 0},  {3600, 10}, {3700, 25}, {3750, 40},
                                 {3800, 55}, {3900, 70}, {4000, 85}, {4150, 100}};
  if (mv <= curve[0][0]) return 0;
  for (size_t i = 1; i < sizeof(curve) / sizeof(curve[0]); i++) {
    if (mv <= curve[i][0]) {
      int p = curve[i - 1][1] + (mv - curve[i - 1][0]) * (curve[i][1] - curve[i - 1][1]) /
                                    (curve[i][0] - curve[i - 1][0]);
      return p;
    }
  }
  return 100;
}

#if defined(BOARD_RETERMINAL_STICKY)
// BQ27220 standard commands: Voltage 0x08 (mV), StateOfCharge 0x2C (%), little endian.
static bool gaugeRead(uint8_t reg, uint16_t &out) {
  Wire.beginTransmission(ADDR_GAUGE);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ADDR_GAUGE, (uint8_t)2) != 2) return false;
  out = Wire.read();
  out |= Wire.read() << 8;
  return true;
}

static void readBattery() {
  uint16_t mv = 0, soc = 0;
  batteryReadAt = millis();
  if (!gaugeRead(0x2C, soc) || soc > 100) return;
  gaugeRead(0x08, mv);
  int p = (soc + 2) / 5 * 5;
  if (battery < 0 || abs(p - battery) >= 5) battery = p;
  Serial.printf("battery: %u mV, %u %% (gauge), shown %d %%\n", mv, soc, battery);
}
#else
static void readBattery() {
  batteryOn();
  delay(5);
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BATTERY_ADC);
  batteryOff();
  int mv = sum / 8 * 2;  // 1:2 divider
  int p = (percentFromMillivolts(mv) + 2) / 5 * 5;
  // Hysteresis: only a move of a whole step and a bit, so the status line doesn't flicker.
  if (battery < 0 || abs(p - battery) >= 5) battery = p;
  batteryReadAt = millis();
  Serial.printf("battery: %d mV, %d %%\n", mv, battery);
}
#endif

void begin() {
  Wire.begin(PIN_SDA, PIN_SCL);
  Serial.print("i2c:");
  for (uint8_t a = 0x08; a < 0x78; a++)
    if (present(a)) Serial.printf(" 0x%02X", a);
  Serial.println();
  hasRtc = present(ADDR_RTC);
  hasSht = present(ADDR_SHT40);

  setenv("TZ", TZ_BERLIN, 1);
  tzset();
  time_t now;
  if (hasRtc && readRtc(now)) {
    struct timeval tv = {now, 0};
    settimeofday(&tv, nullptr);
    clockSet = true;
  }
  Serial.printf("peripherals: rtc %s, sht40 %s, clock %s\n", hasRtc ? "yes" : "no",
                hasSht ? "yes" : "no", clockSet ? "set" : "unset");

  if (PIN_BATTERY_ENABLE >= 0) pinMode(PIN_BATTERY_ENABLE, OUTPUT);
  analogReadResolution(12);
  readBattery();
}

void update() {
  if (millis() - batteryReadAt > BATTERY_EVERY_MS) readBattery();
  if (!ntpStarted && net::online()) {
    configTzTime(TZ_BERLIN, "pool.ntp.org", "time.cloudflare.com");
    ntpStarted = true;
  }
  // Once NTP has answered, keep the time in the RTC so it survives without Wi-Fi.
  if (ntpStarted && !rtcWritten && time(nullptr) > 1735689600) {  // after 2025-01-01
    clockSet = true;
    if (hasRtc) writeRtc(time(nullptr));
    rtcWritten = true;
    Serial.println("peripherals: clock set from NTP");
  }
}

int batteryPercent() { return battery; }

bool localTime(struct tm &out) {
  if (!clockSet) return false;
  time_t now = time(nullptr);
  localtime_r(&now, &out);
  return true;
}

// SHT40, high precision: command 0xFD, 10 ms, then T and RH (each 2 bytes + CRC).
bool climate(float &celsius, float &humidity) {
  if (!hasSht) return false;
  Wire.beginTransmission(ADDR_SHT40);
  Wire.write(0xFD);
  if (Wire.endTransmission() != 0) return false;
  delay(10);
  if (Wire.requestFrom(ADDR_SHT40, (uint8_t)6) != 6) return false;
  uint8_t r[6];
  for (uint8_t &b : r) b = Wire.read();
  celsius = -45 + 175.0f * ((r[0] << 8) | r[1]) / 65535.0f;
  humidity = constrain(-6 + 125.0f * ((r[3] << 8) | r[4]) / 65535.0f, 0.0f, 100.0f);
  return true;
}

}  // namespace peripherals

#else  // CrowPanel: none of it

namespace peripherals {
void begin() {}
void update() {}
int batteryPercent() { return -1; }
bool localTime(struct tm &) { return false; }
bool climate(float &, float &) { return false; }
}  // namespace peripherals

#endif
