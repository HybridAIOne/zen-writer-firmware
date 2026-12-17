# Third-party notices

The ZEN-Writer firmware's own code is MIT-licensed (see `LICENSE`). It builds on the
following components, each under its own license.

## Libraries (fetched by PlatformIO, not in this repository)

| Component | Used by | License |
|---|---|---|
| [Arduino core for ESP32](https://github.com/espressif/arduino-esp32) / ESP-IDF | all boards | LGPL-2.1 (core), Apache-2.0 (ESP-IDF) |
| [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) | all boards | Apache-2.0 |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | all boards | MIT |
| [GxEPD2](https://github.com/ZinggJM/GxEPD2) | Seeed reTerminal E1001 | GPL-3.0 |
| [LilyGo-EPD47](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47) | LilyGo T5 4.7" S3 | GPL-3.0 |

**What this means for the firmware binaries:** the CrowPanel firmware contains no GPL code.
The firmware for the **reTerminal E1001** links GxEPD2 and the firmware for the **LilyGo T5
4.7"** links LilyGo-EPD47; as combined works, those two binaries are distributed under
GPL-3.0. Their complete source is this repository at the tag of the release plus the
library versions pinned in `platformio.ini`. The MIT license of the files in this
repository is unaffected and compatible with that.

## Files in this repository under another license

- `src/epd_t5s3_rmt.c` — a rewrite of `rmt_pulse.c` from LilyGo-EPD47 (same interface and
  RMT configuration, symbols kept in a ring buffer). Licensed under **GPL-3.0-or-later**.
  It is only compiled for the LilyGo T5 4.7".
- `tools/fonts/Cutive-Regular.ttf` — Cutive by Vernon Adams, © 2012 The Cutive Project
  Authors, **SIL Open Font License 1.1** (`tools/fonts/OFL.txt`), Reserved Font Name
  "Cutive". `include/fonts.h` and `include/fonts_panel.h` are bitmap renderings of it made
  by `tools/make_fonts.py` and fall under the same license.
- `include/root_ca.h` — the public ISRG Root X1 and X2 certificates (Let's Encrypt).

## Names and logo

"Hermes 3000", "ZEN-Writer" and the logo in `tools/hermes_3000_logo.jpg` belong to
HybridAI GmbH. The MIT license covers the code, not these marks: a fork may use the code,
but should not present itself as the official ZEN-Writer.
