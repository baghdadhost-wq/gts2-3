# Example firmware drivers

Bare-metal drivers in `firmware/example/` (no HAL, every wait bounded). They
are written against the register-level facts in `docs/HARDWARE.md` and
`docs/DISPLAY.md`, and are tested on the Renode model by
`tests/gts2_hardware.robot` (items and lines in `docs/TEST_CONTRACT.md`).

| File | What it does |
|------|--------------|
| `timebase.c` | 32.768 kHz free-running time base on LPTIM2 (`time_ms`, `delay_ms`) |
| `gpio.h` | GPIO input/output and EXTI routing helpers |
| `i2c.c` | I2C v2 polling driver; `i2c_read`/`i2c_write` added for raw (HID-over-I2C) transfers |
| `display.c` | DSI host (adapted command mode), panel 0x009190 init/ID read, LTDC layer 1, TE-driven refresh |
| `gfx.c` | RGB565 rectangle fill on the CPU and with DMA2D (register-to-memory) |
| `touch.c` | CYTTSP5 reset, sentinel, HID descriptor check, touch report parsing with the GTS 2 rotation |
| `key.c` | Key 0 on PF10, both edges, 20 ms debounce |
| `irq.c` | EXTI1 (touch), EXTI15_10 (key PF10 + panel TE PF11), DSI (IRQ 78) handlers |

## Display

- **Bring-up order:** DSI regulator → DSI PLL → host config (2 lanes,
  command mode, RGB565, TE from external pin) → `DISPOFF`/`SLPIN` →
  `panel_init_0x009190` (includes `SLPOUT` + 120 ms and `TEON`) → LTDC layer 1
  → IRQs. `display_on()` sends brightness (0x51) then `DISPON`.
- **Panel ID:** set-maximum-return-packet-size 1, then DCS read (DT 0x06) of
  `DA`, `DB`, `DC`; expected `00 91 90`.
- **Framebuffer:** RGB565 348×442 at `0x60100000` in PSRAM (the first 64 KB
  are used by the PSRAM self-test). GFXMMU is not used.
- **Refresh:** `display_flush()` marks a frame pending. The next TE rising
  edge (PF11 → EXTI11 → IRQ 40) sets `DSI_WCR.LTDCEN` to transfer one frame;
  `DSI_WISR.ERIF` on IRQ 78 ends it (`busy` cleared). This is the handshake
  the stock firmware uses. `display_stats` counts TEs, refreshes and TEs
  missed while busy.

## Touch (CYTTSP5)

- I2C2, address 0x24. INT on PG1 (active low, EXTI1 falling, IRQ 7), XRES on
  PF13. GPIOG needs `PWR_CR2.IOSV` on the L4+.
- Init: XRES low 2 ms → high; wait for INT; read the 2-byte zero sentinel;
  write register `0x0001`, read the 32-byte HID descriptor. The CYTTSP5
  descriptor has a packet-ID and a reserved byte after the length (as Linux
  `struct cyttsp5_hid_desc`): bcdVersion at byte 4 (`0x0100`), vendor ID at
  byte 22 (`0x04B4`).
- Reports: read 2 bytes (length), then the whole report. Report ID 0x01 =
  touch; byte 5 bits 0–4 = number of touches (0 = finger up); first record at
  byte 7 with raw X at +9 and raw Y at +11 (little endian).
- Rotation: screen_x = raw_y, screen_y = 442 − raw_x (from the stock driver
  at 0x080EADDC).

## Key

PF10 input with pull-up, EXTI10 on both edges (IRQ 40, shared with TE).
The ISR only stamps the time; `key_poll()` reports a DOWN/UP edge once the
level has been stable for 20 ms.

## Power: PMIC, fuel gauge, haptics (`power.c`)

Read-only drivers: nothing is written to the PMIC or the haptic driver, so
running them on a real watch cannot change a supply rail.

| Chip | Check (taken from the stock firmware) | Reads |
|---|---|---|
| MAX14745 PMIC, I2C4 0x28 | ChipId `0x00` = 0x04, ChipRev `0x01` = 0x00 (external code ~0xBF590) | StatusA/B/C `0x02`–`0x04`, IntA/B `0x05`/`0x06` |
| MAX1726x fuel gauge, I2C4 0x36 | DevName `0x21` = 0x4031 (~0xBEB98) | RepSOC `0x06` (1/256 %), VCell `0x09` (78.125 µV/bit) |
| AW86225 haptics, I2C4 0x58 | register `0x00` = 0x00 (`aw86225_read_chipID`, 0x080D0BC8) | — |

Not done yet, on purpose: battery current (needs the sense resistor value,
unknown) and charger control (PMIC write order not decoded; writing the
PMIC blindly is not safe).

## Haptics (`haptic.c`)

The AW86225 sequences were traced in the running stock firmware (hooks on
its register write 0x080D0734 and read-modify-write 0x080D07A8 functions),
so `haptic.c` uses the same order and the same bit masks
(`new = (old & keep) | set`):

| Function | Stock function | Sequence |
|---|---|---|
| `haptic_stop` | aw86225_haptic_stop 0x080D03E0 | `09=02`; poll `0x3F` every 2 ms (≤100×) until state (low nibble) is 0 or 0xA; else pulse bit 6 of `0x44` |
| `haptic_ram_load` | aw86225_ram_init | stop; `43` bit3 on; `2D` bits 4,5 on, low nibble 0; `2E=00`; `40` low 6 bits 0; `41=00`; data to `42` (auto-increment); `43` bit3 off |
| `haptic_config` | aw86225_haptic_misc_para_init | stop; `44`(FC\|02) `45=05 46=B2 47=FF 48=FF` `3A`(E7\|10) `77`(BF\|C0) `49`(F8\|07) `24`(0F\|60) `24`(F0\|02) `21=0E` `1C`(F0\|0C) `43`(7F\|80) |
| `haptic_play` | aw86225_haptic_play (RAM mode) | `0A=id 0B=00` `08`(FB\|04) `16=0F`; stop; `43` bit3 on, `52`(FD\|02), `43` bit3 off; `07=gain` (≤0xB3); `08`(FC\|00) RAM mode; `09`(FE\|01) GO |

The stock firmware vibrates once at boot: wave 3, gain 0xB3. Its waveform
library (2134 bytes written to `0x42`) is Huami data and is not included;
`haptic_play()` only works after `haptic_ram_load()` with a library of your
own. The self-test only runs `haptic_config()` (nothing is played).

In the emulator the battery has no default: tests set it
(`sysbus.i2c4.max1726x SetRegister16 0x06 <soc>` / `0x09 <vcell>`), so a
missing reading is reported as `BATTERY:FAIL`, not hidden.

## Values taken from the stock firmware

Read from the emulated peripherals after the stock firmware (4.4.1.1) had
run for 4 s of emulated time (register dump), and from GPIO write traces.
The drivers above use these values.

**Clocks**

| Register | Value | Meaning |
|---|---|---|
| `RCC_CR` | `0x33030DBF` | MSI range 11 (48 MHz, MSIRGSEL), HSE on, PLL and PLLSAI2 on |
| `RCC_PLLCFGR` | `0x39003CB1` | src MSI, M = /12, N = 60, R = /2 → SYSCLK 120 MHz |
| `RCC_PLLSAI2CFGR` | `0x050019B0` | M = /12, N = 25, R = /6 (LTDC clock); source bits read 0 |
| `RCC_CCIPR` / `RCC_CCIPR2` | `0x3C0C0006` / `0` | peripheral clock selection |
| `PWR_CR2` | `0x00000200` | IOSV: VDDIO2 valid (needed for port G) |

**DSI host** (one data lane, 216 Mbit/s)

| Register | Value | Meaning |
|---|---|---|
| `DSI_WRPCR` | `0x010211B1` | REGEN, PLLEN, NDIV 108, IDF /2, ODF /4 |
| `DSI_WPCR0` | `0x02880012` | UIX4 = 18 (4.5 ns × 4, matches 216 Mbit/s → HSE = 8 MHz) |
| `DSI_PCONFR` | `0x00000700` | 1 data lane, stop-wait time 7 |
| `DSI_CCR` | `0x00000102` | TOCKDIV 1, TXECKDIV 2 |
| `DSI_CLCR` | `0x00000003` | clock lane: DPCC, automatic control |
| `DSI_CLTCR` / `DSI_DLTCR` | `0x001F001F` / `0x11190000` | lane HS↔LP times |
| `DSI_CMCR` | `0x00073F00` | short writes and reads in LP, long writes in HS |
| `DSI_LCCR` | `0x000001BA` | max command size 442 |
| `DSI_WCFGR` | `0x00000011` | adapted command mode, TE from the external pin |
| `DSI_LPCR`, `DSI_PCR`, `DSI_MCR` | `6`, `4`, `1` | polarity, bus turnaround, command mode |

**LTDC** (matches docs/DISPLAY.md): `SSCR 0x00010001`, `BPCR 0x00020002`,
`AWCR 0x015E01BC`, `TWCR 0x015F01BD`, layer 1 RGB565 at the GFXMMU window
(`CFBAR 0x30000000`, pitch 3072), `BFCR 0x607`, `CACR 0xFF`.

**Panel power and reset:** the panel reset is **PB2** (push-pull output).
Power-up: PB2 low 15 ms, high, wait 20 ms, then the DCS init sequence
(stock 0x0802E970). Power-down: DISPOFF/SLPIN, wait 120 ms, PB2 low, wait
10 ms (stock 0x0802E8E2). No separate panel-supply GPIO is toggled by the
application: the panel rails come from the PMIC (see below) and are
already on when the application starts.

**PMIC MAX14745 (I2C4 0x28)** — registers written by the stock firmware
(final values; registers not listed stay at their reset/OTP value):
`07=88 0A=2F 0C=10 0D=E9 11=FF 12=E2 13=19 14=E2 15=15 16=E0 18=1E`.
Buck voltage registers are not written by the application.

**Haptics AW86225 (I2C4 0x58)** — final values written:
`07=B3 08=04 09=02 0A=03 16=0F 1C=0C 21=0E 24=62 2D=30 3A=10 42=1F 43=80
44=02 45=05 46=B2 47=FF 48=FF 49=07 52=02 77=C0`.

**Pin map** (stock firmware, after boot; I = input, O = output, AFn):

| Pin(s) | Use |
|---|---|
| PA0, PA1, PA2 (AF7), PA15 (AF3) | USART2 CTS/RTS/TX/RX → CYW43012 Bluetooth HCI |
| PA11, PA12 (AF7), PG9, PG10 (AF7) | USART1 CTS/RTS, TX/RX (GPS) |
| PA5, PG3, PG4 | SPI1 (parked as outputs, high, when SPI1 is off) |
| PB3, PB4, PB5 (AF6) | SPI3 |
| PB2 (O) | **panel reset** |
| PC6–PC12, PB8, PB9, PD2 (AF12) | SDMMC1 eMMC, 8-bit bus |
| PE0, PE1 (AF12) | FMC NBL0/NBL1 (PSRAM) |
| PF0 SDA, PF1 SCL (AF4) | **I2C2** (touch, magnetometer, barometer) |
| PF14, PF15 (AF4) | I2C4 (PMIC, fuel gauge, haptics) |
| PF10 (I, pull-up) | key 0, EXTI10 falling |
| PF11 (I, no pull) | panel TE, EXTI11 rising |
| PF13 (O) | touch XRES |
| PG1 (I, pull-up) | touch INT, EXTI1 falling |
| PG5 (O) | chip select toggled around SPI transfers |
| PG12 (O) | toggled by the wireless code (likely a radio enable) |

## Open points for real hardware

1. **Bootloader-owned setup:** the application never writes the FMC
   (PSRAM) registers or most FMC pins; the 68 KB bootloader, which is not in
   the `.fw` file, does. A custom application that keeps the stock
   bootloader inherits the PSRAM setup, the PMIC rails and the clocks. A
   replacement bootloader would need these values from a flash dump of the
   bootloader region (0x08000000–0x08010FFF).
2. **Clock code:** `clock_init_120mhz()` returns early when SYSCLK already
   runs from the PLL (stock bootloader), because the PLL must not be
   reprogrammed while in use.
3. **Debug UART:** UART4 is used by this project's test contract; its pins
   on the watch (if broken out at all) are unknown.
4. **I2C1 / LSM6DSO:** the bus and address of the IMU are still assumed.

## Emulator notes

No model change was required. Facts the drivers rely on, all present in the
current models:

- `Gts2Dsi`: `GPSR.PRDFE` clear while read data is queued; refresh on
  `WCR.LTDCEN`; `ERIF` + IRQ when `WIER.ERIE`; TE pulses on PF11 after `TEON`.
- `Gts2Cyttsp5`: sentinel on XRES rising edge, HID descriptor on register
  `0x0001`, one INT falling edge per queued report.
- `Gts2Dma2d`: synchronous register-to-memory fill.
- LPTIM2 (`STM32L0_LpTimer`): `CNT` advances at 32.768 kHz.
