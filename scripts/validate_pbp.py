#!/usr/bin/env python3
"""Validate the HivemindPSP PBP, XMB title and icon."""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path


def png_dimensions(data: bytes) -> tuple[int, int]:
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise ValueError("Embedded ICON0 is not a valid PNG.")
    return struct.unpack(">II", data[16:24])


def validate_pbp(path: Path, expected_title: str, expected_icon: Path | None) -> tuple[int, int]:
    data = path.read_bytes()
    if len(data) < 40 or data[:4] != b"\x00PBP":
        raise ValueError("File is not a valid PBP package.")
    version = struct.unpack_from("<I", data, 4)[0]
    offsets = struct.unpack_from("<8I", data, 8)
    if offsets[0] < 40:
        raise ValueError("First PBP section starts inside the header.")
    if any(offset > len(data) for offset in offsets):
        raise ValueError("PBP section offset points beyond end of file.")
    if any(left > right for left, right in zip(offsets, offsets[1:])):
        raise ValueError("PBP section offsets are not in ascending order.")

    param_sfo = data[offsets[0]:offsets[1]]
    if expected_title.encode("utf-8") not in param_sfo:
        raise ValueError(f"PARAM.SFO does not contain the XMB title {expected_title}.")
    icon = data[offsets[1]:offsets[2]]
    if png_dimensions(icon) != (144, 80):
        raise ValueError("Embedded ICON0 must be exactly 144x80.")
    if expected_icon and icon != expected_icon.read_bytes():
        raise ValueError("Embedded ICON0 does not match the repository ICON0.png.")

    # The project intentionally has no XMB loading overlay or background.
    if offsets[3] != offsets[4] or offsets[4] != offsets[5]:
        raise ValueError("PIC0/PIC1 sections must be empty; HivemindPSP uses no loading image or background.")

    executable_size = offsets[7] - offsets[6]
    if executable_size <= 0:
        raise ValueError("DATA.PSP is empty; this is not a bootable application.")
    return version, executable_size


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("pbp", type=Path)
    parser.add_argument("--title", default="HivemindPSP")
    parser.add_argument("--icon", type=Path, default=Path("ICON0.png"))
    args = parser.parse_args()
    try:
        version, executable_size = validate_pbp(args.pbp, args.title, args.icon)
    except (OSError, ValueError, struct.error) as exc:
        print(f"PBP validation failed: {exc}", file=sys.stderr)
        return 1
    print(
        f"PBP validated: {args.pbp} ({args.pbp.stat().st_size} bytes; "
        f"version 0x{version:08X}; DATA.PSP {executable_size} bytes; "
        f"title {args.title}; ICON0 144x80; PIC0/PIC1 empty)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
