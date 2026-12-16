#!/usr/bin/env python3
"""Compare the newest frame captured by the emulator's DSI model with a
reference RGB565 frame (for example one rendered on the host by
firmware/os/tests/host/render_text).

    compare_frame.py <frame dir or frame_NNNN.raw> <reference.raw> [--region x y w h]
                     [--png out.png]

Prints "pixels=<n> differ=<n> lit=<n>" and exits 1 when any pixel differs
(or when the region holds no lit pixel at all, which would make an empty
frame pass). With --png the emulator frame is also written as PNG.
"""
import argparse
import glob
import os
import struct
import sys
import zlib

W, H = 348, 442
HEADER = 8 + 9 * 4          # magic + 9 uint32 fields (Gts2Dsi.cs)


def newest_frame(path):
    if os.path.isdir(path):
        frames = sorted(glob.glob(os.path.join(path, 'frame_*.raw')))
        if not frames:
            sys.exit('no frames in ' + path)
        return frames[-1]
    return path


def read_emulator_frame(path):
    data = open(path, 'rb').read()
    if data[:8] != b'GTS2FRM1':
        sys.exit(path + ': not a GTS2FRM1 frame')
    pfcr, pitch, line_len, lines = struct.unpack_from('<4I', data, 8)
    if pfcr != 2:
        sys.exit('frame is not RGB565 (PF=%d)' % pfcr)
    pix = data[HEADER:]
    out = bytearray()
    for y in range(min(lines, H)):
        out += pix[y * pitch: y * pitch + W * 2]
    return bytes(out)


def write_png(path, rgb565):
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        for x in range(W):
            v = rgb565[(y * W + x) * 2] | (rgb565[(y * W + x) * 2 + 1] << 8)
            raw += bytes(((v >> 8) & 0xF8, (v >> 3) & 0xFC, (v << 3) & 0xF8))

    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(bytes(raw), 6)) + chunk(b'IEND', b'')
    open(path, 'wb').write(png)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('frame')
    ap.add_argument('reference')
    ap.add_argument('--region', nargs=4, type=int, default=[0, 0, W, H])
    ap.add_argument('--png')
    a = ap.parse_args()
    emu = read_emulator_frame(newest_frame(a.frame))
    ref = open(a.reference, 'rb').read()
    x0, y0, w, h = a.region
    differ = lit = 0
    for y in range(y0, y0 + h):
        for x in range(x0, x0 + w):
            i = (y * W + x) * 2
            if emu[i:i + 2] != ref[i:i + 2]:
                differ += 1
            if emu[i:i + 2] != b'\x00\x00':
                lit += 1
    if a.png:
        write_png(a.png, emu)
    print('pixels=%d differ=%d lit=%d' % (w * h, differ, lit))
    sys.exit(1 if differ or lit == 0 else 0)


if __name__ == '__main__':
    main()
