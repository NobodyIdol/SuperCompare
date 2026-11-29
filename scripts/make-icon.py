"""Generates the application icon: a yellow rounded square with "SC".

Run from the repository root:

    python scripts/make-icon.py

Writes src/ui/resources/appicon.ico (multi-size) plus preview PNGs under
%TEMP% so the shapes can be checked without opening Explorer.
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

BACKGROUND = (255, 196, 0, 255)      # amber yellow
BORDER = (224, 158, 0, 255)          # slightly darker edge for light toolbars
INK = (27, 27, 31, 255)              # near-black lettering
FONT_PATH = r"C:\Windows\Fonts\segoeuib.ttf"

BASE = 1024
RADIUS_RATIO = 0.22
TEXT_RATIO = 0.56                    # glyph height relative to the canvas
TRACKING_RATIO = -0.045              # tighten the pair so "SC" reads as a mark


def render(size: int) -> Image.Image:
    """Draws one size from scratch so the small sizes stay as crisp as possible."""
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    radius = int(size * RADIUS_RATIO)
    draw.rounded_rectangle((0, 0, size - 1, size - 1), radius=radius, fill=BACKGROUND)

    # A thin edge keeps the icon from dissolving into a light background.
    if size >= 32:
        stroke = max(1, int(size * 0.018))
        draw.rounded_rectangle(
            (stroke // 2, stroke // 2, size - 1 - stroke // 2, size - 1 - stroke // 2),
            radius=radius,
            outline=BORDER,
            width=stroke,
        )

    # Below 24 px two letters collapse into a smudge, so the smallest sizes use
    # the leading S alone - the same trick most two-letter marks use.
    text = "SC" if size >= 24 else "S"
    ratio = TEXT_RATIO if size >= 24 else 0.66
    font = ImageFont.truetype(FONT_PATH, int(size * ratio))
    tracking = size * TRACKING_RATIO

    glyphs = []
    for char in text:
        box = draw.textbbox((0, 0), char, font=font)
        glyphs.append((char, box[2] - box[0]))

    total = sum(width for _, width in glyphs) + tracking * (len(glyphs) - 1)
    x = (size - total) / 2.0

    for char, width in glyphs:
        box = draw.textbbox((0, 0), char, font=font)
        # Center on the glyph's own ink box, not the font line box.
        y = (size - (box[3] - box[1])) / 2.0 - box[1]
        draw.text((x - box[0], y), char, font=font, fill=INK)
        x += width + tracking

    return image


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = os.path.join(root, "src", "ui", "resources")
    os.makedirs(out_dir, exist_ok=True)

    sizes = [256, 128, 64, 48, 40, 32, 24, 20, 16]
    base = render(BASE)

    # Stack the frames so Pillow writes one image per ICO size.
    frames = [render(size) for size in sizes]
    ico_path = os.path.join(out_dir, "appicon.ico")
    frames[0].save(ico_path, format="ICO", sizes=[(s, s) for s in sizes],
                   append_images=frames[1:])
    print("wrote", ico_path, os.path.getsize(ico_path), "bytes")

    # A PNG for non-Windows builds and for documentation.
    png_path = os.path.join(out_dir, "appicon.png")
    base.resize((256, 256), Image.LANCZOS).save(png_path)
    print("wrote", png_path)

    preview_dir = os.path.join(os.environ.get("TEMP", "."), "sc-icon-preview")
    os.makedirs(preview_dir, exist_ok=True)
    for size in (16, 32, 48, 256):
        path = os.path.join(preview_dir, f"icon-{size}.png")
        render(size).save(path)
        print("preview", path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
