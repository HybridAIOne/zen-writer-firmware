"""Publishes the firmware for over-the-air updates via Hermes.

Builds every board (BOARDS below) and puts each image and its manifest into
<hermes repo>/server/firmware/zen-writer/ — the CrowPanel in the folder itself
(devices up to 0.3.2 ask without naming a board), every other board in a subfolder
of its id — replacing the previous release. Both boards are ESP32-S3s, so a mix-up
would install fine and show a blank screen; the server serves each board only its
own folder. Commit
that in the Hermes repo and deploy; paired ZEN-Writers pick it up within hours
(or at once via Menü → Software → Nach Updates suchen).

    .venv/bin/python tools/release_firmware.py ../hermes3000-zenwriter [board]

With a board id it publishes only that board, e.g. a new board at the current version.

The version is FW_VERSION in platformio.ini: bump it first, devices only install a
version newer than their own.

Alongside the image it publishes the bootloader, partition table and boot_app0 for
the browser installer (hermes3000.ai/zen-writer/installieren, ESP Web Tools):
together they flash a blank or bricked board over USB.
"""
import hashlib
import json
import re
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# board id (as the firmware sends it, board.h) -> (PlatformIO env, subfolder or None)
BOARDS = {
    "crowpanel579": ("crowpanel579", None),
    "reterminal-e1001": ("reterminal_e1001", "reterminal-e1001"),
    "lilygo-t5-47": ("lilygo_t5_47", "lilygo-t5-47"),
    "reterminal-sticky": ("reterminal_sticky", "reterminal-sticky"),
}
# The venv lives in the main checkout; a worktree uses that one.
PIO = next((p for p in (ROOT / ".venv/bin/pio", ROOT.parent / "hermes3000_esp32/.venv/bin/pio") if p.exists()),
           ROOT / ".venv/bin/pio")
BOOT_APP0 = (Path.home() / ".platformio" / "packages" / "framework-arduinoespressif32"
             / "tools" / "partitions" / "boot_app0.bin")


def main():
    if len(sys.argv) not in (2, 3) or (len(sys.argv) == 3 and sys.argv[2] not in BOARDS):
        sys.exit(__doc__)
    base = Path(sys.argv[1]).resolve() / "server" / "firmware" / "zen-writer"
    if not base.parent.parent.is_dir():
        sys.exit(f"Not a Hermes repo: {sys.argv[1]}")

    ini = (ROOT / "platformio.ini").read_text()
    match = re.search(r'-DFW_VERSION=\\"([\d.]+)\\"', ini)
    if not match:
        sys.exit("FW_VERSION not found in platformio.ini")
    version = match.group(1)
    only = sys.argv[2] if len(sys.argv) == 3 else None
    for board, (env, sub) in BOARDS.items():
        if only and board != only:
            continue
        publish(board, env, base / sub if sub else base, version)


def publish(board, env, target, version):
    subprocess.run([str(PIO), "run", "-e", env], cwd=ROOT, check=True)
    build = ROOT / ".pio" / "build" / env
    image = (build / "firmware.bin").read_bytes()

    target.mkdir(parents=True, exist_ok=True)
    for old in target.glob("*.bin"):
        old.unlink()
    name = f"zenwriter-{version}.bin"
    (target / name).write_bytes(image)
    # Browser installer: offsets of the ESP32-S3 with default_8MB.csv (default_16MB.csv,
    # LilyGo, puts otadata and app0 at the same places). Flashing
    # only these parts leaves NVS (Wi-Fi, pairing) and LittleFS (texts) alone.
    web = {}
    for key, source, offset in (
        ("bootloader", build / "bootloader.bin", 0x0),
        ("partitions", build / "partitions.bin", 0x8000),
        ("bootApp0", BOOT_APP0, 0xE000),
    ):
        part = f"{key.lower()}-{version}.bin"
        (target / part).write_bytes(source.read_bytes())
        web[key] = {"file": part, "offset": offset}
    manifest = {
        "board": board,
        "version": version,
        "file": name,
        "size": len(image),
        "md5": hashlib.md5(image).hexdigest(),
        "sha256": hashlib.sha256(image).hexdigest(),
        "builtAt": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "web": {**web, "app": {"file": name, "offset": 0x10000}},
    }
    (target / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Published {board}: {name} ({len(image)} bytes) to {target}")


if __name__ == "__main__":
    main()
