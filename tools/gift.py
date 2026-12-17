"""Turns a ZEN-Writer into a present: a greeting on the first start, optionally with a
picture, and the same text as a letter in the device's library.

The greeting lives in files on the device (not in the firmware), so updates over
Wi-Fi keep it. It shows once; a factory reset (hold MENU) arms it again, as does
`--arm` here. Talks to the running firmware over USB (src/gift.cpp).

    .venv/bin/python tools/gift.py --title "Zum 60. Geburtstag" \\
        --text-file gruss.txt --letter-title "Für Ulrich" --image foto.jpg --reboot
    .venv/bin/python tools/gift.py --preview vorschau.png --image foto.jpg --crop 25,45,215,300 --gamma 1.5
    .venv/bin/python tools/gift.py --arm --reboot     # show it again at the next start
    .venv/bin/python tools/gift.py --clear            # remove greeting and picture

The picture is scaled into the left part of the screen and dithered to black and
white (Floyd-Steinberg), which is what e-paper shows well.
"""
import argparse
import glob
import json
import struct
import sys
import time

import serial
from PIL import Image, ImageFilter, ImageOps

# Largest picture per board: at most half the width (src/gift.cpp refuses wider),
# the height minus the margins.
BOARDS = {"reterminal": (360, 408), "crowpanel": (300, 232)}


def dither(path, board, crop=None, gamma=1.0):
    """Crop, scale to fit (small photos are enlarged), darken the midtones with
    gamma > 1 (a bright face otherwise dithers to white), then dither."""
    max_w, max_h = BOARDS[board]
    img = ImageOps.exif_transpose(Image.open(path)).convert("L")
    if crop:
        img = img.crop(crop)
    scale = min(max_w / img.width, max_h / img.height)
    img = img.resize((round(img.width * scale), round(img.height * scale)), Image.LANCZOS)
    img = img.filter(ImageFilter.UnsharpMask(radius=2, percent=110, threshold=2))
    img = ImageOps.autocontrast(img, cutoff=(1, 3))
    if gamma != 1.0:
        img = img.point(lambda v: int(255 * (v / 255) ** gamma))
    return img.convert("1")  # Floyd-Steinberg by default


def image_file(img):
    w, h = img.size
    row = (w + 7) // 8
    bits = bytearray(row * h)
    px = img.load()
    for y in range(h):
        for x in range(w):
            if px[x, y]:  # white
                bits[y * row + x // 8] |= 0x80 >> (x % 8)
    return struct.pack("<HH", w, h) + bytes(bits)


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbserial*") + glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyUSB*"))
    if not ports:
        sys.exit("No ZEN-Writer found on USB (pass --port).")
    return ports[0]


def open_port(port):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    s.dtr = s.rts = False  # set before opening; some boards restart anyway (wait_until_ready)
    s.open()
    return s


def wait_until_ready(s):
    """Opening the port restarts some boards (the reTerminal's USB chip toggles the
    reset line). A command sent during start-up is lost, so wait for the first full
    display refresh, which ends setup()."""
    end = time.time() + 2
    seen = b""
    while time.time() < end:
        seen += s.read(256)
        if b"starting" in seen:
            break
    else:
        return  # quiet: the board was already running
    end = time.time() + 30
    while time.time() < end and b"display: full refresh" not in seen:
        seen += s.read(256)
    time.sleep(0.5)


def wait_for(s, prefix, timeout):
    end = time.time() + timeout
    buf = b""
    while time.time() < end:
        buf += s.read(256)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = line.decode("utf-8", "replace").strip()
            if text.startswith("gift: error"):
                sys.exit(text)
            if text.startswith(prefix):
                return text
    sys.exit(f"No answer from the device ({prefix!r}). Is the ZEN-Writer firmware 0.3.6 or newer running?")


def command(s, cmd, payload=b""):
    s.reset_input_buffer()
    s.write(b"\x02" + f"{cmd} {len(payload)}\n".encode())
    if payload:
        wait_for(s, f"gift: ready {cmd}", 10)
        for i in range(0, len(payload), 1024):
            s.write(payload[i : i + 1024])
    print(wait_for(s, f"gift: ok {cmd}", 30))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--board", choices=BOARDS, default="reterminal")
    ap.add_argument("--title")
    ap.add_argument("--text")
    ap.add_argument("--text-file")
    ap.add_argument("--letter-title", default="", help="also store the text as a letter in the library")
    ap.add_argument("--image")
    ap.add_argument("--crop", help="x1,y1,x2,y2 in pixels of the original photo")
    ap.add_argument("--gamma", type=float, default=1.0, help=">1 darkens the midtones (try 1.5 for faces)")
    ap.add_argument("--no-image", action="store_true")
    ap.add_argument("--arm", action="store_true")
    ap.add_argument("--clear", action="store_true")
    ap.add_argument("--reboot", action="store_true", help="restart the device afterwards")
    ap.add_argument("--preview", help="only write the dithered picture to this PNG")
    a = ap.parse_args()

    text = open(a.text_file, encoding="utf-8").read().strip() if a.text_file else a.text
    crop = tuple(int(v) for v in a.crop.split(",")) if a.crop else None
    img = dither(a.image, a.board, crop, a.gamma) if a.image else None
    if a.preview:
        if not img:
            sys.exit("--preview needs --image")
        img.save(a.preview)
        print(f"{a.preview}: {img.size[0]} x {img.size[1]} px")
        return

    s = open_port(a.port or find_port())
    wait_until_ready(s)
    if a.clear:
        command(s, "clear")
    if text is not None:
        doc = {"title": a.title or "", "text": text, "letterTitle": a.letter_title}
        command(s, "text", json.dumps(doc, ensure_ascii=False).encode("utf-8"))
    if img:
        command(s, "image", image_file(img))
    if a.no_image:
        command(s, "noimage")
    if a.arm:
        command(s, "arm")
    if a.reboot:
        s.rts = True  # EN low: reset, as esptool does
        time.sleep(0.2)
        s.rts = False
        print("restarting")
    s.close()


if __name__ == "__main__":
    main()
