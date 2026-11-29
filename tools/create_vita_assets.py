#!/usr/bin/env python3
"""Create dependency-free, Vita-compatible indexed LiveArea PNG assets."""
from pathlib import Path
import math
import struct
import zlib
import sys


def make_png(path: Path, width: int, height: int, mode: str):
    """Write an opaque 8-bit indexed PNG (colour type 3).

    Vita's LiveArea installer rejects RGBA PNGs. Building the palette PNG
    directly keeps this script dependency-free and guarantees the encoding.
    """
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

    # PLTE entries are RGB triples. Pad to 256 entries but retain 8-bit indices.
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
    if len(sys.argv) != 2:
        raise SystemExit("usage: create_vita_assets.py OUTPUT_DIR")
    root = Path(sys.argv[1])
    live = root / "sce_sys" / "livearea" / "contents"
    make_png(root / "sce_sys" / "icon0.png", 128, 128, "icon")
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
