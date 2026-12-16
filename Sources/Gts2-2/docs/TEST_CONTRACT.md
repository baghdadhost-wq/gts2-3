# Hardware test contract

The hardware tests in `tests/gts2_hardware.robot` check your firmware in two ways:

1. **From the emulator side.** These checks need nothing from your code:
   - the vector table is valid;
   - the CPU is not stuck in a fault handler after 1 second;
   - every tested chip actually saw I2C traffic (`TransactionCount > 0` on the
     chip model).
2. **From your firmware's own report.** Your firmware prints the lines below on
   the debug UART (`UART4` at 115200 8N1 in the current board model; USART2 is taken by the Bluetooth HCI link). Every
   line ends with `\n` (`\r\n` is fine too).

| Line | When |
|------|------|
| `GTS2:BOOT <free text>` | Once, as early as possible after reset |
| `GTS2:SELFTEST:<CHIP>:PASS <free text>` | When the chip answered with its correct ID |
| `GTS2:SELFTEST:<CHIP>:FAIL <free text>` | When it did not |
| `GTS2:SELFTEST:DONE pass=<n> fail=<n>` | After all self-tests |
| `GTS2:FAULT:<NAME>` | From the HardFault, BusFault, UsageFault, MemManage and NMI handlers |
| `GTS2:TOUCH:DOWN <x>,<y>` / `GTS2:TOUCH:MOVE <x>,<y>` / `GTS2:TOUCH:UP` | After `DONE`, for every touch report (screen pixels) |
| `GTS2:KEY:0:DOWN` / `GTS2:KEY:0:UP` | After `DONE`, for every debounced button edge |

Required self-test items. All must report `PASS`, **in this order**:

| Item | What the firmware checks | What the emulator also checks |
|------|--------------------------|-------------------------------|
| `CLOCK` | PLL on, system clock switched to the PLL (120 MHz) | `RCC_CFGR.SWS = PLL` |
| `MCU` | `DBGMCU_IDCODE.DEV_ID = 0x470` | — |
| `SRAM` | 64 KB march test at `0x20050000` | — |
| `PSRAM` | 64 KB march test on FMC at `0x60000000`, then writes `0x47545332` there | signature present at `0x60000000` |
| `LPTIM1` | Counter reaches ARR (ARRM flag) | — |
| `RNG` | Two different samples, no seed or clock error | — |
| `LSM6DSO` | I2C1 `0x6A`, reg `0x0F` = `0x6C` (ASSUMED bus) | chip saw traffic |
| `LPS27HHW` | I2C2 `0x5C`, reg `0x0F` = `0xB3` (CONFIRMED bus) | chip saw traffic |
| `AK09918` | I2C2 `0x0C`, regs `0x00`/`0x01` = `0x48`/`0x0C` (CONFIRMED bus) | chip saw traffic |
| `CYTTSP5` | Touch controller, I2C2 `0x24` reads OK (CONFIRMED) | chip saw traffic |
| `MAX1726X` | Fuel gauge, I2C4 `0x36`, DevName (`0x21`) = `0x4031`, as the stock driver requires | `id=0x4031` |
| `I2C4_0x20` | I2C4 `0x20` reads OK (bus and address CONFIRMED from stock fw) | chip saw traffic |
| `I2C4_0x21` | I2C4 `0x21` reads OK (CONFIRMED from stock fw) | chip saw traffic |
| `MAX14745` | PMIC, I2C4 `0x28`, ChipId/ChipRev (`0x00`/`0x01`) = `0x04`/`0x00` (stock check) | `id=0x0400`; also prints `GTS2:PMIC:status=AABBCC` |
| `AW86225` | Haptic driver, I2C4 `0x58`, reg `0x00` = `0x00` (stock aw86225_read_chipID) | `id=0x00` |
| `HAPTIC` | AW86225 configured with the stock sequence; registers `0x45`–`0x48` read back `05 B2 FF FF` | `cfg=0x05B2FFFF` |
| `BATTERY` | MAX1726x RepSOC (`0x06`) and VCell (`0x09`) plausible: SOC ≤ 100 %, 2500–4600 mV | `soc=<percent> mv=<millivolts>` |
| `DISPLAY_ID` | DSI host up, panel init sent, DCS reads `DA`/`DB`/`DC` = `00 91 90` | — |
| `DMA2D` | Register-to-memory fills draw the test pattern (below) | — |
| `DISPLAY_FRAME` | DISPON sent, one frame transferred: TE (PF11, IRQ 40) starts it, end-of-refresh (`DSI_WISR.ERIF`, IRQ 78) ends it | captured frame shows the test pattern |
| `TOUCH` | CYTTSP5 reset via XRES (PF13), sentinel read on INT (PG1), HID descriptor valid, vendor `0x04B4` | — |
| `KEY` | Key 0 (PF10) reads released at idle | — |

**Display test pattern** (RGB565, 348×442): rows 0–109 red `0xF800`, 110–219
green `0x07E0`, 220–329 blue `0x001F`, 330–441 white `0xFFFF`, and a black
40×40 square at (10,10). The test reads pixels (5,5), (20,20), (60,150),
(60,260) and (60,400) from the frame the DSI model captures.

**Input tests** run after `DONE`: the test injects a touch at screen (100,200),
moves it to (120,210) and releases it, then presses and releases key 0, and
expects the matching `GTS2:TOUCH:` / `GTS2:KEY:` lines. The touch panel is
mounted rotated, so the driver maps screen_x = raw_y and screen_y = 442 − raw_x.

Negative tests also run. The model corrupts a chip ID, then removes a chip
entirely. Your firmware must report `FAIL` for that item and still print
`DONE`. A driver that hangs on a missing chip fails this test.

Confirmed by running the stock firmware: I2C2 (touch, magnetometer, barometer) and I2C4 (PMIC, fuel gauge, haptics). LSM6DSO on I2C1 and the debug UART are still **assumptions**.

## Adding a chip test

1. Add or adjust the chip in `emulator/platform/gts2.repl` (`Sensors.Gts2I2CDevice`
   with `idRegister`/`idValue`).
2. Add a test case to `tests/gts2_hardware.robot` that waits for
   `GTS2:SELFTEST:<CHIP>:PASS` and calls `Chip Should Have Been Accessed`.
3. Make your firmware print that line.

## Changing the board assumptions

When you recover the real pinout from your watch, change only these files:

- `emulator/platform/gts2.repl`: which I2C bus and address each chip is on;
- the `GTS2_DEBUG_UART` variable (in the workflow or your environment);
- your firmware's board configuration.
