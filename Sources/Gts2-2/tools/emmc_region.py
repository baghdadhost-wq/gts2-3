#!/usr/bin/env python3
"""Read and write the GTS2-OS region of an emulator eMMC image (sparse raw
file used by `sysbus.sdmmc1 LoadImage/SaveImage`). For tests and tools.

    emmc_region.py put IMAGE SECTOR FILE      write FILE at region sector SECTOR
    emmc_region.py get IMAGE SECTOR COUNT OUT
    emmc_region.py corrupt IMAGE SECTOR OFFSET [LEN]   flip bytes (simulates damage)

SECTOR is relative to the region base (firmware/os/src/storage.h): the
region is the last 128 MB of the device. Slots: staging 2048, backup 10240,
journal 24/25 (firmware/common/update_format.h). The image file is created
(sparse) if it does not exist yet.
"""
import os
import sys

CAPACITY_MB = 3728                       # emulator/platform/stm32l4r9.repl, sdmmc1
SECTORS = CAPACITY_MB * 1024 * 1024 // 512
REGION_BASE = SECTORS - 262144


def open_image(path):
    if not os.path.exists(path):
        with open(path, 'wb') as f:
            f.truncate(SECTORS * 512)
    return open(path, 'r+b')


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    cmd, path, sector = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
    off = (REGION_BASE + sector) * 512
    f = open_image(path)
    if cmd == 'put':
        data = open(sys.argv[4], 'rb').read()
        f.seek(off)
        f.write(data)
        print('wrote %d bytes at region sector %d (LBA %d)' % (len(data), sector, REGION_BASE + sector))
    elif cmd == 'get':
        f.seek(off)
        open(sys.argv[5], 'wb').write(f.read(int(sys.argv[4], 0) * 512))
    elif cmd == 'corrupt':
        pos = off + int(sys.argv[4], 0)
        n = int(sys.argv[5], 0) if len(sys.argv) > 5 else 16
        f.seek(pos)
        b = bytearray(f.read(n))
        f.seek(pos)
        f.write(bytes(x ^ 0xFF for x in b))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
