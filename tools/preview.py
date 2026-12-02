#!/usr/bin/env python3
"""Render the actual demo UI on the host and export three PNG previews (stdlib only)."""
import argparse
import struct
import subprocess
import sys
import zlib
from common import BUILD, ROOT


def export_previews():
    destination = ROOT / "docs/images"
    destination.mkdir(parents=True, exist_ok=True)
    for name in ("overview", "playground", "appearance"):
        header, dimensions, maximum, pixels = (BUILD / f"preview/{name}.ppm").read_bytes().split(b"\n", 3)
        if header != b"P6" or maximum != b"255":
            raise RuntimeError("Expected an RGB PPM preview")
        width, height = map(int, dimensions.split())
        if len(pixels) != width * height * 3:
            raise RuntimeError("Truncated preview")
        def chunk(kind, payload):
            return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload) & 0xffffffff)
        rows = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))
        png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        png += chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
        (destination / f"{name}.png").write_bytes(png)
        print(f"Preview: docs/images/{name}.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--distribution", help="WSL distribution on Windows")
    args = parser.parse_args()
    command = [sys.executable, str(ROOT / "tools/test.py"), "--suite", "ui"]
    if args.distribution:
        command += ["--distribution", args.distribution]
    subprocess.run(command, check=True)
    export_previews()


if __name__ == "__main__":
    main()
