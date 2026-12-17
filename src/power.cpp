#include "power.h"
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include "board.h"

namespace power {

#if defined(BOARD_RETERMINAL_E1001)
// The three buttons on top (buttons.cpp), active low; all are RTC GPIOs.
static const int WAKE_PINS[] = {3, 4, 5};
bool autoSleep() { return true; }
#elif defined(BOARD_LILYGO_T5_47_S3)
// The user button (buttons.cpp), active low, RTC GPIO.
static const int WAKE_PINS[] = {21};
bool autoSleep() { return true; }
#else
static const int WAKE_PINS[] = {-1};
bool autoSleep() { return false; }
#endif

bool wokeFromSleep() { return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1; }

void deepSleep() {
  // A button still held would wake the chip at once.
  uint32_t start = millis();
  for (bool held = true; held && millis() - start < 5000; delay(20)) {
    held = false;
    for (int p : WAKE_PINS)
      if (p >= 0 && digitalRead(p) == LOW) held = true;
  }
  uint64_t mask = 0;
  for (int p : WAKE_PINS) {
    if (p < 0) continue;
    mask |= 1ULL << p;
    rtc_gpio_pullup_en((gpio_num_t)p);  // the buttons have no external pull-up
    rtc_gpio_pulldown_dis((gpio_num_t)p);
  }
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);  // keeps the pull-ups
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  if (board::PIN_LED >= 0) digitalWrite(board::PIN_LED, board::LED_ACTIVE_LOW ? HIGH : LOW);
  Serial.println("power: deep sleep");
  Serial.flush();
  esp_deep_sleep_start();
}

}  // namespace power
