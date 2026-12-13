#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Packs the application icon PNGs into one Windows .ico (PNG compressed entries)."""
import struct
import sys
from pathlib import Path

source = Path(__file__).resolve().parents[2] / "icons"
target = Path(sys.argv[1]) if len(sys.argv) > 1 else source / "signalsquirrel.ico"
sizes = [16, 24, 32, 48, 64, 128, 256]
images = [(size, (source / f"{size}-apps-com.infodatek.signalsquirrel.png").read_bytes()) for size in sizes]

header = struct.pack("<HHH", 0, 1, len(images))
offset = len(header) + 16 * len(images)
entries = b""
for size, data in images:
    # Width and height 0 mean 256.
    entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset)
    offset += len(data)
target.write_bytes(header + entries + b"".join(data for _, data in images))
