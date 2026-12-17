// Which board this firmware is built for. The default is the Elecrow CrowPanel ESP32 5.79";
// the PlatformIO environments reterminal_e1001 and lilygo_t5_47 define BOARD_RETERMINAL_E1001
// and BOARD_LILYGO_T5_47_S3.
// Everything that differs between the boards lives in epd*.cpp, buttons.cpp and here.
#pragma once

namespace board {

#if defined(BOARD_RETERMINAL_E1001)
// Seeed reTerminal E1001: 7.5" mono e-paper (UC8179), 3 buttons, LED active low.
constexpr const char *NAME = "reTerminal E1001";
// Asks Hermes for this board's release (server/firmware/zen-writer/<ID>/).
constexpr const char *ID = "reterminal-e1001";
constexpr int DISPLAY_WIDTH = 800;
constexpr int DISPLAY_HEIGHT = 480;
constexpr int SCALE_NUM = 1, SCALE_DEN = 1;
constexpr int PIN_LED = 6;
constexpr bool LED_ACTIVE_LOW = true;
#elif defined(BOARD_LILYGO_T5_47_S3)
// LilyGo T5 4.7" E-Paper S3: ED047TC1, 960x540, driven in parallel by the ESP32 itself.
// One user button (GPIO21), no LED.
constexpr const char *NAME = "LilyGo T5 4.7";
constexpr const char *ID = "lilygo-t5-47";
constexpr int DISPLAY_WIDTH = 960;
constexpr int DISPLAY_HEIGHT = 540;
// 234 ppi, about twice the reTerminal's: the layout works in 640x360 and is scaled by 3/2
// onto the panel, while text is drawn with glyphs at panel resolution (fonts_panel.h).
// (2x, 480x270, was too big: lines built for 640+ pixels ran off the sides.)
constexpr int SCALE_NUM = 3, SCALE_DEN = 2;
constexpr int PIN_LED = -1;
constexpr bool LED_ACTIVE_LOW = false;
#else
// Elecrow CrowPanel ESP32 5.79": two SSD1683 side by side, 5 buttons, LED active high.
constexpr const char *NAME = "CrowPanel 5.79";
constexpr const char *ID = "crowpanel579";
constexpr int DISPLAY_WIDTH = 792;
constexpr int DISPLAY_HEIGHT = 272;
constexpr int SCALE_NUM = 1, SCALE_DEN = 1;
constexpr int PIN_LED = 41;
constexpr bool LED_ACTIVE_LOW = false;
#endif

// Partial refreshes between two full ones while typing (main.cpp). The controller panels
// leave faint ghosts after a few dozen; the LilyGo driver drives every changed pixel both
// ways and settles them, and its full refresh takes ~2 s, which a writer pausing for a
// breath would otherwise wait out every 40 keystrokes. The idle clean-up stays for all.
#if defined(BOARD_LILYGO_T5_47_S3)
constexpr int PARTIALS_BEFORE_FULL = 400;
#else
constexpr int PARTIALS_BEFORE_FULL = 40;
#endif

// Boards with few buttons get a visible "Zurück" entry in every menu list.
#if defined(BOARD_RETERMINAL_E1001) || defined(BOARD_LILYGO_T5_47_S3)
constexpr bool FEW_BUTTONS = true;
#else
constexpr bool FEW_BUTTONS = false;
#endif

}  // namespace board
