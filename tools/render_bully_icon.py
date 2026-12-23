#!/usr/bin/env python3
"""Render the Bully SE PS4 package icon using only Python's standard library."""
from __future__ import annotations
import math
import struct
import sys
import zlib
from pathlib import Path

W = H = 512
pixels = bytearray(W * H * 4)

def put(x: int, y: int, color: tuple[int, int, int, int]) -> None:
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 4
        pixels[i:i+4] = bytes(color)

def polygon(points, color):
    ymin = max(0, min(y for _, y in points)); ymax = min(H - 1, max(y for _, y in points))
    for y in range(ymin, ymax + 1):
        xs = []
        for (x1, y1), (x2, y2) in zip(points, points[1:] + points[:1]):
            if y1 == y2: continue
            if min(y1, y2) <= y < max(y1, y2):
                xs.append(round(x1 + (y - y1) * (x2 - x1) / (y2 - y1)))
        xs.sort()
        for a, b in zip(xs[0::2], xs[1::2]):
            for x in range(max(0, a), min(W - 1, b) + 1): put(x, y, color)

def circle(cx, cy, r, color):
    rr = r * r
    for y in range(max(0, cy-r), min(H, cy+r+1)):
        dy = y-cy
        span = int(math.sqrt(max(0, rr-dy*dy)))
        for x in range(max(0, cx-span), min(W, cx+span+1)): put(x, y, color)

# Deep navy field with a subtle vertical gradient.
for y in range(H):
    t = y / (H - 1)
    c = (int(13+8*t), int(22+10*t), int(37+14*t), 255)
    for x in range(W): put(x, y, c)

# Medallion and double brass rim.
circle(256, 256, 231, (8, 13, 23, 255))
circle(256, 256, 222, (185, 139, 57, 255))
circle(256, 256, 214, (28, 39, 54, 255))
circle(256, 256, 204, (65, 48, 31, 255))
circle(256, 256, 198, (235, 218, 174, 255))

# School crest silhouette.
polygon([(256,92),(376,132),(365,292),(337,359),(256,421),(175,359),(147,292),(136,132)],
        (23, 34, 49, 255))
polygon([(256,105),(364,141),(354,287),(329,346),(256,405),(183,346),(158,287),(148,141)],
        (196, 151, 68, 255))
polygon([(256,119),(348,151),(339,282),(316,334),(256,385),(196,334),(173,282),(164,151)],
        (239, 226, 193, 255))

# Bull horns, ears and brow.
polygon([(213,205),(177,170),(143,157),(157,194),(184,224),(210,235)], (26,35,46,255))
polygon([(299,205),(335,170),(369,157),(355,194),(328,224),(302,235)], (26,35,46,255))
polygon([(205,204),(180,181),(160,174),(180,205),(204,222)], (191,137,54,255))
polygon([(307,204),(332,181),(352,174),(332,205),(308,222)], (191,137,54,255))
polygon([(204,220),(226,185),(256,175),(286,185),(308,220),(298,292),(276,330),(256,342),(236,330),(214,292)],
        (25, 34, 45, 255))
# Brow plates and eyes.
polygon([(211,232),(238,217),(253,231),(238,246),(214,246)], (225,188,111,255))
polygon([(301,232),(274,217),(259,231),(274,246),(298,246)], (225,188,111,255))
circle(232, 247, 8, (245, 231, 194, 255)); circle(280, 247, 8, (245, 231, 194, 255))
circle(234, 247, 3, (18, 25, 34, 255)); circle(278, 247, 3, (18, 25, 34, 255))
# Muzzle, nostrils and jaw.
polygon([(218,274),(238,258),(256,263),(274,258),(294,274),(286,311),(256,328),(226,311)],
        (190, 139, 70, 255))
polygon([(230,281),(256,274),(282,281),(276,303),(256,314),(236,303)], (225, 196, 139, 255))
circle(242, 287, 5, (35, 34, 32, 255)); circle(270, 287, 5, (35, 34, 32, 255))
polygon([(239,315),(256,321),(273,315),(267,330),(256,336),(245,330)], (27, 34, 42, 255))
# Small lower shield accent.
polygon([(220,358),(256,379),(292,358),(283,385),(256,399),(229,385)], (29, 42, 57, 255))
# PNG RGBA, filter type 0 per scanline.
raw = b"".join(b"\x00" + bytes(pixels[y*W*4:(y+1)*W*4]) for y in range(H))
def chunk(kind: bytes, data: bytes) -> bytes:
    body = kind + data
    return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", W, H, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
out = Path(sys.argv[1] if len(sys.argv) > 1 else "icon0.png")
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(png)
print(f"wrote {out} ({W}x{H})")
