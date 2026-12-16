# Gts2: open firmware for the Amazfit GTS 2 (NEWTON)

[![GTS2 hardware tests](../../actions/workflows/hardware-tests.yml/badge.svg)](../../actions/workflows/hardware-tests.yml)

This repository holds:

- **GTS2-OS** (`firmware/os`): our own operating system — FreeRTOS, LVGL with
  Arabic and right-to-left text, sensors, settings on the eMMC, developer
  mode, a WebAssembly app SDK, Bluetooth controller bring-up, and signed
  updates with rollback through its loader `gts2-boot` (`firmware/boot`).
  See [docs/OS.md](docs/OS.md), [docs/UPDATE.md](docs/UPDATE.md),
  [docs/SDK.md](docs/SDK.md).
- A **Renode emulator** of the GTS 2 hardware (STM32L4R9 plus its board
  chips) and automated tests that run on GitHub Actions for every push.
- The reverse-engineering notes of the stock firmware 4.4.1.1 (`docs/`).

Status per part, with evidence: [docs/STATUS.md](docs/STATUS.md). What is not
modelled or not done: [docs/GAPS.md](docs/GAPS.md).

> **Important:** passing in the emulator means your firmware is correct
> against the model and the datasheets. It is **not** a guarantee that it
> works on the watch. The final check is always real hardware over SWD.
> See [docs/EMULATOR.md](docs/EMULATOR.md).

## Layout

| Path | Contents |
|------|----------|
| `docs/HARDWARE.md` | Hardware reference, derived from the stock firmware 4.4.1.1 |
| `docs/EMULATOR.md` | What is modelled, what is not, and how to run it |
| `docs/DISPLAY.md` | Panel ID, timings (348×442) and the DCS init sequence |
| `docs/TEST_CONTRACT.md` | The UART lines your firmware prints so the tests can read them |
| `docs/OS.md`, `docs/UPDATE.md`, `docs/SDK.md` | GTS2-OS, its updates and recovery, the app SDK |
| `firmware/os/` | GTS2-OS (FreeRTOS + LVGL + wasm3), host tests, SDK |
| `firmware/boot/` | gts2-boot: installs updates, rolls back, restores |
| `firmware/common/` | Formats and code shared by the OS and the loader (image, journal, CRC) |
| `keys/test/` | A public TEST signing key for the emulator tests (never for a watch) |
| `emulator/` | Renode platform (`.repl`), chip models (C#/Python), scripts (`.resc`) |
| `tests/` | Robot Framework hardware tests |
| `firmware/example/` | Bare-metal example firmware that passes every test |
| `firmware/custom/` | Put your own `gts2.elf` here; CI tests it automatically |
| `tools/` | Image checker, stock-image splitter, eMMC image builder, resource decompressor (`huami_res.py`), frame-to-PNG converter |

## Quick start

```bash
sudo sh tools/setup_env.sh                       # toolchains and Renode (versions: TOOLCHAIN.lock)
git submodule update --init --depth 1            # LVGL, FreeRTOS, wasm3, Monocypher

make -C firmware/example                         # bare-metal example firmware
renode-test tests/gts2_hardware.robot

make -C firmware/os/tests/host test              # host unit tests
make -C firmware/os && make -C firmware/os/sdk   # GTS2-OS and the example apps
renode-test tests/gts2_os.robot

make -C firmware/boot && make -C firmware/os test-images
renode-test tests/gts2_update.robot
```

## Current hardware tests (34)

| # | Test |
|---|------|
| 01 | The vector table is valid |
| 02 | The firmware boots and prints its banner |
| 03-05 | LSM6DSO, LPS27HHW and AK09918 respond with correct IDs |
| 06 | The system clock switches to the PLL at 120 MHz |
| 07 | The MCU identifies as STM32L4R/L4S |
| 08 | Internal SRAM read/write test |
| 09 | External PSRAM (FMC) read/write test |
| 10 | The LPTIM1 tick timer runs |
| 11 | The hardware RNG produces data |
| 12 | The MAX1726x fuel gauge is identified (DevName 0x4031) |
| 13-14d | I2C4: the devices at 0x20 and 0x21 respond; the MAX14745 PMIC (ChipId 0x04) and the AW86225 haptic driver are identified; I2C2: the CYTTSP5 touch controller responds |
| 15 | A wrong chip ID is detected (negative test) |
| 16 | A missing chip is detected without hanging (negative test) |
| 17 | Every required self-test item is reported |
| 18 | The self-test completes with no failures |
| 19 | No fault is reported |
| 20 | The CPU is not stuck in a fault handler |
| 21 | The display panel ID (0x009190) is read over DSI |
| 22 | A DMA2D fill works |
| 23 | A frame with the test pattern is transferred to the panel (pixels checked) |
| 24 | The touch controller initialises |
| 25 | Injected touches are reported in screen coordinates |
| 26 | Key press and release are reported |
| 27 | A missing touch controller is detected without hanging |
| 28 | Battery level and voltage are read from the fuel gauge |
| 29 | An implausible battery reading (0 V) is reported |
| 30 | A wrong PMIC chip ID is detected |
| 31 | The haptic driver is configured exactly as the stock firmware does |

## Hardware findings from running the stock firmware

The unmodified stock firmware boots in this emulator through storage,
Bluetooth, sensor and PMIC init, then runs its RTOS. Along the way it revealed:

- **Memory layout:** the application is linked at `0x08011000`, and 2.1 MB of code runs from OCTOSPI remapped to `0x0`. There is also 16 MB of PSRAM on FMC.
- **Bluetooth:** USART2 carries the CYW43012 HCI link. The firmware resets the chip and downloads its patchram.
- **I2C2:** touch (CYTTSP5), magnetometer (AK09918) and barometer (LPS27HHW, with SPL1601 as a second source).
- **I2C4:** the PMIC (MAX14745), fuel gauge (MAX1726x) and haptics (AW86225).
- **Display:** the panel ID is read over DSI from registers 0xDA, 0xDB and 0xDC; the firmware recognises `0x009190`.
- **eMMC:** three partitions, `SYSTEM:` (598 MB, holds the resources), `CACHE:` and `DATA:`, which the firmware creates itself. A version page at `0x081FF000` stops it from reformatting.
- **Bootloader and updates:** official update files are signed (`HMFWSIGN`, SHA-256 + 64-byte EC signature), so custom firmware cannot go through the phone app; see [docs/BOOTLOADER.md](docs/BOOTLOADER.md). `make -C firmware/example app` builds an image for the stock bootloader.
- **User interface:** with the resources installed the stock firmware draws its out-of-box screens: the language list, then (after a tap on "English") the pairing screen. Resource packages are QuickLZ-compressed ([docs/EMULATOR.md](docs/EMULATOR.md)).
- **Display:** the full panel init sequence has been extracted ([docs/DISPLAY.md](docs/DISPLAY.md)) and is ready to use in [`firmware/example/panel_gts2.h`](firmware/example/panel_gts2.h).

Details are in [docs/HARDWARE.md](docs/HARDWARE.md#3a-findings-from-running-the-stock-firmware-renode).

## License

The code in this repository is under the MIT License. The stock Huami
firmware is **not** covered by that license.
