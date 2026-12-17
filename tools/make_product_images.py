"""Product images for the ZEN-Writer pages on hermes3000.ai.

Renders the device's screens the way the firmware draws them (same fonts, sizes,
1-bit), on an e-paper tone, framed as the device. Until there are photos.

    .venv/bin/python tools/make_product_images.py ../hermes3000-zenwriter/client/public/img/zen-writer
"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).parent
TW = str(Path(__file__).parent / "fonts" / "Cutive-Regular.ttf")  # the firmware's face, OFL-1.1
W, H = 792, 272
TEXT = ImageFont.truetype(TW, 21)
UI = ImageFont.truetype(TW, 14)
MARGIN = 22
INK, PAPER = (34, 33, 31), (236, 234, 227)


def canvas():
    img = Image.new("L", (W, H), 255)
    return img, ImageDraw.Draw(img)


def wrap(d, text, font, width):
    lines = []
    for para in text.split("\n"):
        line = ""
        for word in para.split(" "):
            test = (line + " " + word).strip()
            if d.textlength(test, font=font) > width and line:
                lines.append(line)
                line = word
            else:
                line = test
        lines.append(line)
    return lines


def status(d, left, right):
    d.line([(MARGIN, 245), (W - MARGIN, 245)], fill=0)
    d.text((MARGIN, 250), left, font=UI, fill=0)
    d.text((W - MARGIN - d.textlength(right, font=UI), 250), right, font=UI, fill=0)


def writing():
    img, d = canvas()
    text = ("Der erste Satz ist immer der schwerste. Also fange ich einfach an, Wort für Wort, "
            "ohne Ablenkung. Kein Postfach, keine Benachrichtigungen – nur die Tasten, das leise "
            "Papier und meine Gedanken.\nDraußen wird es langsam hell. Ich schreibe weiter")
    lines = wrap(d, text, TEXT, W - 2 * MARGIN)
    y = 8
    for ln in lines[:7]:
        d.text((MARGIN, y), ln, font=TEXT, fill=0)
        y += 31
    last = lines[min(len(lines), 7) - 1]
    cx = MARGIN + d.textlength(last, font=TEXT) + 2
    d.rectangle([cx, y - 31 + 2, cx + 1, y - 31 + 28], fill=0)
    status(d, "Mein Roman  ·  Kapitel 3  ·  412 Wörter  ·  gespeichert", "Logi K650  ·  Hermes: abgeglichen")
    return img


def menu():
    img, d = canvas()
    d.text((MARGIN, 8), "Menü", font=TEXT, fill=0)
    items = [("Weiterschreiben", ""), ("Neuer Text", ""), ("Texte in „Mein Roman“", ""),
             ("Bücher", ""), ("Text umbenennen", ""), ("Hermes-Ablage", "abgeglichen")]
    y = 46
    for i, (label, hint) in enumerate(items):
        sel = i == 3
        if sel:
            d.rectangle([MARGIN - 6, y, W - MARGIN + 6, y + 28], fill=0)
        d.text((MARGIN + 4, y), label, font=TEXT, fill=255 if sel else 0)
        if hint:
            d.text((W - MARGIN - 4 - d.textlength(hint, font=UI), y + 7), hint, font=UI, fill=255 if sel else 0)
        y += 31
    d.line([(MARGIN, 245), (W - MARGIN, 245)], fill=0)
    d.text((MARGIN, 250), "Pfeiltasten: wählen    Enter: öffnen    Esc: zurück", font=UI, fill=0)
    return img


def continuing():
    img, d = canvas()
    ctx = ("… und als sie die Tür hinter sich schloss, wusste sie, dass es kein Zurück mehr gab. "
           "Der Zug fuhr pünktlich, wie immer. Nur sie war eine andere.")
    y = 8
    for ln in wrap(d, ctx, UI, W - 2 * MARGIN)[-4:]:
        d.text((MARGIN, y), ln, font=UI, fill=0)
        y += 21
    y += 4
    for x in range(MARGIN, MARGIN + 120, 6):
        d.line([(x, y), (x + 2, y)], fill=0)
    y += 8
    t = "In Hamburg regnete es. Sie stieg aus und ging los"
    d.text((MARGIN, y), t, font=TEXT, fill=0)
    cx = MARGIN + d.textlength(t, font=TEXT) + 2
    d.rectangle([cx, y + 2, cx + 1, y + 28], fill=0)
    status(d, "Der Zug  ·  Kapitel 7  ·  11 Wörter  ·  gespeichert", "Logi K650  ·  Hermes: abgeglichen")
    return img


def splash():
    return Image.open(HERE / "demo_preview" / "00_splash_de.png").convert("L")


def device(screen, scale=2):
    """The screen on an e-paper tone, in a dark bezel."""
    s = screen.point(lambda p: 255 if p > 140 else 0).resize((W * scale, H * scale), Image.NEAREST)
    paper = Image.new("RGB", s.size, PAPER)
    ink = Image.new("RGB", s.size, INK)
    face = Image.composite(paper, ink, s)
    pad, r = 34 * scale // 2, 26 * scale // 2
    out = Image.new("RGBA", (face.width + 2 * pad, face.height + 2 * pad), (0, 0, 0, 0))
    d = ImageDraw.Draw(out)
    d.rounded_rectangle([0, 0, out.width - 1, out.height - 1], radius=r, fill=(43, 43, 41, 255))
    d.rounded_rectangle([pad - 4, pad - 4, pad + face.width + 3, pad + face.height + 3], radius=6,
                        fill=(24, 24, 23, 255))
    out.paste(face, (pad, pad))
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    target = Path(sys.argv[1])
    target.mkdir(parents=True, exist_ok=True)
    for name, render in [("writing", writing), ("menu", menu), ("continue", continuing), ("splash", splash)]:
        img = device(render())
        img.save(target / f"zen-writer-{name}.png", optimize=True)
        print("wrote", target / f"zen-writer-{name}.png", img.size)


if __name__ == "__main__":
    main()
