#!/usr/bin/env python3
"""Generate valid PlayStation Vita LiveArea 8-bit indexed PNG placeholders and template.xml.

Vita's LiveArea shell requires 8-bit paletted (color type 3) PNGs for icon0.png,
bg.png, and startup.png. This script uses only Python stdlib (struct + zlib) to
emit clean, non-copyrighted geometric jungle-themed placeholders with zero
extracted or copyrighted game assets.
"""

import os
import struct
import zlib


def make_chunk(chunk_type: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(chunk_type + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)


def write_indexed_png(path: str, width: int, height: int, palette: list[tuple[int, int, int]], pixels: bytearray) -> None:
    assert len(pixels) == width * height
    assert 1 <= len(palette) <= 256
    os.makedirs(os.path.dirname(path), exist_ok=True)

    sig = b"\x89PNG\r\n\x1a\n"
    # IHDR: width, height, bit_depth=8, color_type=3 (indexed), compression=0, filter=0, interlace=0
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0)
    plte = bytearray()
    for r, g, b in palette:
        plte.extend((r & 0xFF, g & 0xFF, b & 0xFF))

    raw = bytearray()
    for y in range(height):
        raw.append(0)  # Filter type 0 (None)
        row_start = y * width
        raw.extend(pixels[row_start : row_start + width])

    idat = zlib.compress(bytes(raw), level=9)
    png = sig + make_chunk(b"IHDR", ihdr) + make_chunk(b"PLTE", bytes(plte)) + make_chunk(b"IDAT", idat) + make_chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def make_palette() -> list[tuple[int, int, int]]:
    # 16-color original geometric jungle/gold palette (zero game assets)
    return [
        (12, 28, 18),    # 0: deep canopy dark green
        (20, 52, 30),    # 1: canopy mid-dark
        (32, 82, 42),    # 2: leaf green
        (52, 120, 56),   # 3: sunlit green
        (82, 158, 72),   # 4: bright foliage
        (92, 54, 24),    # 5: dark wood
        (136, 82, 36),   # 6: warm wood
        (182, 118, 52),  # 7: highlight wood
        (240, 196, 44),  # 8: gold primary
        (255, 228, 96),  # 9: gold highlight
        (186, 134, 20),  # 10: gold shadow
        (236, 244, 236), # 11: crisp off-white
        (18, 42, 64),    # 12: Vita blue-slate accent
        (36, 92, 148),   # 13: Vita blue highlight
        (180, 44, 32),   # 14: crimson accent
        (8, 16, 12),     # 15: border dark
    ]


def draw_rect(buf: bytearray, w: int, h: int, x0: int, y0: int, x1: int, y1: int, c: int) -> None:
    x0 = max(0, x0)
    y0 = max(0, y0)
    x1 = min(w, x1)
    y1 = min(h, y1)
    for y in range(y0, y1):
        row = y * w
        for x in range(x0, x1):
            buf[row + x] = c


def gen_icon(path: str) -> None:
    w, h = 128, 128
    buf = bytearray(w * h)
    for y in range(h):
        band = min(4, (y * 5) // h)
        for x in range(w):
            dx = x - 64
            dy = y - 64
            r2 = dx * dx + dy * dy
            if r2 > 60 * 60:
                buf[y * w + x] = 0
            elif r2 > 54 * 54:
                buf[y * w + x] = 8
            else:
                buf[y * w + x] = band
    # Stylized wooden emblem + golden chevron
    draw_rect(buf, w, h, 34, 38, 94, 90, 5)
    draw_rect(buf, w, h, 38, 42, 90, 86, 6)
    draw_rect(buf, w, h, 38, 52, 90, 56, 7)
    draw_rect(buf, w, h, 38, 72, 90, 76, 7)
    # "V" chevron in gold
    for i in range(18):
        draw_rect(buf, w, h, 46 + i, 56 + i, 52 + i, 60 + i, 9)
        draw_rect(buf, w, h, 76 - i, 56 + i, 82 - i, 60 + i, 9)
    write_indexed_png(path, w, h, make_palette(), buf)


def gen_bg(path: str) -> None:
    w, h = 840, 500
    buf = bytearray(w * h)
    for y in range(h):
        base = 0 if y < 120 else (1 if y < 250 else (2 if y < 380 else 3))
        for x in range(w):
            stripe = 1 if ((x + y // 2) % 96) < 12 else 0
            buf[y * w + x] = min(4, base + stripe)
    # Subtle horizontal gold divider & Vita accent footer
    draw_rect(buf, w, h, 0, 420, w, 426, 8)
    draw_rect(buf, w, h, 0, 426, w, h, 12)
    draw_rect(buf, w, h, 48, 448, 220, 456, 13)
    write_indexed_png(path, w, h, make_palette(), buf)


def gen_startup(path: str) -> None:
    w, h = 280, 158
    buf = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            buf[y * w + x] = 12 if y < 120 else 15
    # Gold border + warm inner plaque
    draw_rect(buf, w, h, 8, 8, w - 8, h - 8, 8)
    draw_rect(buf, w, h, 14, 14, w - 14, h - 14, 5)
    draw_rect(buf, w, h, 20, 20, w - 20, h - 20, 6)
    # Play triangle in gold highlight
    for dy in range(-24, 25):
        span = 36 - abs(dy) * 36 // 25
        draw_rect(buf, w, h, 124, 79 + dy, 124 + max(1, span), 80 + dy, 9)
    write_indexed_png(path, w, h, make_palette(), buf)


def write_template_xml(path: str) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    xml = """<?xml version="1.0" encoding="utf-8"?>
<livearea style="a1" format-ver="01.00" content-rev="1">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <gate>
    <startup-image>startup.png</startup-image>
  </gate>
</livearea>
"""
    with open(path, "w", encoding="utf-8") as f:
        f.write(xml)


def main() -> None:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    gen_icon(os.path.join(root, "sce_sys", "icon0.png"))
    gen_bg(os.path.join(root, "sce_sys", "livearea", "contents", "bg.png"))
    gen_startup(os.path.join(root, "sce_sys", "livearea", "contents", "startup.png"))
    write_template_xml(os.path.join(root, "sce_sys", "livearea", "contents", "template.xml"))
    print("Generated Vita LiveArea assets under sce_sys/")


if __name__ == "__main__":
    main()
