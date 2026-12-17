# ZEN-Writer – Hermes 3000 auf E-Paper

Ein ablenkungsfreies Schreibgerät: eine Bluetooth-Tastatur, ein E-Paper-Display, sonst nichts.
Die Firmware läuft auf dem **Elecrow CrowPanel ESP32 5.79″ E-Paper** und zeigt, solange keine
Tastatur verbunden ist, eine Demo (Splash-Screen mit Hermes-3000-Logo, dann wird in ein
aufgeschlagenes Buch getippt).

## Hardware

| | |
|---|---|
| Board | Elecrow CrowPanel ESP32 E-Paper HMI 5.79″ |
| Chip | ESP32-S3 (8 MB Flash, 8 MB PSRAM), USB-Seriell über CH340 |
| Display | 792 × 272 px, schwarz/weiß, zwei SSD1683-Controller (Master/Slave) |
| Display-Pins | SCK 12, MOSI 11, CS 45, DC 46, RST 47, BUSY 48, Display-Strom GPIO 7 (HIGH) |
| Sonstiges | Power-LED GPIO 41, Tasten: Menü 2, Zurück 1, Drehrad 4/5/6 |

## Tastatur

Der ESP32-S3 kann nur **Bluetooth Low Energy (BLE)**, kein klassisches Bluetooth. Viele
Tastaturen mit „Bluetooth 5.0“ sind trotzdem klassisch und funktionieren nicht; Tastaturen mit
2,4-GHz-USB-Empfänger (z. B. Logitech Unifying) ebenfalls nicht. Im Datenblatt muss
ausdrücklich „Bluetooth Low Energy“ stehen.

**Getestet** (Stand 2026-12-08):

| Tastatur | Koppeln | Format der Tasten-Reports |
|---|---|---|
| Logitech Signature K650 | Kanaltaste halten, Code eintippen | 7 Byte (ohne reserviertes Byte) |
| Logitech Pebble Keys 2 (K380s) | Kanaltaste 1–3 drei Sekunden halten, Code eintippen | 8 Byte |
| Cherry MX-LP 2.1 Compact Wireless | Fn + Bluetooth-Kanaltaste drei Sekunden, kein Code | N-Key-Rollover-Bitmaske, 20 Byte (ab 0.3.4) |

Jeder Kanal einer Mehrkanal-Tastatur hat eine eigene BLE-Adresse. Ein Kanal, der an ein
anderes Gerät gekoppelt ist, wird gefunden, verbindet sich aber nicht („connect/pair failed“).
Reports, die die Firmware nicht versteht, stehen als „ble: ignored report len=…“ im seriellen Log.

**Koppeln:** Tastatur in den Pairing-Modus versetzen – das Board sucht ständig und verbindet
sich mit der ersten Tastatur, die es findet. Fragt die Tastatur nach einem Code, die Zahl aus
der Statuszeile („Pairing-Code: …“) eintippen und Enter drücken. Danach verbindet sie sich
automatisch wieder.

## Strom sparen (reTerminal E1001)

Nach 15 Minuten ohne Tastendruck speichert der ZEN-Writer, gleicht ein letztes Mal mit Hermes
ab, schreibt „Schläft – zum Weiterschreiben eine Taste oben am Gerät drücken“ unten auf die
Seite und geht in den Tiefschlaf. Das E-Paper behält sein Bild ohne Strom. Eine der drei
Tasten oben weckt ihn; er startet ohne Splash direkt im Text, die Tastatur verbindet sich nach
einem Tastendruck wieder. Eine Bluetooth-Taste kann ihn nicht wecken (Bluetooth ist im
Tiefschlaf aus). Er schläft auch am Netzteil – ob USB angeschlossen ist, erkennt die Firmware
nicht zuverlässig.

Ohne verbundene Tastatur sucht Bluetooth die erste Minute fast durchgehend, danach ein Viertel
der Zeit. Das CrowPanel schläft nicht (meist am Netzteil). Testbuild mit kürzerer Pause:
`PLATFORMIO_BUILD_FLAGS="-DSLEEP_AFTER_S=60" .venv/bin/pio run -e reterminal_e1001`. Die
Akkuspannung steht jede Minute im seriellen Log (`battery: … mV`).

## Als Geschenk: ein Gruß beim ersten Einschalten

Ein ZEN-Writer, der verschenkt wird, kann beim ersten Einschalten einen Gruß zeigen:
Überschrift, ein paar Zeilen und auf Wunsch ein Foto (gerastert, links). Eine beliebige
Taste, auch eine Gerätetaste, führt weiter zum Koppeln bzw. Schreiben. Aufgespielt wird
per USB mit `tools/gift.py`; der Text liegt zusätzlich als Brief in der Bibliothek.

```
.venv/bin/python tools/gift.py --title "Zum 60. Geburtstag" --text-file gruss.txt \
    --letter-title "Für Ulrich" --image foto.jpg --crop 0,650,1450,2162 --gamma 1.5 --reboot
.venv/bin/python tools/gift.py --preview vorschau.png --image foto.jpg --gamma 1.5   # nur ansehen
.venv/bin/python tools/gift.py --arm --reboot   # beim nächsten Start wieder zeigen
```

Gruß und Foto sind Dateien im Gerätespeicher, nicht Teil der Firmware: Updates über WLAN
behalten sie. **Werkseinstellungen schalten den Gruß wieder scharf**, so geht das Gerät
nach dem Testen wie neu aus der Hand. Helle Gesichter rastern zu Weiß: `--gamma 1.5`
dunkelt die Mitteltöne ab, `--crop` schneidet auf die Gesichter zu.

## Bedienung

- Tastaturbelegung: deutsch (QWERTZ), inkl. Umlaute, ß, € und @ – per AltGr (PC) oder
  Option (Mac)
- Pfeiltasten, Pos1/Ende, Bild auf/ab, Entf, Rücktaste; gehaltene Tasten wiederholen sich
- **Strg/Cmd + S** speichert sofort; ansonsten wird 3 s nach der letzten Eingabe automatisch
  gespeichert (interner Flash, bis ca. 300.000 Zeichen pro Text – der Text liegt im PSRAM)
Beim Einschalten zeigt der ZEN-Writer kurz den Splash-Screen und springt dann direkt in den
zuletzt geöffneten Text. Beim allerersten Start (noch keine Tastatur gekoppelt) erklärt ein
Willkommensbildschirm das Koppeln.

- **Esc** – oder die **MENU**-Taste am Gerät – öffnet das Menü (Pfeiltasten/Drehrad + Enter/Drücken,
  Esc/EXIT zurück):
  - **Weiterschreiben**, **Neuer Text**
  - **Texte in „…“** – alle Texte des aktuellen Buchs; Entf löscht einen Text vom Gerät
  - **Bücher** – Buch wechseln oder **Neues Buch** anlegen
  - **Text umbenennen**
  - **Hermes-Ablage** – mit einem Hermes-Konto verbinden, jetzt abgleichen, Verbindung trennen
  - **WLAN** – Netz suchen und Passwort eingeben
  - **Bildschirm auffrischen** (volle Aktualisierung gegen Geisterbilder)
  - **Software** – Version, nach Updates suchen, Update installieren
  - **Vorführmodus** – die Demo (Splash, Tippen ins Buch); beliebige Taste beendet sie
- **Werkseinstellungen:** MENU beim Einschalten 2 s halten, dann Drehrad drücken – löscht
  Tastatur-Kopplung, WLAN und Hermes-Verbindung, die Texte bleiben

Zum Entwickeln ohne Tastatur: Text, der über die serielle Schnittstelle (115200 Baud) gesendet
wird, landet ebenfalls im Editor und beendet die Demo. Esc öffnet das Menü, Strg+P/Strg+N
bewegen darin hoch/runter, Strg+D löscht.

## Hermes-Ablage

Bücher und Texte des Geräts werden – sobald WLAN und ein Hermes-Konto verbunden sind – in
[Hermes 3000](https://hermes3000.ai/zen-writer) gesichert: jedes Buch ein Hermes-Buch, jeder Text
ein Kapitel. Dort kann man sie lesen, als Text/Word/PDF herunterladen und löschen. ZEN-Writer-
Bücher kosten nichts, und Hermes setzt auf ihnen **keine KI** ein (auch nicht im Hintergrund).

1. Auf **hermes3000.ai/zen-writer** mit der E-Mail-Adresse anmelden (Link per Mail, kein Passwort).
2. **„ZEN-Writer verbinden“** klicken – ein Code wie `K7MQ-42PX` erscheint (10 Minuten gültig).
3. Am Gerät: **Esc → Hermes-Ablage → Code eingeben**, Code tippen, Enter.

Abgeglichen wird automatisch in Schreibpausen (nach 8 s), immer nur geänderte Texte; ohne WLAN
schreibt das Gerät einfach weiter und holt es später nach. Ein im Web gelöschter Text kommt nur
wieder, wenn man auf dem Gerät weiter darin schreibt. Wurde ein Text in Hermes bearbeitet, wird
er nie überschrieben: die Fassung vom Gerät kommt als neuer Text „… (ZEN-Writer)“ dazu.

### Updates über WLAN

Gekoppelte Geräte holen neue Firmware selbst von Hermes: Prüfung beim Start (nach 30 s Leerlauf)
und alle 6 Stunden, Installation erst nach 5 Minuten ohne Tastendruck, MD5-geprüft, danach
Neustart. Veröffentlichen:

```sh
# FW_VERSION in platformio.ini erhöhen, dann:
.venv/bin/python tools/release_firmware.py ../hermes3000-zenwriter   # Pfad zum Hermes-Repo
# dort server/firmware/zen-writer/ committen, PR, deployen
```

Die Verbindung läuft verschlüsselt (TLS, geprüft gegen die Let's-Encrypt-Stammzertifikate in
`include/root_ca.h`). Das Gerät hält einen widerrufbaren 90-Tage-Zugang, den es täglich erneuert;
in Hermes lässt er sich jederzeit trennen.

### Display-Aktualisierung

E-Paper ist langsam, daher:
- Beim Tippen: schnelle, ruhige **Teilaktualisierung** (~0,4 s). Neue Buchstaben erscheinen
  zunächst etwas heller.
- In Tipp-Pausen (0,7 s): ein **„Settle“-Durchgang** bringt den Text auf volle Schwärze.
- Nach 40 Teilaktualisierungen bzw. einer Minute Pause: eine **volle Aktualisierung**
  (blinkt einmal) gegen Geisterbilder.

## Bauen und Flashen

Voraussetzung: Python 3. Die Tools liegen in einer lokalen virtuellen Umgebung:

```sh
python3 -m venv .venv
.venv/bin/pip install platformio esptool pyserial pillow
```

Bauen und flashen:

```sh
.venv/bin/pio run                                    # bauen
.venv/bin/pio run -t upload --upload-port /dev/cu.usbserial-XXX
.venv/bin/pio device monitor -p /dev/cu.usbserial-XXX   # Log ansehen
```

Die Demo gibt es auf Deutsch (Standard), Englisch und Französisch – Splash-Screen und
getippter Text; der Editor selbst bleibt deutsch. Die Sprache wählt man über die Umgebung:

```sh
.venv/bin/pio run -e crowpanel579_en -t upload --upload-port /dev/cu.usbserial-XXX   # Englisch
.venv/bin/pio run -e crowpanel579_fr -t upload --upload-port /dev/cu.usbserial-XXX   # Französisch
```

Hinweise:
- Der Portname ändert sich beim Umstecken (`ls /dev/cu.usbserial-*`).
- Die USB-Seriell-Verbindung ist bei hohen Baudraten unzuverlässig, deshalb flasht
  `platformio.ini` mit 115200 Baud (~1 Minute).
- Der erste Build lädt die ESP32-Toolchain (mehrere GB).

## Schrift und Bilder neu erzeugen

`include/fonts.h` und `include/demo_frames.h` sind generiert und eingecheckt, damit der Build
ohne weitere Abhängigkeiten funktioniert. Neu erzeugen (die Schrift Cutive liegt unter
`tools/fonts/`, SIL Open Font License 1.1):

```sh
.venv/bin/python tools/make_fonts.py   # Schriften -> include/fonts.h
.venv/bin/python tools/make_demo.py    # Splash + Buch -> include/demo_frames.h (+ PNG-Vorschau)
```

Textschrift 21 px, Oberfläche 14 px (Zeilenhöhe 28/19); fürs 4,7″-Panel mit 234 ppi dieselbe
Schrift 1,5-fach in `include/fonts_panel.h`.

## Aufbau

```
src/
  main.cpp       Ablauf: Demo bis Tastatur verbunden, dann Editor/Menü; Refresh-Strategie
  epd.*          Display-Treiber (Elecrow-Ansteuerung, Hardware-SPI, Teil-/Vollaktualisierung)
  keyboard.*     BLE-HID-Host (NimBLE), Tastenwiederholung, deutsches Layout
  editor.*       ein Text: Zeilenumbruch, Cursor, Statuszeile, Speichern
  library.*      Bücher und Texte auf LittleFS (/library.json + /t/<id>.txt)
  menu.*         Menü hinter Esc: Texte, Bücher, WLAN, Hermes
  net.*          WLAN und HTTPS zur Hermes-API
  hermes.*       Kopplung per Code, Geräte-Token
  cloud.*        Abgleich mit Hermes in Schreibpausen
  ota.*          Firmware-Updates über Hermes
  buttons.*      MENU, EXIT, Drehrad
  screens.*      Willkommen, Werkseinstellungen, Update-Fortschritt
  draw.*         Zeichenhilfen (zentrierter Text, Häkchen, Briefkopf-Titel)
  text.*         Glyphen-Rendering, UTF-8
  demo.*         Demo-Sequenz
include/         generierte Schrift- und Bilddaten
tools/           Generatoren + Hermes-3000-Logo
```

## Werks-Firmware wiederherstellen

Vor dem ersten Flashen wurde der komplette Flash gesichert (nicht im Repo, nur lokal unter
`backup/flash_backup_8MB.bin`). Zurückspielen:

```sh
.venv/bin/esptool --port /dev/cu.usbserial-XXX --baud 115200 write-flash 0 backup/flash_backup_8MB.bin
```

## Lizenz

Der eigene Code steht unter der [MIT-Lizenz](LICENSE), © 2026 HybridAI GmbH. Ausnahmen und die
Lizenzen der Bibliotheken stehen in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Kurz: Die
Firmware fürs CrowPanel enthält keinen GPL-Code. Die Firmware für den reTerminal E1001 (GxEPD2)
und den LilyGo T5 4.7″ (LilyGo-EPD47) bindet GPL-3.0-Bibliotheken ein, deshalb stehen diese
beiden Binaries als Ganzes unter GPL-3.0. Die Schrift Cutive steht unter der SIL Open Font
License 1.1. Name und Logo „Hermes 3000“ / „ZEN-Writer“ sind von der Lizenz nicht erfasst.
