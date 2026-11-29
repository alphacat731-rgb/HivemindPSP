#!/usr/bin/env python3
"""Create Vita-compatible indexed LiveArea PNG assets."""
from pathlib import Path
import math
import struct
import zlib
import sys

from PIL import Image


def make_icon(source: Path, destination: Path):
    """Use the repository's original ICON0.png without stretching it.

    Vita LiveArea expects a square 128x128 icon. The repository artwork is
    144x80, so it is fitted proportionally and centered on a dark square
    background, then quantized to an indexed 8-bit PNG.
    """
    with Image.open(source) as original:
        artwork = original.convert("RGBA")
        artwork.thumbnail((128, 128), Image.Resampling.LANCZOS)

        canvas = Image.new("RGBA", (128, 128), (5, 8, 16, 255))
        position = ((128 - artwork.width) // 2, (128 - artwork.height) // 2)
        canvas.alpha_composite(artwork, position)

        indexed = canvas.convert("RGB").quantize(
            colors=256,
            method=Image.Quantize.MEDIANCUT,
            dither=Image.Dither.NONE,
        )
        destination.parent.mkdir(parents=True, exist_ok=True)
        indexed.save(destination, format="PNG", optimize=True)


def make_png(path: Path, width: int, height: int, mode: str):
    """Write an opaque 8-bit indexed PNG (colour type 3)."""
    palette = []
    palette_indices = {}
    rows = bytearray()

    for y in range(height):
        rows.append(0)  # PNG filter: None
        for x in range(width):
            nx = (x - width * 0.5) / min(width, height)
            ny = (y - height * 0.5) / min(width, height)
            radius = math.sqrt(nx * nx + ny * ny)
            base = int(10 + 12 * (y / max(1, height - 1)))
            rgb = (base, base + 5, base + 18)

            ring = abs(radius - 0.235) < 0.012 or abs(radius - 0.155) < 0.010
            cross = (abs(nx) < 0.018 and abs(ny) < 0.29) or (
                abs(ny) < 0.018 and abs(nx) < 0.29)
            diagonal = abs(abs(nx) - abs(ny)) < 0.012 and radius < 0.28

            if ring:
                rgb = (40, 220, 190)
            if cross or diagonal:
                rgb = (230, 238, 245)
            if radius < 0.055:
                rgb = (240, 190, 75)
            if mode == "startup" and (
                x < width * 0.05 or x > width * 0.95 or
                y < height * 0.05 or y > height * 0.95
            ):
                rgb = (5, 8, 16)

            index = palette_indices.get(rgb)
            if index is None:
                if len(palette) >= 256:
                    raise ValueError("LiveArea image used more than 256 colours")
                index = len(palette)
                palette_indices[rgb] = index
                palette.append(rgb)
            rows.append(index)

    palette_data = bytearray()
    for rgb in palette:
        palette_data.extend(rgb)
    palette_data.extend(b"\x00" * (768 - len(palette_data)))

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff))

    png = (
        b"\x89PNG\r\n\x1a\n" +
        chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0)) +
        chunk(b"PLTE", bytes(palette_data)) +
        chunk(b"IDAT", zlib.compress(bytes(rows), 9)) +
        chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(
            "usage: create_vita_assets.py OUTPUT_DIR REPOSITORY_ICON0_PNG"
        )
    root = Path(sys.argv[1])
    original_icon = Path(sys.argv[2])
    if not original_icon.is_file():
        raise SystemExit(f"Repository icon not found: {original_icon}")

    live = root / "sce_sys" / "livearea" / "contents"
    make_icon(original_icon, root / "sce_sys" / "icon0.png")
    make_png(live / "bg.png", 840, 500, "background")
    make_png(live / "startup.png", 280, 158, "startup")
    (live / "template.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        '<livearea style="a1" format-ver="01.00" content-rev="1">\n'
        '  <livearea-background><image>bg.png</image></livearea-background>\n'
        '  <gate><startup-image>startup.png</startup-image></gate>\n'
        '</livearea>\n',
        encoding="utf-8")


if __name__ == "__main__":
    main()
