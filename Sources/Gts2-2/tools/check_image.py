#!/usr/bin/env python3
"""Static checks on a GTS 2 firmware image (.bin linked at 0x08000000).

Exit code 0 = all hard checks passed, 1 = a hard check failed.
Runs without Renode or any toolchain:

    python3 tools/check_image.py path/to/firmware.bin [--base 0x08011000]

--base is the address the first byte of the image is linked at
(default 0x08000000; the stock NEWTON application uses 0x08011000).
"""
import struct
import sys

FLASH_BASE = 0x08000000
FLASH_SIZE = 0x200000            # 2 MB internal
OSPI_BASE = 0x90000000
OSPI_SIZE = 0x1000000            # 16 MB window
SRAM_BASE = 0x20000000
SRAM_SIZE = 0xA0000              # 640 KB
NUM_SYSTEM = 16
NUM_IRQ = 95

NAMES = ["Initial SP", "Reset", "NMI", "HardFault", "MemManage", "BusFault",
         "UsageFault", None, None, None, None, "SVCall", "DebugMon", None,
         "PendSV", "SysTick"]


REMAP_SIZE = 0x400000             # 0x0 alias (OCTOSPI1 via SYSCFG_MEMRMP)


def in_code(addr):
    a = addr & ~1
    return (FLASH_BASE <= a < FLASH_BASE + FLASH_SIZE) or (OSPI_BASE <= a < OSPI_BASE + OSPI_SIZE) \
        or (0 < a < REMAP_SIZE)


def main(path, base=FLASH_BASE):
    data = open(path, "rb").read()
    errors, warnings = [], []

    if len(data) < (NUM_SYSTEM + NUM_IRQ) * 4:
        print("FAIL image too small to hold a vector table")
        return 1

    vec = struct.unpack_from("<%dI" % (NUM_SYSTEM + NUM_IRQ), data, 0)

    sp = vec[0]
    if not (SRAM_BASE < sp <= SRAM_BASE + SRAM_SIZE):
        errors.append("initial SP 0x%08X is outside SRAM 0x%08X-0x%08X" % (sp, SRAM_BASE, SRAM_BASE + SRAM_SIZE))
    elif sp % 8:
        warnings.append("initial SP 0x%08X is not 8-byte aligned (AAPCS)" % sp)

    for i in (1, 2, 3, 4, 5, 6):
        v = vec[i]
        if v == 0:
            errors.append("%s vector is 0" % NAMES[i])
        elif not in_code(v):
            errors.append("%s vector 0x%08X is outside flash/OCTOSPI" % (NAMES[i], v))
        elif not v & 1:
            errors.append("%s vector 0x%08X lacks the Thumb bit" % (NAMES[i], v))

    bad_irq = [i - NUM_SYSTEM for i in range(NUM_SYSTEM, NUM_SYSTEM + NUM_IRQ)
               if vec[i] and (not in_code(vec[i]) or not vec[i] & 1)]
    if bad_irq:
        warnings.append("%d IRQ vectors look invalid (first IRQ%d = 0x%08X)"
                        % (len(bad_irq), bad_irq[0], vec[bad_irq[0] + NUM_SYSTEM]))

    reset = vec[1] & ~1
    if not (base <= reset < base + len(data)):
        errors.append("Reset handler 0x%08X is outside the image (0x%08X-0x%08X); wrong --base?"
                      % (vec[1], base, base + len(data)))

    if base + len(data) > FLASH_BASE + FLASH_SIZE:
        warnings.append("image is %d bytes (> 2 MB internal flash): the excess must live in "
                        "external OCTOSPI flash and needs a loader" % len(data))

    print("image      : %s (%d bytes, base 0x%08X)" % (path, len(data), base))
    print("initial SP : 0x%08X" % sp)
    for i in range(1, NUM_SYSTEM):
        if NAMES[i]:
            print("%-11s: 0x%08X" % (NAMES[i], vec[i]))
    for w in warnings:
        print("WARN %s" % w)
    for e in errors:
        print("FAIL %s" % e)
    print("RESULT: %s" % ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    args = sys.argv[1:]
    base = FLASH_BASE
    if "--base" in args:
        i = args.index("--base")
        base = int(args[i + 1], 0)
        del args[i:i + 2]
    if len(args) != 1:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(args[0], base))
