#!/usr/bin/env python3
"""Summarise the stock-firmware peripheral survey (tests/stock_firmware.robot).

    python3 tools/survey_report.py build/stock

Prints, per chip, the registers the firmware wrote (last value) and read
(with counts), the raw SPI transactions, and the firmware's own log lines
about sensors, power and haptics.
"""
import collections
import os
import re
import sys

d = sys.argv[1] if len(sys.argv) > 1 else "build/stock"
log = os.path.join(d, "gts2_survey.log")
if not os.path.exists(log):
    print("no survey log at", log)
    sys.exit(0)

wr = collections.defaultdict(dict)        # chip -> reg -> last data
wseq = collections.defaultdict(list)      # chip -> sequence of (reg,data)
rd = collections.defaultdict(collections.Counter)
last_reg = {}
spi = collections.defaultdict(collections.Counter)
w_re = re.compile(r"([\w@.]+): W reg=0x([0-9A-F]+) data=\[([0-9A-F-]*)\]")
r_re = re.compile(r"([\w@.]+): R (\d+) bytes=\[([0-9A-F-]*)\]")
s_re = re.compile(r"(SPI\d): \[([0-9A-F-]*)\]")
for line in open(log, errors="replace"):
    m = w_re.search(line)
    if m:
        chip, reg, data = m.group(1), int(m.group(2), 16), m.group(3)
        last_reg[chip] = reg
        if data:
            wr[chip][reg] = data
            if len(wseq[chip]) < 400:
                wseq[chip].append("%02X=%s" % (reg, data))
        continue
    m = r_re.search(line)
    if m:
        chip = m.group(1)
        rd[chip]["%02X x%s" % (last_reg.get(chip, -1) & 0xFF, m.group(2))] += 1
        continue
    m = s_re.search(line)
    if m:
        spi[m.group(1)][m.group(2)[:47]] += 1

for chip in sorted(set(wr) | set(rd)):
    print("== %s" % chip)
    if wr[chip]:
        print("  final writes:", " ".join("%02X=%s" % (r, v) for r, v in sorted(wr[chip].items())))
        print("  write order :", " ".join(wseq[chip][:200]))
    if rd[chip]:
        print("  reads (reg x len: count):", ", ".join("%s: %d" % kv for kv in sorted(rd[chip].items())))
for bus, c in sorted(spi.items()):
    print("== %s (%d distinct transactions)" % (bus, len(c)))
    for k, v in c.most_common(40):
        print("  %5d  %s" % (v, k))

ram = os.path.join(d, "survey_sram.bin")
if os.path.exists(ram):
    text = open(ram, "rb").read().decode("latin-1")
    pat = re.compile(r"\[[0-9.]+\]\[[^\]]{1,16}\][ -~]{3,160}")
    keys = re.compile(r"lsm6|imu|gyro|acc|gsensor|max1726|fuel|batt|vbat|soc|pmic|max14745|charg|aw86|motor|haptic|vib|lps|baro|ak0|mag|tsl|als|ppg|861|spi|sensor", re.I)
    print("== firmware log (sensor/power/haptic lines)")
    seen = set()
    for m in pat.finditer(text):
        s = m.group(0)
        if keys.search(s) and s not in seen:
            seen.add(s)
            print("  ", s)

# Bus controller messages (unknown targets, NACKs ...), deduplicated
print("== bus controller messages")
msgs = collections.Counter()
bus_re = re.compile(r"(i2c\d|spi\d)[^:]*:\s*(.*)$", re.I)
for line in open(log, errors="replace"):
    if re.search(r"\b(i2c\d|spi\d)\b", line, re.I) and not w_re.search(line) and not r_re.search(line):
        text = re.sub(r"^.*?\] ", "", line.strip())
        text = re.sub(r"0x[0-9A-F]{8}", "0x…", text)
        msgs[text[:150]] += 1
for k, v in msgs.most_common(60):
    print("  %6d  %s" % (v, k))

hook = os.path.join(d, "gts2_loghook.txt")
if os.path.exists(hook):
    print("== log-function hook (distinct calls, first 400)")
    seen = collections.OrderedDict()
    for line in open(hook, errors="replace"):
        key = line.strip()
        seen[key] = seen.get(key, 0) + 1
    for i, (k, v) in enumerate(seen.items()):
        if i >= 400:
            break
        print("  %4d  %s" % (v, k[:220]))
