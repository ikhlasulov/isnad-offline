#!/usr/bin/env python3
"""Build src/assets/app.ico from the customer-provided src/assets/app-icon.png.

The source artwork is not redrawn or restyled: transparent margins are trimmed
to the artwork bounds, it is scaled with Lanczos resampling and stored as a
multi-resolution Windows icon (16-256 px, 32-bit RGBA).
"""

from __future__ import annotations

import io
import struct
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src" / "assets" / "app-icon.png"
DST = ROOT / "src" / "assets" / "app.ico"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def encode_icon(images: list[tuple[int, Image.Image]]) -> bytes:
    entries = []
    blobs = []
    for size, image in images:
        if size >= 256:
            buffer = io.BytesIO()
            image.save(buffer, "PNG")
            blob = buffer.getvalue()
        else:
            header = struct.pack(
                "<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0
            )
            pixels = image.load()
            rows = []
            for y in range(size - 1, -1, -1):
                row = bytearray()
                for x in range(size):
                    r, g, b, a = pixels[x, y]
                    row += bytes((b, g, r, a))
                rows.append(bytes(row))
            xor = b"".join(rows)
            mask = bytes(((size + 31) // 32) * 4 * size)
            blob = header + xor + mask
        entries.append(
            (size if size < 256 else 0, size if size < 256 else 0,
             0, 0, 1, 32, len(blob))
        )
        blobs.append(blob)

    out = io.BytesIO()
    out.write(struct.pack("<HHH", 0, 1, len(entries)))
    offset = 6 + 16 * len(entries)
    for entry, blob in zip(entries, blobs):
        out.write(struct.pack("<BBBBHHII", *entry, offset))
        offset += len(blob)
    for blob in blobs:
        out.write(blob)
    return out.getvalue()


def main() -> int:
    source = Image.open(SRC).convert("RGBA")
    content = source.crop(source.getchannel("A").getbbox())
    width, height = content.size
    side = max(width, height)
    pad = round(side * 0.02)
    canvas = Image.new("RGBA", (side + 2 * pad, side + 2 * pad), (0, 0, 0, 0))
    canvas.paste(content, ((canvas.width - width) // 2,
                           (canvas.height - height) // 2), content)
    master = canvas.resize((1024, 1024), Image.LANCZOS)
    images = [(size, master.resize((size, size), Image.LANCZOS))
              for size in SIZES]
    data = encode_icon(images)
    DST.write_bytes(data)
    print(f"{DST}: {len(data)} bytes, sizes {', '.join(map(str, SIZES))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
