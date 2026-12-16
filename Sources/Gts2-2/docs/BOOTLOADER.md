# Bootloader, update signature and running your own firmware

Findings from the stock firmware `NEWTON_W_4.4.1.1.fw`. Nothing here has
been tried on a real watch yet.

## Flash layout

| Range | Content | In the `.fw` file? |
|---|---|---|
| 0x08000000–0x08010FFF (68 KB) | stock bootloader | **no** |
| 0x08011000– | application: vector table, then at offset 0x200 the word `0x87654321` and a length word (`0x0027F000` in 4.4.1.1) | yes (file 0x000000–0x1ECFFF) |
| external flash, executed at 0x0 after remap | second part of the application | yes (file 0x1ED000–0x40087F) |

The bootloader is the only code that sets up the FMC (PSRAM); the
application never writes the FMC registers. It most likely also sets the
PMIC rails and the initial clocks. See [DRIVERS.md](DRIVERS.md).

## The update file is signed

The last 96 bytes of the `.fw` file are a signature block:

```
0x400880  "HMFWSIGN"                     magic
0x400888  20 00 80 08 40 00 02 00 ...    header fields (32 bytes total)
0x4008A0  64 bytes                       signature
```

The application's DFU tool (the code that receives updates over Bluetooth
from the phone app; its messages start with `[DFU TOOL]`, around
0x080DAD00) does the following before it installs an update:

1. looks for the `HMFWSIGN` head (`no signature head` otherwise);
2. checks the head format and that the product ID matches (`pnp not match
   ours`);
3. computes **SHA-256** over the image (`sha256 init / append / finish`);
4. verifies the signature (`signature verify failed` / `signature verify
   ok`).

A 64-byte signature matches an elliptic-curve signature (for example
ECDSA P-256, r‖s); an RSA signature would be 256 bytes or more. The firmware
contains mbedtls with ECDSA, SHA-256 and secp256r1. Without Huami's private
key a modified or custom image cannot get a valid signature.

**Consequence:** installing your own firmware through the normal phone
update path will be rejected by the stock application.

## What this means for a custom firmware

| Path | Needs | Status |
|---|---|---|
| Phone update (Zepp) | a valid Huami signature | **blocked** |
| SWD (debug port, watch opened, ST-Link or similar) | flash readout protection level 0 or 1 handled correctly | possible; the signature check above is in the application's update code, so it is not involved when flash is written over SWD |

Open question: does the **bootloader** also check something before it
starts the application? We cannot see it (not in the `.fw` file). It
probably checks at least the `0x87654321` word at 0x08011200. It might also
check a CRC or even the signature. Only a dump of the bootloader answers
this.

## Before touching a watch over SWD

1. Read the option bytes first and note **RDP** (readout protection):
   - level 0 (`0xAA`): flash readable. Dump the whole 2 MB first, including
     the bootloader and the last pages (calibration, MAC, settings).
   - level 1: flash not readable. Going back to level 0 **erases the whole
     flash**, including the bootloader and device-specific data. Do not do
     this without a plan to rebuild them.
   - level 2: debug port permanently disabled.
2. With a dump of the bootloader, add it to the emulator (`LoadBinary` at
   0x08000000) to see exactly what it checks before jumping to 0x08011000.

## Building an image for the stock bootloader

`make -C firmware/example app` builds `build/gts2_app.elf/.bin` with
`linker_app.ld`: linked at 0x08011000, vector table first, `0x87654321` at
offset 0x200. The length word is written as 0 for now, because its meaning
is not confirmed. The startup code sets `VTOR` to the actual table address,
so the same sources work at 0x08000000 and at 0x08011000.

The app image passes all self-tests in the emulator when started from
0x08011000 (`sysbus.cpu VectorTableOffset 0x08011000`), as the stock
bootloader would start it.
