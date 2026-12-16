#!/usr/bin/env python3
"""Prepare everything the emulator needs to boot the STOCK firmware.

    python3 tools/prepare_stock.py            # uses firmware/stock/
    python3 tools/prepare_stock.py --zip 4.4.1.1_NEWTON_W_202203101008.zip

Produces in build/stock/:
  internal.bin, external.bin   split + Renode-patched code (split_stock_fw.py)
  emmc.img                     sparse eMMC: firmware-formatted partitions
                               (emulator/emmc/formatted.sectors.gz) plus the
                               resource files in SYSTEM:/res/
Then: renode emulator/scripts/stock.resc   or   renode-test tests/stock_firmware.robot
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def run(*args):
    print("+", " ".join(args))
    subprocess.check_call([sys.executable] + list(args), cwd=ROOT)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--fw", default="firmware/stock/NEWTON_W_4.4.1.1.fw")
    g = p.add_mutually_exclusive_group()
    g.add_argument("--zip", help="official update zip (instead of firmware/stock/)")
    g.add_argument("--res-dir", default="firmware/stock")
    p.add_argument("--out", default="build/stock")
    a = p.parse_args()

    os.makedirs(os.path.join(ROOT, a.out), exist_ok=True)
    fw = a.fw
    if a.zip:
        import zipfile
        with zipfile.ZipFile(a.zip) as z:
            z.extract("NEWTON_W_4.4.1.1.fw", os.path.join(ROOT, a.out))
        fw = os.path.join(a.out, "NEWTON_W_4.4.1.1.fw")
    run("tools/split_stock_fw.py", fw, a.out)
    blank = os.path.join(a.out, "emmc_formatted.img")
    image = os.path.join(a.out, "emmc.img")
    run("tools/emmc_image.py", "restore", "emulator/emmc/formatted.sectors.gz", blank)
    src = ["--zip", a.zip] if a.zip else ["--res-dir", a.res_dir]
    run("tools/emmc_image.py", "add", blank, image, *src)
    os.remove(os.path.join(ROOT, blank))
    run("tools/emmc_image.py", "info", image)


if __name__ == "__main__":
    main()
