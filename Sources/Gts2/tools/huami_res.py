#!/usr/bin/env python3
"""Decompress Huami (Amazfit GTS 2 / NEWTON) resource packages.

The NEWTON_W_*.res files in the update package are a chain of QuickLZ
blocks, exactly what the stock firmware's DFU tool (bx_dfu_decompress_file,
around 0x080D9600) expects:

    repeat:
        9-byte QuickLZ header: flags (0x4F = compressed, long header,
            level 3), u32 compressed size (header included),
            u32 decompressed size (0x1000 for every block)
        compressed data
    tail: the last bytes (less than one block) are stored uncompressed

The decompressed file is what the watch keeps in SYSTEM:/res/ (it starts
with the "NERES" magic). Fonts (.ft, "NEZK") are not compressed.

Usage:
    huami_res.py unpack IN OUT        decompress a package file
    huami_res.py info IN              show block statistics
"""
import argparse
import struct
import sys

BLOCK = 0x1000
BITLUT = (4, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0)


def qlz_size_decompressed(src, pos=0):
    if src[pos] & 2:
        return struct.unpack_from("<I", src, pos + 5)[0]
    return src[pos + 2]


def qlz_size_compressed(src, pos=0):
    if src[pos] & 2:
        return struct.unpack_from("<I", src, pos + 1)[0]
    return src[pos + 1]


def qlz_decompress(src, pos=0):
    """QuickLZ 1.5.x level 3 decompressor (one block)."""
    flags = src[pos]
    level = (flags >> 2) & 3
    header = 9 if flags & 2 else 3
    size = qlz_size_decompressed(src, pos)
    if not flags & 1:                                     # stored
        return bytes(src[pos + header:pos + header + size])
    if level != 3:
        raise ValueError("QuickLZ level %d not supported" % level)
    dst = bytearray()
    s = pos + header
    last = size - 1
    last_matchstart = last - 6 - 4                        # UNCONDITIONAL_MATCHLEN, UNCOMPRESSED_END
    cword = 1
    while True:
        if cword == 1:
            cword = struct.unpack_from("<I", src, s)[0] | 0x80000000
            s += 4
        fetch = int.from_bytes(src[s:s + 4].ljust(4, b"\0"), "little")
        if cword & 1:
            cword >>= 1
            if fetch & 3 == 0:
                offset = (fetch & 0xFF) >> 2
                matchlen = 3
                s += 1
            elif fetch & 2 == 0:
                offset = (fetch & 0xFFFF) >> 2
                matchlen = 3
                s += 2
            elif fetch & 1 == 0:
                offset = (fetch & 0xFFFF) >> 6
                matchlen = ((fetch >> 2) & 15) + 3
                s += 2
            elif fetch & 127 != 3:
                offset = (fetch >> 7) & 0x1FFFF
                matchlen = ((fetch >> 2) & 0x1F) + 2
                s += 3
            else:
                offset = fetch >> 15
                matchlen = ((fetch >> 7) & 255) + 3
                s += 4
            start = len(dst) - offset
            if start < 0:
                raise ValueError("bad match offset")
            for i in range(matchlen):
                dst.append(dst[start + i])
        else:
            if len(dst) < last_matchstart:
                n = BITLUT[cword & 0xF]
                dst += src[s:s + n]
                cword >>= n
                s += n
            else:
                while len(dst) <= last:
                    if cword == 1:
                        s += 4
                        cword = 0x80000000
                    dst.append(src[s])
                    s += 1
                    cword >>= 1
                return bytes(dst)
        if len(dst) > last:
            return bytes(dst[:size])


def unpack(data):
    """Decompress a whole package; returns (bytes, blocks, tail_length)."""
    out = bytearray()
    pos = 0
    blocks = 0
    while len(data) - pos > 9:
        flags = data[pos]
        csize, usize = struct.unpack_from("<II", data, pos + 1)
        if flags & 0xF0 != 0x40 or not 9 <= csize <= 2 * BLOCK or usize != BLOCK:
            break
        out += qlz_decompress(data, pos)
        pos += csize
        blocks += 1
    tail = len(data) - pos
    out += data[pos:]
    return bytes(out), blocks, tail


def is_package(data):
    return len(data) > 9 and data[0] & 0xF0 == 0x40 and \
        struct.unpack_from("<I", data, 5)[0] == BLOCK


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("unpack"); s.add_argument("input"); s.add_argument("output")
    s = sub.add_parser("info"); s.add_argument("input")
    a = p.parse_args()
    data = open(a.input, "rb").read()
    out, blocks, tail = unpack(data)
    print("%s: %d bytes, %d QuickLZ blocks, %d-byte stored tail -> %d bytes, magic %r"
          % (a.input, len(data), blocks, tail, len(out), out[:5]))
    if a.cmd == "unpack":
        open(a.output, "wb").write(out)
        print("written", a.output)


if __name__ == "__main__":
    sys.exit(main())
