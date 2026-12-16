# Merging GTS2-OS with the stock platform

Goal, in the owner's words: keep the stock bootloader and the stock drivers,
and replace only chosen parts with our own. This note says what that can and
cannot mean, which parts are dangerous, and what is still unknown.

## 1. What "keep the stock bootloader and drivers" really means

**Bootloader — kept, untouched.** Our design already runs GTS2-OS as an
application at `0x08011000`, after the stock 68 KB bootloader. We do not write,
replace or dump the bootloader here. It keeps doing the PSRAM / clock / power
bring-up before our code runs. This is the safe path and nothing about it
changes.

**Drivers — reused as data, not as code.** The stock drivers are not a library
with a stable entry table. [STOCK_FW_HISTORY.md](STOCK_FW_HISTORY.md) shows the
app is recompiled every release and everything shifts; two releases a few
months apart already share almost no byte offsets. So "call the stock driver"
is not possible without pinning to one build and jumping into undocumented
addresses — fragile and unsafe. What we do instead, and have been doing:

- lift the **configuration** the stock driver writes (register values, init
  sequences, timings) and write it from our own small driver. Done for the
  display (`panel_gts2.h`), haptic (AW86225 sequences), and PMIC/fuel-gauge
  IDs. A value seen in two releases is safer to copy than one seen once.
- keep our driver's behaviour matched to the datasheet, and test it on the
  model.

This gives the same effect as "keeping the stock driver" (identical hardware
setup) without betting on build-specific code addresses.

## 2. The dangerous parts (do not erase or overwrite)

These are the regions where a wrong write bricks the watch or destroys data
that cannot be recreated. They are the reason nothing here is attempted on a
real watch.

| Region | Why it is dangerous |
|--------|---------------------|
| **Bootloader** `0x08000000`–`0x08010FFF` | Not in any `.fw`. If erased, the watch has no way to start and no way to re-flash itself. Only an SWD write of a real dump could restore it, and we do not have one. |
| **Option bytes** (RDP, write-protect, DBANK, BOR) | Changing the read-protection level can trigger a **full mass erase** of internal flash — taking the bootloader and the data below with it. The watch's current RDP level is unknown. |
| **Factory data**: Bluetooth/Wi-Fi MAC, calibration, serial | Per-device, written at the factory, **not in any firmware file**. If erased it cannot be regenerated. Its exact location on this device is unknown and must be read and backed up before anything else. |
| **PMIC / charger config** (MAX14745) | Wrong charge-voltage or current settings can damage the battery. We only ever read these; the stock write order is not reverse-engineered, so we do not write them. |
| **eMMC factory partitions** (SYSTEM/CACHE/DATA, resources) | Hold the stock resources and user data. Our OS uses only a region in the last part of the eMMC; it does not touch these. |
| **GNSS almanac** (`.gps`) | Not safety-critical, but lost data means a slow first GPS fix until it re-downloads. |

## 3. The one blocking unknown

**Does the stock bootloader verify the application before starting it?**
If it requires Huami's signature on whatever sits at `0x08011000`, it will
refuse our OS, and the only remaining path is SWD — which itself depends on the
RDP level and on physical test-point access. None of the seven firmware files
answers this, because none contains the bootloader. The only way to know is to
read the bootloader off a watch over SWD and study it. That is a hardware step,
the owner's decision, and deliberately **not** part of this project's work.

Until that is known, a realistic order of safe work is:

1. Keep building and testing GTS2-OS on the model (where we are now).
2. On a **spare/sacrificial** watch, not the daily one: connect SWD, read the
   RDP level, and make a **full backup** (bootloader, option bytes, factory
   data, OCTOSPI, eMMC) before writing anything.
3. Study the bootloader dump to answer section 3.
4. Only then decide whether our OS can be installed, and how.

Steps 2–4 are the owner's to take on hardware. This repository does not perform
them and does not include SWD/RDP bypass procedures.

## 4. What this repo already provides for a merge

- GTS2-OS linked at `0x08011000` with a header the stock split (`0x27F000`)
  and image layout are compatible with ([update_format.h](../firmware/common/update_format.h)).
- Our own signed-update path (loader at `0x08011000`, OS at `0x08021000`) for
  updating **our** OS once it is installed, independent of Huami's signature
  ([UPDATE.md](UPDATE.md)).
- Stock configuration already lifted for display, haptic and power.
- The emulator boots the stock app from `0x08011000` as a reference, so our
  changes can be compared against stock behaviour.
