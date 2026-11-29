#!/usr/bin/env python3
"""Validate HivemindPSP's input video and XMB icon before encoding."""
from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def png_dimensions(path: Path) -> tuple[int, int]:
    data = path.read_bytes()
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise ValueError(f"{path.name}: invalid PNG header")
    return struct.unpack(">II", data[16:24])


def probe(path: Path, ffprobe: str) -> dict:
    result = subprocess.run(
        [ffprobe, "-v", "error", "-show_format", "-show_streams", "-of", "json", str(path)],
        check=True, capture_output=True, text=True,
    )
    return json.loads(result.stdout)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--video", type=Path, default=ROOT / "intro.mp4")
    parser.add_argument("--icon", type=Path, default=ROOT / "ICON0.png")
    parser.add_argument("--ffprobe", default="ffprobe")
    args = parser.parse_args()

    errors = []
    if not args.video.is_file() or args.video.stat().st_size == 0:
        errors.append(f"Missing or empty video input: {args.video}")
    else:
        try:
            info = probe(args.video, args.ffprobe)
            streams = info.get("streams", [])
            video = next((s for s in streams if s.get("codec_type") == "video"), None)
            audio = next((s for s in streams if s.get("codec_type") == "audio"), None)
            if not video:
                errors.append("intro.mp4 contains no video stream.")
            else:
                duration = float(video.get("duration") or info.get("format", {}).get("duration") or 0)
                print("Video input: {} {}x{}, {:.2f} seconds".format(
                    video.get("codec_name", "unknown"), video.get("width", "?"),
                    video.get("height", "?"), duration))
            if not audio:
                errors.append("intro.mp4 must contain an audio stream for the ATRAC3+ PSMF pipeline.")
            else:
                print("Audio input: {} {} Hz, {} channel(s)".format(
                    audio.get("codec_name", "unknown"), audio.get("sample_rate", "?"),
                    audio.get("channels", "?")))
        except (OSError, ValueError, subprocess.CalledProcessError, json.JSONDecodeError) as exc:
            errors.append(f"Could not inspect intro.mp4: {exc}")

    if not args.icon.is_file():
        errors.append(f"Missing XMB icon: {args.icon}")
    else:
        try:
            dimensions = png_dimensions(args.icon)
            if dimensions != (144, 80):
                errors.append(f"ICON0.png must be 144x80, got {dimensions[0]}x{dimensions[1]}.")
            else:
                print(f"XMB icon: 144x80 ({args.icon.stat().st_size} bytes)")
        except (OSError, ValueError, struct.error) as exc:
            errors.append(f"Could not inspect ICON0.png: {exc}")

    if errors:
        print("Input validation failed:", file=sys.stderr)
        for error in errors:
            print(" - " + error, file=sys.stderr)
        return 1
    print("All HivemindPSP input assets passed validation.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
