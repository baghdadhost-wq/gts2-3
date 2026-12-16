#!/usr/bin/env python3
"""Package a WebAssembly module as a GTS2-OS app (.gapp), or print the
console commands that install a package on the watch.

    gts2_app_pack.py --name Level --perms sensors app.wasm app.gapp
    gts2_app_pack.py --install SLOT app.gapp        # console lines to stdout

Package layout: firmware/os/src/sdk/sdk.h.
"""
import argparse
import struct
import sys
import zlib

PERMS = {'sensors': 1, 'settings': 2, 'battery': 4}
HEADER_SIZE = 64
MAX_WASM = 128 * 512 - HEADER_SIZE


def pack(name, version, perms, wasm):
    if wasm[:4] != b'\0asm':
        sys.exit('not a WebAssembly module')
    if len(wasm) > MAX_WASM:
        sys.exit('module too large: %d > %d bytes' % (len(wasm), MAX_WASM))
    raw_name = name.encode('utf-8')
    if len(raw_name) > 31:
        sys.exit('name longer than 31 bytes')
    hdr = b'GTS2APP1' + struct.pack('<IIII', HEADER_SIZE, perms, len(wasm), zlib.crc32(wasm) & 0xFFFFFFFF)
    hdr += raw_name.ljust(32, b'\0') + struct.pack('<II', version, 0)
    assert len(hdr) == HEADER_SIZE
    return hdr + wasm


def install_lines(slot, pkg, chunk=64):
    yield 'app install %d %d' % (slot, len(pkg))
    for i in range(0, len(pkg), chunk):
        yield 'app data ' + pkg[i:i + chunk].hex()
    yield 'app end'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('input')
    ap.add_argument('output', nargs='?')
    ap.add_argument('--name')
    ap.add_argument('--version', type=int, default=1)
    ap.add_argument('--perms', default='', help='comma list: ' + ', '.join(PERMS))
    ap.add_argument('--install', type=int, metavar='SLOT', help='print console install commands')
    a = ap.parse_args()
    if a.install is not None:
        for line in install_lines(a.install, open(a.input, 'rb').read()):
            print(line)
        return
    perms = 0
    for p in filter(None, a.perms.split(',')):
        if p not in PERMS:
            sys.exit('unknown permission ' + p)
        perms |= PERMS[p]
    if not a.name or not a.output:
        sys.exit('--name and an output file are needed')
    open(a.output, 'wb').write(pack(a.name, a.version, perms, open(a.input, 'rb').read()))
    print('%s: %d bytes, permissions %d' % (a.output, HEADER_SIZE + len(open(a.input, 'rb').read()), perms))


if __name__ == '__main__':
    main()
