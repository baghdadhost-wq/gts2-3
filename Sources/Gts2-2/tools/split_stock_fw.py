#!/usr/bin/env python3
"""Split the stock NEWTON .fw into its two load regions.

Layout recovered from the image (docs/HARDWARE.md, section 3):
  * file[0 : 0x1ED000]   -> application, linked at 0x08011000 (internal flash;
                            0x08000000-0x08010FFF holds a bootloader that is
                            NOT part of the .fw)
  * file[0x1ED000 : end] -> code executed from address 0x00000000, i.e. the
                            OCTOSPI1 flash remapped to 0x0 via SYSCFG_MEMRMP
                            (located by the 524-entry veneer table at 0x208)

    python3 tools/split_stock_fw.py firmware/stock/NEWTON_W_4.4.1.1.fw build/stock
"""
import argparse
import os
import struct


def patch_emulator_quirks(blob):
    """Rewrite instructions that Renode's CPU core rejects but silicon runs.

    `mov.w Rd, sp` (T3 encoding EA4F 0x0d0D) is valid ARMv7-M, but Renode
    1.16 raises UNDEFINSTR on it. Replace it with the equivalent 16-bit
    `mov Rd, sp` + `nop`. This affects the emulator copies only; the
    original .fw is never modified.
    """
    data = bytearray(blob)
    count = 0
    for o in range(0, len(data) - 4, 2):
        if struct.unpack_from("<H", data, o)[0] != 0xEA4F:
            continue
        hw2 = struct.unpack_from("<H", data, o + 2)[0]
        if hw2 & 0xF0FF != 0x000D:
            continue
        rd = (hw2 >> 8) & 0xF
        mov16 = 0x4600 | ((rd >> 3) << 7) | (13 << 3) | (rd & 7)
        struct.pack_into("<HH", data, o, mov16, 0xBF00)
        count += 1
    return bytes(data), count


def main():
    p = argparse.ArgumentParser()
    p.add_argument("firmware")
    p.add_argument("outdir")
    p.add_argument("--split", type=lambda s: int(s, 0), default=0x1ED000)
    p.add_argument("--no-patch", action="store_true",
                   help="do not apply the Renode instruction workarounds")
    args = p.parse_args()

    data = open(args.firmware, "rb").read()
    os.makedirs(args.outdir, exist_ok=True)
    parts = {"internal.bin": data[:args.split], "external.bin": data[args.split:]}
    if not args.no_patch:
        for name in parts:
            parts[name], n = patch_emulator_quirks(parts[name])
            print("%s: patched %d 'mov.w Rd, sp' instructions for Renode" % (name, n))
    for name, blob in parts.items():
        with open(os.path.join(args.outdir, name), "wb") as f:
            f.write(blob)
    print("internal.bin: %d bytes -> 0x08011000" % len(parts["internal.bin"]))
    print("external.bin: %d bytes -> 0x00000000 (OCTOSPI1 remap) and 0x90000000" % len(parts["external.bin"]))


if __name__ == "__main__":
    main()
