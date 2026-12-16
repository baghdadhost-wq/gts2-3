# Stock firmware: the seven NEWTON releases

The owner's update archive holds seven Huami releases of the GTS 2 (NEWTON_W),
from 2.22.48.01 (Nov 2020) to 4.4.1.1 (Mar 2022). Each release is four private
files in `firmware/stock/`: `.fw` (code), `.base.res`/`.res` (resources),
`.ft` (font), `.gps` (GNSS almanac). The `.fw` of the six older releases is in
`firmware/stock/history/`; the full 4.4.1.1 set is in `firmware/stock/`.

These files are Huami's.

## What a `.fw` is

Every `.fw` is the **application image only**, linked at `0x08011000`. None of
them contains the bootloader (`0x08000000`–`0x08010FFF`), so nothing here
answers whether the stock bootloader checks the application before starting it
([BOOTLOADER.md](BOOTLOADER.md)). That needs a dump of the real bootloader over
SWD, which is the owner's decision and outside this work.

## The structure is the same in all seven

Confirmed by `tools/check_image.py` and `docs/../ana` scans:

| | value | note |
|---|---|---|
| Application base | `0x08011000` | after the 68 KB bootloader |
| Vector table | file `+0x000` | passes the static vector check in all 7 |
| Magic | `0x87654321` at file `+0x200` (`0x08011200`) | right after the vectors, all 7 |
| Split word | `0x0027F000` at `+0x204` | boundary between the internal-flash part and the OCTOSPI tail — **identical in all 7** |
| Signature block | `HMFWSIGN`, 32-byte header + 64-byte signature, at the end | all 7 |

The initial stack pointer grows release to release (`0x20054D58` → `0x200613C0`)
and the reset handler barely moves (`0x08012451` → `0x0801282D`): the same code
base, recompiled and grown. Adjacent releases share ~90 % of the first 8 KB
(startup, clock and PSRAM bring-up); two years apart they share almost nothing
at the byte level, because everything is recompiled and shifts. **There is no
stable entry table to call into** — see [MERGE.md](MERGE.md).

## The `HMFWSIGN` trailer (decoded)

32 bytes after the `HMFWSIGN` label, same layout in all 7:

```
20 00            header length = 0x20 (32)
<u32>            offset of this block = image length before the signature
02 00 00 00      signature algorithm id = 2
bb pp nn mm      version, as mm.nn.pp.bb  (4.4.1.1 -> 04 04 01 01 read back)
52 00            product id 0x0052
01 01 03 00      flags / reserved (constant)
ff ff ff ff      padding
```

Then 64 bytes of signature. 64 bytes with algorithm id 2 is an elliptic-curve
signature (P-256 ECDSA `r‖s`, or Ed25519); mbedtls is linked in the app. The
install code (`[DFU TOOL]`, ~`0x080DAD00`) checks `HMFWSIGN` → product match →
SHA-256 over the image → signature verify. Without Huami's private key the
signature cannot be forged, so the wireless/phone update path is closed to a
custom image. This matches the 4.4.1.1 analysis and now holds across all seven
releases.

## Why the history helps

- It confirms our 4.4.1.1 analysis is not a one-off: base, magic, split and
  signature format are stable over two years.
- The constant `0x27F000` split and the growing SP tell us how much internal
  flash and RAM the stock app really uses — useful headroom numbers for our
  own image.
- It gives a second data point for any value we lift from the stock app
  (display, haptic, PMIC): a value that is the same in 4.3.0.1 and 4.4.1.1 is
  safer to copy than one seen once.
