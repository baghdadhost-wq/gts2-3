#!/usr/bin/env python3
"""Convert frames captured by the emulator's DSI model into PNG images.

The DSI model (emulator/peripherals/Gts2Dsi.cs) writes frame_NNNN.raw on
every display refresh: an 8-byte magic "GTS2FRM1", nine little-endian uint32
fields (pixel format, pitch, line length, lines, framebuffer address, window
h-start/h-stop/v-start/v-stop), then the framebuffer bytes as read by LTDC
layer 1.

    python3 tools/frame_to_png.py build/stock/frames            # whole folder
    python3 tools/frame_to_png.py frame_0003.raw -o screen.png  # one file

Pure Python (zlib only), no Pillow needed.
"""
import argparse
import glob
import os
import struct
import zlib

# LTDC pixel formats (L1PFCR.PF)
FORMATS = {0: ("ARGB8888", 4), 1: ("RGB888", 3), 2: ("RGB565", 2), 3: ("ARGB1555", 2),
           4: ("ARGB4444", 2), 5: ("L8", 1), 6: ("AL44", 1), 7: ("AL88", 2)}


def pixel_rgb(fmt, b, i):
    if fmt == 0:                                   # B G R A in memory
        return b[i + 2], b[i + 1], b[i]
    if fmt == 1:                                   # B G R
        return b[i + 2], b[i + 1], b[i]
    if fmt == 2:
        v = b[i] | (b[i + 1] << 8)
        return ((v >> 11) & 0x1F) * 255 // 31, ((v >> 5) & 0x3F) * 255 // 63, (v & 0x1F) * 255 // 31
    if fmt == 3:
        v = b[i] | (b[i + 1] << 8)
        return ((v >> 10) & 0x1F) * 255 // 31, ((v >> 5) & 0x1F) * 255 // 31, (v & 0x1F) * 255 // 31
    if fmt == 4:
        v = b[i] | (b[i + 1] << 8)
        return ((v >> 8) & 0xF) * 17, ((v >> 4) & 0xF) * 17, (v & 0xF) * 17
    if fmt == 5:
        return b[i], b[i], b[i]
    if fmt == 6:
        g = (b[i] & 0xF) * 17
        return g, g, g
    return b[i], b[i], b[i]                        # AL88: luminance byte


def write_png(path, width, height, rows):
    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def convert(src, dst):
    data = open(src, "rb").read()
    if data[:8] != b"GTS2FRM1":
        raise SystemExit("%s: not a GTS 2 frame" % src)
    fmt, pitch, line_len, lines, addr, h0, h1, v0, v1 = struct.unpack_from("<9I", data, 8)
    pixels = data[8 + 40:]
    name, bpp = FORMATS.get(fmt, ("?", 4))
    width = max(1, line_len // bpp)
    rows = []
    for y in range(lines):
        row = bytearray()
        base = y * pitch
        for x in range(width):
            i = base + x * bpp
            if i + bpp > len(pixels):
                row += b"\x00\x00\x00"
            else:
                row += bytes(pixel_rgb(fmt, pixels, i))
        rows.append(row)
    write_png(dst, width, lines, rows)
    print("%s -> %s  (%dx%d %s, fb 0x%08X, pitch %d)" % (src, dst, width, lines, name, addr, pitch))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("input", help="frame_NNNN.raw or a directory of them")
    p.add_argument("-o", "--output", help="output PNG (single file only)")
    a = p.parse_args()
    if os.path.isdir(a.input):
        for f in sorted(glob.glob(os.path.join(a.input, "frame_*.raw"))):
            convert(f, f[:-4] + ".png")
    else:
        convert(a.input, a.output or a.input[:-4] + ".png")


if __name__ == "__main__":
    main()
