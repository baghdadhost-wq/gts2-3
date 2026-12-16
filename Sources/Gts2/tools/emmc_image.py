#!/usr/bin/env python3
"""Build / inspect the GTS 2 eMMC image used by the emulator.

The stock firmware formats a blank eMMC itself (f_mkfs), producing an MBR at
LBA 36864 with three FAT partitions. FatFs volume names come from the
firmware's VolumeStr table {"SYSTEM", "CACHE", "DATA"}:

    partition 1  FAT16  ~598 MB   SYSTEM:   (resources: /res/...)
    partition 2  FAT16  ~177 MB   CACHE:
    partition 3  FAT32  ~2.9 GB   DATA:     (music, user data)

Typical flow:
  1. let the stock firmware format a blank eMMC in Renode, then
     `sysbus.sdmmc1 SaveImage @build/emmc_formatted.img`
  2. python3 tools/emmc_image.py add build/emmc_formatted.img build/emmc.img \\
         --zip 4.4.1.1_NEWTON_W_202203101008.zip
  3. `sysbus.sdmmc1 LoadImage @build/emmc.img` before starting the firmware

Commands:
  snapshot IMAGE OUT.gz            keep only non-zero sectors (small file)
  restore  SNAP.gz OUT             rebuild the full-size sparse image
  info  IMAGE                      list partitions and SYSTEM:/res
  add   IN OUT --zip ZIP           copy IN to OUT (sparse) and add the
                                   resource files from the update zip
  put   IMAGE VOLUME PATH FILE     add one file (e.g. SYSTEM /res/x.bin f)

Only FAT16 volumes are written (SYSTEM: and CACHE:); 8.3 names only.
"""
import argparse
import os as _os
import sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import gzip
import os
import shutil
import struct
import subprocess
import sys
import time
import zipfile

MBR_LBA = 36864
VOLUMES = {"SYSTEM": 0, "CACHE": 1, "DATA": 2}

# update-zip member -> SYSTEM: path
RESOURCE_MAP = [
    ("NEWTON_W_22.base.res", "/res/base_res.bin"),
    ("NEWTON_W_58.res", "/res/inc_res.bin"),
    ("NEWTON_W_22.ft", "/res/font.bin"),
]


class Image:
    def __init__(self, path, writable=False):
        self.f = open(path, "r+b" if writable else "rb")

    def read(self, lba, count=1):
        self.f.seek(lba * 512)
        return self.f.read(512 * count)

    def write(self, lba, data):
        self.f.seek(lba * 512)
        self.f.write(data)

    def partitions(self):
        mbr = self.read(MBR_LBA)
        if mbr[510:512] != b"\x55\xaa":
            raise SystemExit("no partition table at LBA %d (is the image formatted?)" % MBR_LBA)
        parts = []
        for i in range(4):
            e = mbr[446 + 16 * i:462 + 16 * i]
            ptype = e[4]
            rel, count = struct.unpack_from("<II", e, 8)
            if ptype:
                parts.append((ptype, MBR_LBA + rel, count))
        return parts


class Fat16:
    def __init__(self, img, start):
        self.img, self.start = img, start
        b = img.read(start)
        (self.bps, self.spc, self.res, self.nfat, self.rootent, tot16, _media,
         self.fatsz) = struct.unpack_from("<HBHBHHBH", b, 11)
        tot32 = struct.unpack_from("<I", b, 32)[0]
        if self.fatsz == 0 or self.bps != 512:
            raise SystemExit("volume at LBA %d is not FAT16/512" % start)
        self.total = tot16 or tot32
        self.fat_lba = start + self.res
        self.root_lba = self.fat_lba + self.nfat * self.fatsz
        self.root_sectors = (self.rootent * 32 + 511) // 512
        self.data_lba = self.root_lba + self.root_sectors
        self.clusters = (self.total - (self.data_lba - start)) // self.spc
        self.fat = bytearray(img.read(self.fat_lba, self.fatsz))
        self.csize = self.spc * 512

    # ---- FAT
    def get(self, c):
        return struct.unpack_from("<H", self.fat, 2 * c)[0]

    def set(self, c, v):
        struct.pack_into("<H", self.fat, 2 * c, v)

    def alloc(self, n):
        out, c = [], 2
        while len(out) < n:
            if c >= self.clusters + 2:
                raise SystemExit("volume full")
            if self.get(c) == 0:
                out.append(c)
            c += 1
        for a, b in zip(out, out[1:]):
            self.set(a, b)
        self.set(out[-1], 0xFFFF)
        return out

    def chain(self, c):
        out = []
        while 2 <= c < 0xFFF8:
            out.append(c)
            c = self.get(c)
        return out

    def flush(self):
        for k in range(self.nfat):
            self.img.write(self.fat_lba + k * self.fatsz, bytes(self.fat))

    def clus_lba(self, c):
        return self.data_lba + (c - 2) * self.spc

    # ---- directories (dir = None means root)
    def dir_sectors(self, dirclus):
        if dirclus is None:
            return list(range(self.root_lba, self.root_lba + self.root_sectors))
        return [self.clus_lba(c) + i for c in self.chain(dirclus) for i in range(self.spc)]

    def entries(self, dirclus):
        for lba in self.dir_sectors(dirclus):
            sec = self.img.read(lba)
            for i in range(16):
                yield lba, i, sec[32 * i:32 * i + 32]

    @staticmethod
    def sfn(name):
        base, _, ext = name.upper().partition(".")
        if not (1 <= len(base) <= 8 and len(ext) <= 3):
            raise SystemExit("name %r is not 8.3" % name)
        return (base.ljust(8) + ext.ljust(3)).encode("ascii")

    def find(self, dirclus, name):
        key = self.sfn(name)
        for _lba, _i, e in self.entries(dirclus):
            if e[0] == 0:
                return None
            if e[0] != 0xE5 and e[11] != 0x0F and e[:11] == key:
                return e
        return None

    def free_slot(self, dirclus):
        for lba, i, e in self.entries(dirclus):
            if e[0] in (0, 0xE5):
                return lba, i
        if dirclus is None:
            raise SystemExit("root directory full")
        last = self.chain(dirclus)[-1]
        new = self.alloc(1)[0]
        self.set(last, new)
        self.img.write(self.clus_lba(new), b"\0" * self.csize)
        return self.clus_lba(new), 0

    @staticmethod
    def stamp():
        t = time.localtime()
        dt = ((t.tm_year - 1980) << 9) | (t.tm_mon << 5) | t.tm_mday
        tm = (t.tm_hour << 11) | (t.tm_min << 5) | (t.tm_sec // 2)
        return tm, dt

    def make_entry(self, raw_name, attr, clus, size):
        tm, dt = self.stamp()
        return struct.pack("<11sBBBHHHHHHHI", raw_name, attr, 0, 0, tm, dt, dt, 0, tm, dt, clus, size)

    def write_entry(self, dirclus, entry):
        lba, i = self.free_slot(dirclus)
        sec = bytearray(self.img.read(lba))
        sec[32 * i:32 * i + 32] = entry
        self.img.write(lba, bytes(sec))

    def mkdir(self, parent, name):
        e = self.find(parent, name)
        if e is not None:
            if not e[11] & 0x10:
                raise SystemExit("%s exists and is not a directory" % name)
            return struct.unpack_from("<H", e, 26)[0]
        c = self.alloc(1)[0]
        blk = bytearray(self.csize)
        blk[0:32] = self.make_entry(b".          ", 0x10, c, 0)
        blk[32:64] = self.make_entry(b"..         ", 0x10, parent or 0, 0)
        self.img.write(self.clus_lba(c), bytes(blk))
        self.write_entry(parent, self.make_entry(self.sfn(name), 0x10, c, 0))
        return c

    def put(self, path, data):
        parts = [p for p in path.strip("/").split("/") if p]
        d = None
        for p in parts[:-1]:
            d = self.mkdir(d, p)
        if self.find(d, parts[-1]) is not None:
            raise SystemExit("%s already exists" % path)
        n = max(1, (len(data) + self.csize - 1) // self.csize)
        chain = self.alloc(n)
        for k, c in enumerate(chain):
            chunk = data[k * self.csize:(k + 1) * self.csize]
            self.img.write(self.clus_lba(c), chunk.ljust(self.csize, b"\0"))
        self.write_entry(d, self.make_entry(self.sfn(parts[-1]), 0x20, chain[0], len(data)))

    def listdir(self, dirclus):
        out = []
        for _lba, _i, e in self.entries(dirclus):
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] == 0x0F or e[0] == ord("."):
                continue
            name = e[:8].decode("ascii", "replace").rstrip()
            ext = e[8:11].decode("ascii", "replace").rstrip()
            out.append(((name + "." + ext) if ext else name, e[11],
                        struct.unpack_from("<H", e, 26)[0], struct.unpack_from("<I", e, 28)[0]))
        return out


def volume(img, name):
    parts = img.partitions()
    idx = VOLUMES[name]
    return Fat16(img, parts[idx][1])


def cmd_info(a):
    img = Image(a.image)
    for i, (t, lba, n) in enumerate(img.partitions()):
        print("partition %d: type 0x%02X  LBA %d  %d MB" % (i + 1, t, lba, n // 2048))
    v = volume(img, "SYSTEM")
    print("SYSTEM:/ ->", [x[0] for x in v.listdir(None)])
    res = v.find(None, "res")
    if res is not None:
        for name, attr, _c, size in v.listdir(struct.unpack_from("<H", res, 26)[0]):
            print("  SYSTEM:/res/%-12s %s %d" % (name, "DIR" if attr & 0x10 else "   ", size))


RESOURCE_MAGICS = (b"NERES", b"HMRES", b"NEZK", b"HMZK")
INSTALLED_MARK = b"\xe8\x09\x1a\xd7"


def installed_form(data):
    """Return the resource as the watch stores it in SYSTEM:/res/.

    The .res files in the update package are chains of QuickLZ blocks
    (see tools/huami_res.py); the watch's DFU tool decompresses them, and
    the firmware later reads data offsets inside the decompressed file
    (e.g. the LANGUAGE/DIAL/FTCACHE/INCFONT sub-packages of inc_res).

    After the magic and version byte the file has four 0xFF bytes. The
    watch replaces them with INSTALLED_MARK once the resource is verified,
    and is_resouce_match() only accepts regions carrying that mark (checked
    in the stock firmware at 0x0815F164 / 0x0815F1D6 / 0x0815EBBA). Fonts
    (.ft, "NEZK") are stored uncompressed and only get the mark.
    """
    import huami_res
    if huami_res.is_package(data):
        data = huami_res.unpack(data)[0]
    for magic in RESOURCE_MAGICS:
        if data.startswith(magic):
            data = bytearray(data)
            mark = len(magic) + 1                 # after magic + version
            if data[mark:mark + 4] in (b"\xff\xff\xff\xff", INSTALLED_MARK):
                data[mark:mark + 4] = INSTALLED_MARK
            return bytes(data)
    raise ValueError("unknown resource format: %r" % data[:16])


def cmd_add(a):
    if os.path.abspath(a.input) != os.path.abspath(a.output):
        subprocess.check_call(["cp", "--sparse=always", a.input, a.output])
    img = Image(a.output, writable=True)
    v = volume(img, "SYSTEM")
    z = zipfile.ZipFile(a.zip) if a.zip else None
    for member, path in RESOURCE_MAP:
        if z is not None:
            data = z.read(member)
        else:
            data = open(os.path.join(a.res_dir, member), "rb").read()
        data = installed_form(data)
        existing = v.find(v.mkdir(None, "res"), os.path.basename(path))
        if existing is not None:
            print("SYSTEM:%s already present, skipped" % path)
            continue
        v.put(path, data)
        print("SYSTEM:%s <- %s (%d bytes)" % (path, member, len(data)))
    v.flush()


CAPACITY_BYTES = 3728 * 1024 * 1024   # must match capacityMegabytes in the .repl


def cmd_snapshot(a):
    """Store every non-zero sector of a (sparse) image as gzip records."""
    fd = os.open(a.image, os.O_RDONLY)
    size = os.fstat(fd).st_size
    count = 0
    with gzip.open(a.output, "wb", compresslevel=9) as out:
        pos = 0
        while pos < size:
            try:
                start = os.lseek(fd, pos, os.SEEK_DATA)
            except OSError:
                break
            end = os.lseek(fd, start, os.SEEK_HOLE)
            os.lseek(fd, start, os.SEEK_SET)
            for off in range(start, end, 512):
                sec = os.read(fd, 512)
                if sec.strip(b"\0"):
                    out.write(struct.pack("<I", off // 512) + sec)
                    count += 1
            pos = end
    print("%d sectors -> %s (%d bytes)" % (count, a.output, os.path.getsize(a.output)))


def cmd_restore(a):
    """Recreate a sparse image of the full eMMC size from a snapshot."""
    with open(a.output, "wb") as f:
        f.truncate(CAPACITY_BYTES)
        count = 0
        with gzip.open(a.snapshot, "rb") as src:
            while True:
                rec = src.read(516)
                if len(rec) < 516:
                    break
                lba = struct.unpack_from("<I", rec)[0]
                f.seek(lba * 512)
                f.write(rec[4:])
                count += 1
    print("%d sectors restored -> %s" % (count, a.output))


def cmd_put(a):
    img = Image(a.image, writable=True)
    v = volume(img, a.volume)
    v.put(a.path, open(a.file, "rb").read())
    v.flush()
    print("%s:%s written" % (a.volume, a.path))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("info"); s.add_argument("image"); s.set_defaults(fn=cmd_info)
    s = sub.add_parser("add"); s.add_argument("input"); s.add_argument("output")
    g = s.add_mutually_exclusive_group(required=True)
    g.add_argument("--zip", help="official update zip")
    g.add_argument("--res-dir", help="directory with NEWTON_W_*.res / .ft")
    s.set_defaults(fn=cmd_add)
    s = sub.add_parser("snapshot"); s.add_argument("image"); s.add_argument("output")
    s.set_defaults(fn=cmd_snapshot)
    s = sub.add_parser("restore"); s.add_argument("snapshot"); s.add_argument("output")
    s.set_defaults(fn=cmd_restore)
    s = sub.add_parser("put"); s.add_argument("image"); s.add_argument("volume", choices=list(VOLUMES))
    s.add_argument("path"); s.add_argument("file"); s.set_defaults(fn=cmd_put)
    a = p.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
