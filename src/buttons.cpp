#include "buttons.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "board.h"

namespace buttons {

struct Button {
  int pin;
  uint8_t usage;
  // Key sent when the button is held for LONG_PRESS_MS instead (0 = none). Such a button
  // acts on release when pressed briefly, so a long press never also sends the short key.
  uint8_t longUsage;
  bool down;
  uint32_t changedAt;
  bool longSent;
};

#if defined(BOARD_RETERMINAL_E1001)
// Three buttons on the top edge, measured on the device: GPIO5 left, GPIO4 middle,
// GPIO3 right. The left two sit together; the right one stands apart and is green.
// So the pair moves (up/down) and the green one acts: Enter, held = menu / back.
constexpr int PIN_LEFT = 5, PIN_MIDDLE = 4, PIN_GREEN = 3;
static Button BUTTONS[] = {
    {PIN_LEFT, keyboard::KEY_UP, 0, false, 0, false},
    {PIN_MIDDLE, keyboard::KEY_DOWN, 0, false, 0, false},
    {PIN_GREEN, keyboard::KEY_ENTER, keyboard::KEY_ESC, false, 0, false},
};
constexpr int PIN_MENU_HOLD = PIN_LEFT, PIN_OK = PIN_GREEN, PIN_EXIT = PIN_MIDDLE;
#elif defined(BOARD_RETERMINAL_STICKY)
// Three buttons: up (GPIO5), down (GPIO6) and the power/AI button (GPIO4), all active low.
// Like the E1001: up/down move, the power button acts: Enter, held = menu / back.
constexpr int PIN_UP = 5, PIN_DOWN = 6, PIN_POWER_KEY = 4;
static Button BUTTONS[] = {
    {PIN_UP, keyboard::KEY_UP, 0, false, 0, false},
    {PIN_DOWN, keyboard::KEY_DOWN, 0, false, 0, false},
    {PIN_POWER_KEY, keyboard::KEY_ENTER, keyboard::KEY_ESC, false, 0, false},
};
constexpr int PIN_MENU_HOLD = PIN_UP, PIN_OK = PIN_POWER_KEY, PIN_EXIT = PIN_DOWN;
#elif defined(BOARD_LILYGO_T5_47_S3)
// One user button (GPIO21; the BOOT button's GPIO0 is a display control line here).
// Short = next entry, held = choose. In the editor the long press opens the menu instead
// (forEditor), and every list ends with "Zurück" (menu.cpp).
constexpr int PIN_USER = 21;
static Button BUTTONS[] = {
    {PIN_USER, keyboard::KEY_DOWN, keyboard::KEY_ENTER, false, 0, false},
};
constexpr int PIN_MENU_HOLD = PIN_USER, PIN_OK = PIN_USER, PIN_EXIT = -1;
#else
// From Elecrow's factory source (HOME_KEY, EXIT_KEY, PRV_KEY, NEXT_KEY, OK_KEY).
static Button BUTTONS[] = {
    {2, keyboard::KEY_ESC, 0, false, 0, false},    // MENU
    {1, keyboard::KEY_ESC, 0, false, 0, false},    // EXIT
    {6, keyboard::KEY_UP, 0, false, 0, false},     // dial up
    {4, keyboard::KEY_DOWN, 0, false, 0, false},   // dial down
    {5, keyboard::KEY_ENTER, 0, false, 0, false},  // dial press
};
constexpr int PIN_MENU_HOLD = 2, PIN_OK = 5, PIN_EXIT = 1;
#endif
constexpr uint32_t DEBOUNCE_MS = 30;
constexpr uint32_t LONG_PRESS_MS = 700;
constexpr uint32_t POLL_MS = 10;

// The main loop stands still while the display refreshes (about a second on the
// reTerminal), and presses in that time used to be lost: three quick presses arrived
// as one. A small task on the other core polls the buttons and queues what it sees.
static QueueHandle_t events = nullptr;

// The buttons pull their pin to ground.
static bool pressed(int pin) { return pin >= 0 && digitalRead(pin) == LOW; }
static bool poll(keyboard::KeyEvent &ev);

void begin() {
  for (Button &b : BUTTONS) {
    pinMode(b.pin, INPUT_PULLUP);
  }
  delay(5);
  Serial.print("buttons: idle levels");
  for (Button &b : BUTTONS) {
    // A button already down at start is the press that woke the device from deep
    // sleep: swallow it, its release and its long press (Esc on the green button).
    b.down = pressed(b.pin);
    b.changedAt = millis();
    b.longSent = b.down;
    Serial.printf(" %d=%d", b.pin, digitalRead(b.pin));
  }
  Serial.println();
  events = xQueueCreate(16, sizeof(keyboard::KeyEvent));
  xTaskCreatePinnedToCore(
      [](void *) {
        keyboard::KeyEvent ev;
        for (;;) {
          while (poll(ev)) xQueueSend(events, &ev, 0);  // a full queue drops, never blocks
          vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        }
      },
      "buttons", 3072, nullptr, 1, nullptr, 0);
}

bool nextEvent(keyboard::KeyEvent &ev) { return events && xQueueReceive(events, &ev, 0) == pdTRUE; }

void flush() {
  if (events) xQueueReset(events);
}

static bool poll(keyboard::KeyEvent &ev) {
  uint32_t now = millis();
  for (Button &b : BUTTONS) {
    bool down = pressed(b.pin);
    if (b.longUsage && b.down && down && !b.longSent && now - b.changedAt >= LONG_PRESS_MS) {
      b.longSent = true;
      ev = {b.longUsage, 0, 0};
      return true;
    }
    if (down == b.down || now - b.changedAt < DEBOUNCE_MS) continue;
    b.down = down;
    b.changedAt = now;
    if (b.longUsage) {
      if (down) {
        b.longSent = false;
        continue;  // decided on release or when the hold time is reached
      }
      if (b.longSent) continue;
      ev = {b.usage, 0, 0};
      return true;
    }
    if (!down) continue;  // act on press, not release
    ev = {b.usage, 0, 0};
    return true;
  }
  return false;
}

bool menuHeld() { return pressed(PIN_MENU_HOLD); }
bool okPressed() { return pressed(PIN_OK); }
bool exitPressed() { return pressed(PIN_EXIT); }

void forEditor(keyboard::KeyEvent &ev) {
#if defined(BOARD_LILYGO_T5_47_S3)
  // A held button would type a new line; with no other button it has to open the menu.
  if (ev.usage == keyboard::KEY_ENTER) ev.usage = keyboard::KEY_ESC;
#else
  (void)ev;
#endif
}

}  // namespace buttons
