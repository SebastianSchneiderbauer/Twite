#!/usr/bin/env python3
"""Makes all application and document icons from twite.webp. Needs Pillow, and macOS for
the .icns files."""

import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageOps

HERE = Path(__file__).parent
RESOURCES = HERE.parent.parent
PHOTO = Image.open(HERE / "twite.webp").convert("RGBA")

BACKGROUND = (211, 213, 216, 255)

# The colors of the dark, medium and light feathers
DARK, MEDIUM, LIGHT = "#1F0C03", "#B4540F", "#F6D9B4"


def make_bird():
    """The bird in color, without the empty space around it."""
    alpha = PHOTO.getchannel("A")
    gray = ImageOps.autocontrast(
        PHOTO.convert("RGB").convert("L"),
        cutoff=(0.5, 1.0),
        mask=alpha.point(lambda v: 255 if v > 200 else 0),
    )
    result = ImageOps.colorize(gray, DARK, LIGHT, MEDIUM, midpoint=105)
    result.putalpha(alpha)
    return result.crop(alpha.point(lambda v: 255 if v > 20 else 0).getbbox())


def resize(image, size):
    # Transparent pixels must not add their colour to the edges
    return image.convert("RGBa").resize(size, Image.LANCZOS).convert("RGBA")


BIRD = make_bird()


def draw_bird(size, height):
    """A square with the bird in its center. The height is a part of the square's."""
    n = round(BIRD.height / height)
    square = Image.new("RGBA", (n, n))
    square.paste(BIRD, ((n - BIRD.width) // 2, (n - BIRD.height) // 2))
    result = Image.new("RGBA", (size, size), BACKGROUND)
    result.alpha_composite(resize(square, (size, size)))
    return result


def app_icon(size, mac=False):
    # Windows and Linux have no common shape with a margin
    if size <= 20:
        height, margin = 0.96, 0
    elif size <= 42:
        height, margin = 0.92, 0 if size < 32 else 1
    elif mac:
        height, margin = 0.8, round(size * 100 / 1024)
    else:
        height, margin = 0.8, round(size * 0.03)

    scale = 4 if size <= 256 else 2
    full, edge = size * scale, margin * scale
    inner = full - 2 * edge
    tile = draw_bird(inner, height)
    mask = Image.new("L", (inner, inner))
    ImageDraw.Draw(mask).rounded_rectangle(
        (0, 0, inner - 1, inner - 1), radius=inner * 0.225, fill=255
    )
    tile.putalpha(mask)
    icon = Image.new("RGBA", (full, full))
    icon.paste(tile, (edge, edge))
    return resize(icon, (size, size))


def doc_icon(size):
    """A sheet of paper with a folded corner and the bird."""
    n = 1024
    left, top, right, bottom, fold = 152, 48, 872, 976, 200
    outline = [
        (left, top),
        (right - fold, top),
        (right, top + fold),
        (right, bottom),
        (left, bottom),
    ]
    sheet = Image.new("L", (n, n))
    ImageDraw.Draw(sheet).polygon(outline, fill=255)

    icon = Image.new("RGBA", (n, n))
    shadow = ImageChops.offset(sheet, 0, 10).filter(ImageFilter.GaussianBlur(14))
    icon.paste((0, 0, 0, 255), mask=shadow.point(lambda v: v * 0.45))
    icon.paste((252, 252, 252, 255), mask=sheet)
    corner = [(right - fold, top), (right - fold, top + fold), (right, top + fold)]
    ImageDraw.Draw(icon).polygon(corner, fill=(205, 205, 205, 255))

    width = 720 if size <= 32 else 580
    photo = draw_bird(width, 0.96 if size <= 32 else 0.86)
    icon.paste(photo, ((left + right - width) // 2, 256 if size <= 32 else 310))
    ImageDraw.Draw(icon).line(
        outline + outline[:1], fill=(130, 130, 130, 255), width=max(6, n // size)
    )
    return resize(icon, (size, size))


def save_ico(path, make, sizes):
    images = [make(size) for size in sizes]
    images[-1].save(path, sizes=[(s, s) for s in sizes], append_images=images[:-1])


def save_icns(path, make):
    with tempfile.TemporaryDirectory(suffix=".iconset") as folder:
        for size in (16, 32, 128, 256, 512):
            make(size).save(f"{folder}/icon_{size}x{size}.png")
            make(2 * size).save(f"{folder}/icon_{size}x{size}@2x.png")
        subprocess.run(["iconutil", "-c", "icns", "-o", path, folder], check=True)


def main():
    app_icon(256).save(RESOURCES / "graphics/images/AppIcon.png", optimize=True)
    doc_icon(32).save(RESOURCES / "graphics/images/DocIcon.png", optimize=True)
    app_icon(150).save(RESOURCES / "documentation/manual/images/icon.png", optimize=True)

    linux = RESOURCES / "linux/icons"
    for size in (8, 16, 22, 24, 32, 36, 42, 48, 64, 72, 96, 128, 192, 256, 512):
        app_icon(size).save(linux / f"icon_{size}.png", optimize=True)
    app_icon(1024).save(linux / "tb_icon_orig.png", optimize=True)

    windows = RESOURCES / "win32/icons"
    save_ico(windows / "AppIcon.ico", app_icon, (16, 32, 48, 64, 128, 256))
    save_ico(windows / "DocIcon.ico", doc_icon, (16, 32, 48, 64, 128, 256))
    save_ico(windows / "WindowIcon.ico", app_icon, (16, 32))

    save_icns(RESOURCES / "mac/icons/AppIcon.icns", lambda size: app_icon(size, mac=True))
    save_icns(RESOURCES / "mac/icons/DocIcon.icns", doc_icon)


if __name__ == "__main__":
    main()
