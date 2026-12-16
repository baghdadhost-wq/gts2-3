# Updates and recovery

How GTS2-OS replaces itself safely: the loader `gts2-boot`
(`firmware/boot`), signed images, the eMMC slots and the journal. Formats:
`firmware/common/update_format.h`. Tests: `tests/gts2_update.robot`.

**Status: emulator only.** Installing the loader on a watch needs SWD and
the open questions in [BOOTLOADER.md](BOOTLOADER.md) answered first (what the
stock bootloader checks before it starts 0x08011000). That is the owner's
decision and is outside this work.

## Layout

| Where | What | Written by |
|-------|------|------------|
| Flash `0x08000000`, 68 KB | Stock bootloader | never |
| Flash `0x08011000`, 64 KB | gts2-boot | SWD only (it never rewrites itself) |
| Flash `0x08021000`, 1916 KB | Active OS image | gts2-boot |
| eMMC staging slot (4 MB) | New image, waiting to be installed | the OS |
| eMMC backup slot (4 MB) | Previous image | gts2-boot |
| eMMC journal (2 copies) | State of the update | both |

## Image

`make -C firmware/os image` links the OS at `0x08021000` with a header at
offset `0x200` and `tools/gts2_image.py sign` fills its size and CRC-32 and
appends an Ed25519 signature over the whole image. The loader checks the CRC
at every boot and the signature before every install; the OS checks both
before it accepts an image.

## Keys

    python3 tools/gts2_image.py keygen ~/gts2-keys          # once; keep update_key.pem secret
    make -C firmware/boot UPDATE_PUBKEY=~/gts2-keys/update_key.pub
    make -C firmware/os image UPDATE_KEY=~/gts2-keys/update_key.pem UPDATE_PUBKEY=~/gts2-keys/update_key.pub

`keys/test/` holds a **public test key** used by the tests; a loader built
with it accepts images signed by anyone. Never use it on a watch.

## Flow

1. The OS receives the image into the staging slot (console `update begin /
   data / end`; later Bluetooth), checks header, CRC, signature and that the
   version is newer, then writes `PENDING` to the journal and reboots.
2. gts2-boot, `PENDING`: checks the staged image again. If it fails:
   `REJECTED`, keep the running image. Otherwise it copies the running image
   to the backup slot, writes `BACKED_UP`.
3. `BACKED_UP`: erases the OS pages, programs the staged image, checks the
   CRC in flash (one retry; if it still fails, the backup goes back), writes
   `TRIAL`.
4. `TRIAL`: counts the boot and starts the new OS. The OS writes `IDLE /
   updated` after it has run for 10 s. If it does not (it hangs: the
   watchdog resets the watch; or it crashes), after 3 trial boots the loader
   puts the backup back: `IDLE / rolled_back`.
5. Rollback on request (`update rollback`): the running image is saved in
   staging (`ROLLBACK_SAVED`), then the backup is installed. `update apply`
   installs the newer one again.
6. At every boot: if the active image fails its CRC, the loader restores the
   backup (or the staging image) — `recovered`. With no valid image at all
   it stays in recovery and prints `GTS2:BOOT:RECOVERY` (repair over SWD).

Each step writes the journal before the next one starts, and every step can
be repeated, so a power cut at any moment is completed at the next boot
(tests 07, 08, 09).

## Watchdog

gts2-boot starts the independent watchdog (LSI / 256, 32.8 s). The OS feeds
it every 10 s only while the UI task answers a ping, so a hung UI resets the
watch. Once started it cannot be stopped (hardware rule), so every OS image
must feed it.

## What the emulator does not show

- Flash programming: the FLASH model erases pages and checks the unlock
  sequence, but it does not reject programming without `PG` or over
  non-erased data as silicon does. The loader reads back every double-word
  and checks the CRC, which would catch that on the watch too.
- Timing: erase and program times, and the watchdog's LSI frequency
  (±tolerance on silicon).
- Option bytes: the model reports RDP level 0 and DBANK = 1; the watch's
  real values are unknown.
