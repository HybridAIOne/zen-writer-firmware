# ZEN-Writer

![The ZEN-Writer: a Seeed reTerminal E1001 on a wooden stand showing the start screen, in front of it a Cherry MX-LP 2.1 keyboard with white, light blue and red keys](images/zen-writer.jpg)

A distraction-free typewriter on e-paper: a Bluetooth keyboard, an e-paper display and nothing
else. No browser, no apps, no notifications. Switch it on and you are back in your last text.

The ZEN-Writer is made by [Hermes 3000](https://hermes3000.ai). This repository is its
firmware. It runs on ready-made ESP32-S3 e-paper boards, so you can build one yourself without
soldering:

- **Build guide and parts:** <https://hermes3000.ai/zen-writer/build>
- **Manual:** <https://hermes3000.ai/zen-writer/guide>
- **One-click install in the browser (Chrome/Edge, USB):** <https://hermes3000.ai/zen-writer/install>

Writing works fully offline and needs no account. With Wi-Fi and a free account the texts are
also backed up to your online library, where you can read and download them.

The device speaks German or English: a new device asks on its first start, and the menu entry
"Language and keyboard" switches later. The keyboard layout follows the language (German QWERTZ or
US QWERTY) and can be set separately. Contributions for other languages and layouts are welcome.

## About Hermes 3000

[Hermes 3000](https://hermes3000.ai) is a writing platform for books: novels, non-fiction, memoirs
and seminars, in seven languages. It covers the way from the first idea to the printed book: a
structure with chapters, characters and places, an editor with optional AI help for writing and
revising, analyses of style and tension, typesetting for print and the steps
to publishing on Books on Demand or Amazon KDP. A provenance record shows which parts of a book
were typed by you and which came from the AI.

The ZEN-Writer is the quiet end of it: a device for the hours when you only want to write. Paired
with your Hermes account, it

- backs up everything you write on it to your online library,
- lets you continue a chapter of any of your Hermes books: the end of the chapter appears at the top
  of the page, and what you type is added as a new section,
- counts as typed text in the provenance record, since it has no clipboard,
- and a ZEN-Writer book can become a full Hermes book at any time, with the editor and AI.

You do not need Hermes to write on the ZEN-Writer, but the two are made for each other.

## Supported boards

| Board | Display | Controls | Power |
|---|---|---|---|
| Elecrow CrowPanel ESP32 5.79″ E-Paper | 792 × 272 px, two SSD1683 | 5 buttons incl. dial | USB-C, optional LiPo |
| Seeed reTerminal E1001 | 7.5″, 800 × 480 px, UC8179 | 3 buttons | built-in 2,000 mAh battery |
| Seeed reTerminal Sticky | 3.97″, 800 × 480 px (235 ppi), SSD1677 | 3 buttons | built-in 750 mAh battery with fuel gauge |
| LilyGo T5 4.7″ E-Paper S3 | 4.7″, 960 × 540 px (234 ppi), ED047TC1 | 1 button | USB-C, optional LiPo |

All four use an ESP32-S3 with PSRAM, and every release covers all four. Pick the right board
when you install: an image for another board installs without complaint and leaves the display
blank.

## Keyboard

The ESP32-S3 only speaks **Bluetooth Low Energy (BLE)**, not classic Bluetooth. Many keyboards
labelled "Bluetooth 5.0" are classic Bluetooth and do not work, nor do keyboards with a 2.4 GHz
USB receiver. The data sheet has to say "Bluetooth Low Energy".

**Tested:**

| Keyboard | Pairing | Report format |
|---|---|---|
| Logitech Signature K650 | hold the channel key, type the code | 7 bytes (no reserved byte) |
| Logitech Pebble Keys 2 (K380s) | hold channel key 1–3 for three seconds, type the code | 8 bytes |
| Cherry MX-LP 2.1 Compact Wireless | Fn + Bluetooth channel key for three seconds, no code | N-key rollover bitmap, 20 bytes (0.3.4+) |

**Pairing:** put the keyboard into pairing mode. The ZEN-Writer keeps scanning and connects to the
first keyboard it finds. If the keyboard asks for a code, type the number shown on the display and
press Enter. Afterwards it reconnects on its own. Each channel of a multi-channel keyboard has its
own BLE address; a channel paired with another device is found but does not connect. Reports the
firmware does not understand appear as `ble: ignored report len=…` in the serial log, which is the
starting point for supporting another keyboard.

## Using it

- Arrow keys, Home/End, Page Up/Down, Delete, Backspace; held keys repeat.
- **Layouts:** German QWERTZ with umlauts, ß, € and @ via AltGr (PC) or Option (Mac); US QWERTY
  with AltGr as on "US International" (AltGr+Q ä, +Y ü, +P ö, +S ß, +5 €, +E é, …) and on a Mac
  Option+S ß, Option+Shift+2 €.
- **Ctrl/Cmd + S** saves at once; otherwise the text is saved 3 s after the last keystroke
  (internal flash, up to about 300,000 characters per text).
- **Esc** (or the menu button) opens the menu: continue writing, new text, the texts of the current
  book, books, rename, online library, Wi-Fi, refresh the screen, language and keyboard, software
  updates, demo mode.
- On boards with few buttons (both reTerminals, LilyGo) every menu list ends with a "back" entry. On the
  LilyGo a short press moves to the next entry and a long press chooses it (in the editor it opens
  the menu).
- **Factory reset:** hold the menu button while switching on, then confirm on the device. This clears
  the keyboard pairing, Wi-Fi and the online connection; the texts stay.

**Power saving** (reTerminal E1001, reTerminal Sticky, LilyGo T5): after 15 minutes without a keystroke the
ZEN-Writer saves, syncs one last time, says so at the bottom of the page and goes into deep sleep.
E-paper keeps its image without power. A button on the device wakes it, straight into the text.
A key on the Bluetooth keyboard cannot wake it (Bluetooth is off in deep sleep). The CrowPanel does
not sleep; it usually runs on a power supply.

**Dictation** (reTerminal E1001 and reTerminal Sticky, the boards with a microphone): off by default. Once switched on in
the menu, `/dictate` (or `/diktat`) + Enter in a text dictates sentence by sentence through the online service
(OpenAI Whisper); the menu says so before you switch it on. Enter stops, Esc discards.

## Online library (optional)

With Wi-Fi and a free account at [hermes3000.ai/zen-writer](https://hermes3000.ai/zen-writer), books
and texts are backed up. You can read them there, download them as text, Word or PDF, and delete
them. ZEN-Writer books are free, and Hermes runs **no AI** on them, not even in the background.

1. Sign in at **hermes3000.ai/zen-writer** with your e-mail address (a link by mail, no password).
2. Click **"Connect ZEN-Writer"**. A code such as `K7MQ-42PX` appears (valid for 10 minutes).
3. On the device: **Esc → Online library → Enter code** (German: Hermes-Ablage → Code eingeben),
   type the code, Enter.

Syncing happens in writing pauses (after 8 s) and only for changed texts; without Wi-Fi the device
just keeps writing and catches up later. A text edited online is never overwritten: the device's
version is added as a new text "… (ZEN-Writer)".

The connection is TLS, checked against the Let's Encrypt root certificates in `include/root_ca.h`.
The device holds a revocable 90-day token that it renews daily; you can disconnect it online at any
time.

**Updates over Wi-Fi:** connected devices fetch new firmware themselves: a check at start (after 30 s
idle) and every 6 hours, installed only after 5 minutes without a keystroke, MD5-verified, then a
restart. Only a newer version is installed.

## Gift mode: a greeting on first start

A ZEN-Writer given as a present can show a greeting when it is switched on for the first time: a
heading, a few lines and optionally a photo. Any key leads on to pairing and writing. It is put on
the device over USB with `tools/gift.py`; the text is also stored as a letter in the library.

```sh
.venv/bin/python tools/gift.py --title "Happy 60th birthday" --text-file greeting.txt \
    --letter-title "For Ulrich" --image photo.jpg --crop 0,650,1450,2162 --gamma 1.5 --reboot
.venv/bin/python tools/gift.py --preview preview.png --image photo.jpg --gamma 1.5   # preview only
.venv/bin/python tools/gift.py --arm --reboot   # show it again on the next start
```

Greeting and photo are files in the device's storage, not part of the firmware, so updates keep
them. A factory reset re-arms the greeting, so a tested device is still handed over as new. Light
faces dither to white: `--gamma 1.5` darkens the mid-tones, `--crop` cuts to the faces.

## Installing without building

You do not need to build anything to use a ZEN-Writer. The browser installer at
<https://hermes3000.ai/zen-writer/install> puts the latest release on the board over USB in a few
minutes: Chrome or Edge on a computer (Web Serial), the board on a USB-C cable, pick the board,
click install. It keeps your texts and settings unless you choose to erase the device. Once the
ZEN-Writer is on Wi-Fi and connected to the online library, later releases arrive over the air.
The installer can also set up Wi-Fi on the device (Improv Serial).

Build the firmware yourself only to change it.

## Building and flashing

Requires Python 3. The tools live in a local virtual environment:

```sh
python3 -m venv .venv
.venv/bin/pip install platformio esptool pyserial pillow
```

Build and flash (the first build downloads the ESP32 toolchain, several GB):

```sh
.venv/bin/pio run -e crowpanel579                    # or reterminal_e1001, reterminal_sticky, lilygo_t5_47
.venv/bin/pio run -e crowpanel579 -t upload --upload-port /dev/cu.usbserial-XXX
.venv/bin/pio device monitor -p /dev/cu.usbserial-XXX   # serial log, 115200 baud
```

- The USB serial chip of the CrowPanel and the reTerminal is only reliable at low baud rates, so
  they flash at 115200 baud (about a minute). The LilyGo uses the ESP32-S3's native USB
  (`/dev/cu.usbmodem…`).
- The demo (splash screen and typing into a book) follows the device's language; the environments
  `crowpanel579_en` and `crowpanel579_fr` pin it to English or French.
- Developing without a keyboard: text sent over the serial port lands in the editor too. Esc opens
  the menu, Ctrl+P / Ctrl+N move up and down, Ctrl+D deletes. On the CrowPanel, the Sticky and the LilyGo,
  Ctrl+S over serial prints the frame buffer (`FB <w> <h>`, then one hex line per row, a set bit
  is white) for a screenshot.
- To test power saving sooner:
  `PLATFORMIO_BUILD_FLAGS="-DSLEEP_AFTER_S=60" .venv/bin/pio run -e reterminal_e1001`.
  The battery voltage is logged once a minute (`battery: … mV`).
- `tools/release_firmware.py` builds every board and writes the release files that the server
  hands to the browser installer and to connected devices.

To go back to a board's original firmware, use the manufacturer's image and flasher (Seeed offers a
web flasher for the reTerminal; Elecrow and LilyGo publish theirs on their sites and on GitHub).

## Display refresh

E-paper is slow, so:

- While typing: a quick, calm **partial refresh** (about 0.4 s). New letters appear slightly lighter
  at first.
- In typing pauses (0.7 s): a **settle pass** brings the text to full black.
- After 40 partial refreshes or a minute's pause: a **full refresh** (flashes once) against
  ghosting.

## Fonts and images

`include/fonts.h`, `include/fonts_panel.h`, `include/fonts_panel_125.h` and `include/demo_frames.h` are generated and checked
in, so the build needs nothing else. The typeface is Cutive (`tools/fonts/`, SIL Open Font License
1.1): text 21 px, interface 14 px (line heights 28 and 19); the LilyGo's 234 ppi panel gets the
same face at 1.5×, the Sticky's 235 ppi panel at 1.25× (its layout is 640 × 384). Regenerate with:

```sh
.venv/bin/python tools/make_fonts.py   # -> include/fonts.h, include/fonts_panel.h, include/fonts_panel_125.h
.venv/bin/python tools/make_demo.py    # splash + book -> include/demo_frames.h (+ PNG previews)
```

## Code layout

```
src/
  main.cpp       flow: demo until a keyboard connects, then editor/menu; refresh strategy
  board.h        what differs between the boards
  epd.*          CrowPanel display driver (two SSD1683, partial/full refresh)
  epd_uc8179.cpp reTerminal E1001 display (GxEPD2)
  epd_ssd1677.cpp reTerminal Sticky display (GxEPD2)
  epd_t5s3*      LilyGo T5 4.7" display (LilyGo-EPD47 plus our own RMT pulse code)
  keyboard.*     BLE HID host (NimBLE), key repeat, German and US layouts
  lang.*         the device's language and keyboard layout (NVS), L("de", "en") for UI texts
  editor.*       one text: line wrapping, cursor, status line, saving
  library.*      books and texts on LittleFS (/library.json + /t/<id>.txt)
  menu.*         the menu behind Esc
  net.*          Wi-Fi and HTTPS
  hermes.*       pairing by code, device token
  cloud.*        sync with the online library in writing pauses
  ota.*          firmware updates over Wi-Fi
  improv.*       Improv Serial (Wi-Fi setup and updates from the browser installer)
  dictation.*    dictation (reTerminal E1001)
  power.*        deep sleep and wake-up
  peripherals.*  battery, clock, sensor
  buttons.*      device buttons per board
  gift.*         greeting on first start
  screens.*      welcome, factory reset, update progress
  draw.*, text.* drawing helpers, glyph rendering, UTF-8
  demo.*         demo sequence
include/         generated font and image data, root certificates
tools/           generators, release and gift tools, the typeface
```

## License

The firmware's own code is under the [MIT License](LICENSE), © 2026 HybridAI GmbH. Exceptions and
the licenses of the libraries are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). In
short: the CrowPanel firmware contains no GPL code. The firmware for the reTerminal E1001 (GxEPD2)
and the LilyGo T5 4.7″ (LilyGo-EPD47) links GPL-3.0 libraries, so those two binaries as a whole are
GPL-3.0. The Cutive typeface is under the SIL Open Font License 1.1. The names "Hermes 3000" and
"ZEN-Writer" and the logo are not covered by the license.
