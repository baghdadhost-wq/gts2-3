# GTS2-OS

Our own operating system for the Amazfit GTS 2, in `firmware/os`. It runs
on the Renode model today. **Nothing in it has run on a watch yet.** See
[GAPS.md](GAPS.md) for what that means for each part.

## Building

    git submodule update --init --depth 1      # LVGL, FreeRTOS, wasm3, Monocypher
    make -C firmware/os                        # build/gts2_os.elf at 0x08000000 (emulator, no loader)
    make -C firmware/os image                  # build/gts2_os.gimg, signed, for the loader's slot
    make -C firmware/boot                      # build/gts2_boot.elf, the loader (docs/UPDATE.md)
    make -C firmware/os/sdk                    # example apps (docs/SDK.md)
    make -C firmware/os/tests/host test        # host unit tests (Arabic shaping, bidi, glyphs)

Run it: `tests/gts2_os.robot` (OS alone), `tests/gts2_update.robot`
(loader + updates). Versions of every tool: [TOOLCHAIN.lock](../TOOLCHAIN.lock).

## Building blocks

| Part | Choice | Licence | Why |
|------|--------|---------|-----|
| Kernel | FreeRTOS 11.3.3 | MIT | The stock firmware uses it too; small; tickless idle |
| UI | LVGL 9.6.1 | MIT | Runs on a Cortex-M4 with a framebuffer in PSRAM; Arabic shaping and RTL |
| Fonts | Noto Sans + Noto Sans Arabic, pre-rendered 4 bpp | OFL-1.1 | No TrueType rasteriser on the watch |
| App sandbox | wasm3 0.5.0 (WebAssembly interpreter) | MIT | Installed apps cannot touch memory or hardware directly |
| Signatures | Monocypher 4.0.3 (Ed25519) | BSD-2 / CC0 | Small, audited, no allocation |
| Drivers | `firmware/example` (shared) + `firmware/os/src/drivers` | MIT | Written for this project from the stock firmware's behaviour |

## What the hardware can do, and the resulting design

| Resource | Amount | Consequence |
|----------|--------|-------------|
| CPU | Cortex-M4F, 120 MHz, single-precision FPU, no MMU | RTOS, not Linux; integer maths where possible |
| SRAM | 640 KB | Kernel, task stacks, drivers (≈ 118 KB used) |
| PSRAM | 16 MB on FMC (size from emulation) | Framebuffer (300 KB), LVGL heap (512 KB), app package buffer |
| Internal flash | 2 MB (68 KB stock bootloader) | Loader 64 KB + OS slot 1916 KB; the OS uses ≈ 500 KB |
| eMMC | ≈ 3.7 GB | Settings, crash log, apps, update slots (last 128 MB) |
| Display | 348 × 442 AMOLED, RGB565, MIPI-DSI command mode | Direct rendering into one PSRAM framebuffer, sent on the panel's TE signal |
| Battery | 246 mAh (≈ 1.5 mA average for 7 days) | The CPU must sleep almost all the time |

## Tasks

| Task | Priority | Stack | Job |
|------|----------|-------|-----|
| ui | 2 | 24 KB | LVGL, display, touch, key, installed apps |
| sensors | 2 | 2 KB | LSM6DSO, LPS27HHW, AK09918 sampling (only while asked) |
| sys | 1 | 2 KB | Battery and PMIC polling, statistics |
| console | 1 | 4 KB | Developer console on UART4 |
| bt | 1 | 2 KB | Bluetooth controller (HCI) |
| Tmr Svc | 5 | 2 KB | Software timers: watchdog, trial confirmation |

Other tasks never call LVGL: they send event bits (`ui_notify`) or queued
commands (`ui_command`) to the UI task. The console uses `ui_command_sync`,
which waits until the UI task has done the command and drawn the result, so
what a command prints (`GTS2:UI:SCREEN:...`, `GTS2:APP:STARTED`) comes
before the console's `GTS2:CON:OK`.

## Memory map

| Address | Size | Use |
|---------|------|-----|
| `0x20000000` | 640 KB | SRAM: data, bss, FreeRTOS heap (96 KB), `.noinit` crash record, main stack at the top |
| `0x60000000` | 64 KB | PSRAM self-test area (example firmware) |
| `0x60100000` | 300 KB | Framebuffer, 348 × 442 RGB565 |
| `0x60200000` | 512 KB | LVGL heap (also used by wasm3 for apps) |
| `0x60300000` | 64 KB | App package buffer (install and run) |

## Power

The goal is a CPU that sleeps unless something happens:

- **Tickless idle on LPTIM1** (`src/lptim_tick.c`). The RTOS tick comes from
  LPTIM1 at 32.768 kHz / 8 (as the stock firmware uses LPTIM1); when no task
  is ready the tick stops and the CPU sleeps in WFI for up to ~14.6 s.
  SysTick could only sleep 139 ms at 120 MHz. A sleep ends at the latest
  when the 16-bit counter wraps (every 16 s), so the compare value is never
  below the counter.
- **Display**: the panel's TE interrupt (60 Hz) is unmasked only while a frame
  waits to be sent; touch and key are interrupt driven; the watch face wakes
  the UI once a minute. After the screen timeout (setting) the panel is
  switched off and the UI task blocks until the key or a touch.
- **Sensors** are powered down unless a screen or an app asks for them.
- Measured in the emulator (tests 16 and 17 of `gts2_os.robot`): an idle
  watch face keeps the CPU below 2 % busy and wakes it fewer than 30 times
  in 30 s; with the display off, fewer than 20. Emulator numbers say nothing
  about current on the watch.
  The number of wake-ups is printed in `GTS2:OS:STATS`. Real current draw can
  only be measured on the watch.
- Not done yet: Stop 2 mode (needs the wake-up sources checked on the watch).

## Time

`uptime_ms()` is 64-bit and comes from LPTIM2 (LSE / 8 = 4096 Hz, wraps every
16 s, extended in its interrupt). The wall clock (`wallclock.c`) is kept in
software from it; the RTC peripheral is only a register stub in the
emulator, so it is not used yet.

## Screens

Watch face → (tap) → Apps: Settings, Sensors, Battery, About, and Developer
when developer mode is on. The key goes back one screen; on the watch face it
does nothing; with the display off it wakes the watch.

Arabic is the default language. Each screen sets its base direction from the
language (RTL for Arabic); numbers that must stay left-to-right (time,
percentages, values with units) set LTR on their label.

## Settings

Typed key/value pairs (`src/settings.c`), saved on the eMMC as a two-copy
record (power-cut safe): `language`, `brightness`, `screen_timeout`,
`dev_mode`, `time_24h`, `bluetooth`. Unknown keys from a newer version are
skipped; missing keys take their default.

## eMMC layout

GTS2-OS uses the last 128 MB of the eMMC; the stock firmware's partition
table and FAT metadata are at the start (MBR at LBA 36864), so they are not
touched. Sectors from the region base:

| Sector | Use |
|--------|-----|
| 0 | Region header `GTS2OSD1` |
| 16, 17 | Settings (two copies) |
| 24, 25 | Update journal (two copies) |
| 32 – 63 | Crash log ring |
| 1024 – 2047 | Apps: 8 slots × 64 KB |
| 2048 – 10239 | Update staging slot (4 MB) |
| 10240 – 18431 | Update backup slot (4 MB) |

## Developer console (UART4, 115200)

One command per line; reply lines start with `GTS2:CON:` and end with
`GTS2:CON:OK` or `GTS2:CON:ERR <reason>`.

| Command | |
|---------|---|
| `help` | list commands |
| `info` | OS version, MCU ID and UID, display state |
| `stats` | CPU load, wake-ups, heap, LVGL heap, frames |
| `ps` | tasks: name, state, priority, free stack (words), CPU ‰ |
| `log [bytes]` | recent system log |
| `get [name]`, `set <name> <value>` | settings (saved at once) |
| `time [YYYY-MM-DD HH:MM[:SS]]` | wall clock |
| `ui goto <screen>`, `ui key`, `ui wake`, `ui sleep`, `ui items`, `ui texthex <hex>`, `ui framelog 0/1` | UI control for tests |
| `sensors [on\|off\|wait]` | latest sample |
| `bt [on\|off\|cmd <op> <hex>]` | Bluetooth state; raw HCI command (developer mode) |
| `storage`, `crashlog` | eMMC region, crashes saved on the eMMC |
| `crash [clear\|test]` | last fatal error in RAM; `test` (developer mode) triggers one |
| `app list\|install\|data\|end\|grant\|remove\|run` | installed apps (docs/SDK.md) |
| `update status\|begin\|data\|end\|apply\|rollback` | updates (docs/UPDATE.md) |
| `reboot` | save and reset |

## Test protocol

Besides the console, the OS prints event lines that the Robot suites wait for,
e.g. `GTS2:UI:SCREEN:<name>`, `GTS2:UI:ITEM:<id>:<x>,<y>` (centre of each
tappable item after a screen is built), `GTS2:UI:CLICK:<id>`,
`GTS2:TOUCH:DOWN x,y`, `GTS2:OS:DISPLAY:ON/OFF`, `GTS2:OS:STATS ...`,
`GTS2:SET:<name>=<value>`, `GTS2:APP:...`, `GTS2:UPDATE:...`, `GTS2:BT:...`.
