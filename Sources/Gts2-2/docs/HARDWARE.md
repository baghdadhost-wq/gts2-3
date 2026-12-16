# Amazfit GTS 2 (codename NEWTON): Hardware Reference

This is a hardware reference for writing **new, open-source firmware** for the Amazfit GTS 2.
It was built from scratch by inspecting the official image
`4.4.1.1_NEWTON_W_202203101008.zip` (firmware 4.4.1.1). The method was limited to static
inspection: the vector table, driver and debug strings, `HAL_*` symbol names and
literal-pool references. Peripheral addresses come from the STM32L4R9 reference
manual (RM0432), **not** from guessing.

Every finding has a confidence level:

- **Confirmed**: a direct, unambiguous string or structure in the image.
- **Likely**: strong indirect evidence.
- **Unknown**: must be measured on real hardware.

> Literal-pool reference counts are **weak evidence**. For example, `0x40000000` is
> also the float `2.0f`. Do not infer a pinout or a bus assignment from counts alone.

---

## 1. Package contents

| File | Size | What it is |
|------|------|-----------|
| `NEWTON_W_4.4.1.1.fw` | 4,196,576 B | Main MCU application image (Cortex-M Thumb code) |
| `NEWTON_W_22.base.res` | 11.3 MB | UI resources, magic `NERES` at offset 0x0D |
| `NEWTON_W_58.res` | 3.8 MB | Additional UI resources (`NERES`) |
| `NEWTON_W_22.ft` | 28 MB | Font package, magic `NEZK` |
| `NEWTON_W_19854,c707962,135.gps` | 795 KB | Sony GNSS firmware/patch blob (opaque) |

---

## 2. MCU

| Item | Value | Confidence |
|------|-------|-----------|
| MCU family | **STM32L4R9 / L4S9** (Cortex-M4F) | Likely |
| Evidence | 95 external IRQ vectors (table ends at offset `0x1B8`), `HAL_DSI_MspInit`, `HAL_DMA2D_*`, GPIOI in use, initial SP inside SRAM3 | — |
| L4R9 vs L4S9 | No references to AES (`0x50060000`) or HASH (`0x50060400`), so this is probably L4R9. The crypto (mbedTLS) appears to run in software. | Likely |
| Verify on hardware | Read `DBGMCU_IDCODE` at `0xE0042000` over SWD: DEV_ID `0x470` = STM32L4R/L4S | — |
| UI framework (stock) | ST **TouchGFX** (`App\touchgfx_common\...`) | Confirmed |
| RTOS (stock) | **FreeRTOS** (`prvTaskExitError`, `uxQueueMessagesWaiting`) | Confirmed |

> The string `ThreadX v%d.%d` belongs to the **CYW43012 radio firmware blob**
> embedded in the image. It is not the host RTOS.

### Vector table

```
[0] Initial SP   0x200613C0      [7..10] reserved
[1] Reset        0x0801282D      [11] SVCall    0x0801276D
[2] NMI          0x08030A8D      [12] DebugMon  0x0801284D
[3] HardFault    0x08012741      [14] PendSV    0x080127C9
[4] MemManage    0x08012757      [15] SysTick   0x080370FD
[5] BusFault     0x08012847      [16..110] 95 external IRQs
[6] UsageFault   0x08012849      default handler = 0x08012853
```

### Memory map (from RM0432, STM32L4R9xI)

| Region | Address | Size |
|--------|---------|------|
| Internal flash | `0x08000000` | 2 MB (dual bank) |
| SRAM1 | `0x20000000` | 192 KB |
| SRAM2 | `0x10000000` (alias `0x20030000`) | 64 KB |
| SRAM3 | `0x20040000` | 384 KB |
| OCTOSPI1 memory window | `0x90000000` | external |
| OCTOSPI2 memory window | `0x70000000` | external |
| GFXMMU virtual buffers | `0x30000000` | — |

---

## 3. Firmware image layout

The layout below was confirmed by **running the image in the emulator**, which
gets past clock setup, the RTOS tick and I2C4 init.

| Region | File offset | Runs at | Evidence |
|--------|-------------|---------|----------|
| Bootloader | *not in the .fw* | `0x08000000`-`0x08010FFF` (68 KB) | The app is linked above it |
| Application (vector table first) | `0x000000`-`0x1ECFFF` | **`0x08011000`** (VTOR) | 27 of 39 unique handlers land on function starts. Reset handler = `bl SystemInit…; b.w __main`. |
| Header | `0x1F0`-`0x207` | — | SP copy, magic `0x87654321`, value `0x0027F000` |
| Veneer table (524 × `movw/movt ip; bx ip`) | `0x208`-`0x1677` | — | Jumps into the region below |
| Remapped code | `0x1ED000`-end (2.1 MB) | **`0x00000000`** (OCTOSPI1 remapped to 0x0 via `SYSCFG_MEMRMP`) | 340 of 524 veneer targets land on function starts |

> Correction: earlier notes assumed the image is linked at `0x08000000` with
> the overflow at `0x90000000`. **Both are wrong.** Loading the file at
> `0x08000000` makes the reset vector land mid-function, and the CPU takes a
> UsageFault (NOCP) on its first instruction.

`tools/split_stock_fw.py` produces both parts, and `tools/check_image.py --base
0x08011000` validates the application part.

---

## 3a. Findings from running the stock firmware (Renode)

All of these were observed by running the unmodified stock image in the emulator.

### Buses and chips (CONFIRMED)

| Bus | Address / role | Chip | Evidence |
|-----|----------------|------|----------|
| I2C2 | `0x24` | CYTTSP5 touch, **INT = PG1** (falling, EXTI1), **XRES = PF13** | full HID/PIP handshake works in emulation; the driver expects fw 1.10, revctrl `e5:ba:0e:00`, config 1 |
| I2C2 | `0x0C` (+ probe `0x0E`) | AK09918 magnetometer | probed during init |
| I2C2 | `0x5C` | LPS27HHW barometer | WHO_AM_I `0xB3` read and accepted, then configured |
| I2C2 | `0x77` | SPL1601 (second-source barometer) | probed |
| I2C2 | `0x45` | unknown | probed |
| I2C4 (PF14/PF15) | `0x28` | Maxim MAX14745 PMIC | string `MAX14745 CHG FAILED`; register pattern |
| I2C4 | `0x36` | MAX1726x fuel gauge | probed |
| I2C4 | `0x58` | Awinic AW86225 haptics | probed (0x00, 0x3F, 0x43 ...) |
| I2C4 | `0x20`, `0x21` | unknown (32-bit registers) | probed |
| USART2, 115200, RTS/CTS | H4 HCI | **CYW43012 Bluetooth** | sends `01 03 0C 00` (HCI_Reset), then `FC18` (baud), `FC2E` (minidriver) and many `FC4C` (patchram download) |
| USART1 | wake-from-stop enabled | probably the Sony GNSS | configured during init |
| SPI1, SPI3 | **slave mode** | unknown | configured as SPI slaves |
| DSI | AMOLED panel | `lcdId = DA<<16 \| DB<<8 \| DC`; the firmware special-cases **`0x009190`** | generic read (DT 0x14) of regs 0xDA/0xDB/0xDC, each read twice |
| SDMMC1 | eMMC, FatFs volume `SYSTEM:` | `f_mkfs` runs on a blank device | ~30k commands; resources expected in `SYSTEM:/res/` (`base_res.bin`, `font.bin`, `inc_res.bin`, `dial/`, `ring/`) |
| FMC bank 1 | PSRAM | **16 MB** (accesses past 9.5 MB) | TLSF allocator (`insert_free_block`) panics if it is smaller |
| ADC1 | battery ID | `batid_adc_init()` | panics at line 1111 without the ADC |
| TIM5 | PWM / one-pulse (`tim_start`/`tim_stop`) | — | `tim_stop()` waits for CNT == 0 |
| PF10 | **Key 0** (button), falling edge EXTI10 | — | pulling PF10 low logs `key_callback id=0 state=1` |
| PF11 | **Panel TE**, rising edge EXTI11 | — | display task: `HAL_GPIO_Init(GPIOF, PIN_11, IT_RISING)` |
| CRC unit | TouchGFX's ST-MCU check | — | without a working CRC the display task spins forever |
| GFXMMU | 192-block mode, PSRAM buffers `0x602B4C90` / `0x60300C10`, 704 B/line | — | LUTs in flash at `0x081CE6B0` / `0x081CF480` |
| EXTI routing | PA0, PG1, PC2, PF4, PF5, PA7, PF10, PF11 | from SYSCFG_EXTICR | IMR = `0xC96` |
| LPTIM1 | RTOS tick | — | double-read of CNT |

### Firmware behaviour

| Item | Detail |
|------|--------|
| Panic handler | `0x080F6264(name_str, line, arg)`: records the call to `0x200118FC`, raises BASEPRI, arms the IWDG (`0x40003000`), then spins until the watchdog resets |
| Boot display state | After a successful ID read it sends DISPLAY_OFF (0x28) + SLEEP_IN (0x10) (`LCD_OffOnBootup`). The panel init sequence follows when the screen is turned on. |
| Emulator quirk | Renode 1.16 rejects the valid `mov.w Rd, sp` encoding (12 instances). `tools/split_stock_fw.py` rewrites them in the emulator copies only. |
| Current state | With `tools/prepare_stock.py` it mounts the eMMC without formatting and loads the resources and fonts. It also starts Bluetooth, the PMIC and the sensors, reads the panel ID and selects the touch driver. The screen-on path then waits for the touch interrupt. |
| fs-version page | `0x081FF000`: magic `0x0DBDFEEB`, length 24, `fs_ver` 2. If it is missing, the firmware runs fdisk `[600M 180M 2930M]` and formats every volume. |
| Firmware log | Plain text in SRAM, e.g. `[0.376][system :01]fs_init done` |

---

## 4. On-board chips

| Function | Part | Bus | Confidence | Evidence (strings) |
|----------|------|-----|-----------|--------------------|
| Display | **AMOLED over MIPI-DSI**, driver IC unknown | DSI + LTDC (+ GFXMMU, DMA2D) | Confirmed (DSI) | `HAL_DSI_MspInit`, `lcdId=%x`, `lcd device reset`, `read_lcd_id` |
| Touch | **Cypress/Infineon CYTTSP5** (TrueTouch Gen5) | I2C | Confirmed | `CYTTSP5 SysInfo: pnpV=…`, boot/app mode, firmware upgrade |
| Accel + gyro | **ST LSM6DSO** | I2C/SPI | Confirmed | `LSM6DSO`, `lsm6dso_*` |
| Magnetometer | **AKM AK09918** | I2C | Likely | `AK09918`, `COMPASS_TASK` |
| Barometer | **ST LPS27HHW**, or **Goertek SPL1601** as a second source | I2C | Confirmed (both drivers present) | `lps27hhw_i2c_*`, `spl1601_i2c_*` |
| PPG / HR / SpO2 | **Maxim/ADI MAX86171** | I2C/SPI | Confirmed | `max86171_init`, `MAX8617X PPG/SPO2/WEAR` |
| Ambient light | **ams TSL2584TSV** | I2C | Confirmed | `TSL2584tsv id`, `get lux` |
| Fuel gauge | **Maxim MAX1726x** (exact variant unknown) | I2C | Confirmed | `MAX1726X hw version`, `g_batt_id_mv` |
| PMIC / charger | **Maxim MAX14745** at I2C4 0x28: IRQ line, status/int/mask regs A/B/C, thermal-dependent charge voltage (4.40 V / 4.10 V) | I2C4 | Confirmed | `MAX14745 CHG FAILED`, `PMIC: statusA=…`, address seen in emulation |
| Haptics | **Awinic AW86225** at I2C4 0x58, or **TI DRV2625** as a second source | I2C4 | Confirmed (AW86225), Likely (DRV2625) | `aw86225_i2c_read`, `drv2625_vcali` |
| Audio codec | **Cirrus Logic CS47L15** (smart codec with DSP: speaker + mic) | SAI1 (audio) + control bus | Confirmed | `cs47l15_Init/Play/ReadID`, `HAL_SAI1Clk_dump` |
| Microphone | Probably goes through the CS47L15. **DFSDM is not used** (0 references). | — | Likely | `mic record`, `opus init` |
| Wi-Fi + BT/BLE | **Infineon/Cypress CYW43012** combo | Wi-Fi: **SDIO**; BT: **UART (WICED HCI)** | Confirmed | `CYW43012C0 UART WLBGA … Huami lisbon2`, `wwd_bus_sdio_*`, `wiced_hci.c` |
| Bluetooth profiles | BLE GATT/ANCS plus **Classic: HFP, A2DP, AVRCP** | — | Confirmed | `hfp_*`, `A2DP_SRC`, `AVRCP_TG` |
| GNSS | **Sony** GNSS (CXD56xx family, exact part unknown) | UART | Confirmed (vendor) | `sony_gps_init`, `sony_burn_almanac` |
| Storage | **eMMC** + FatFs | SDMMC1 (`0x50062400`) | Confirmed | `stm32l4xx_mmc.c`, `mmc_diskio.c`, `f_mount` |
| Buttons | At least one physical key (short/long press) | GPIO/EXTI | Confirmed | `KEY_EVENT_SHORT_PRESS`, `longkey_action` |
| ADC | In use (probably battery or thermal) | ADC1 | Likely | `HAL_ADC_MspInit` |

---

## 5. STM32L4R9 peripheral addresses (RM0432)

Use these in your own headers and linker scripts, or get them from the official
**CMSIS device header `stm32l4r9xx.h`** or the **SVD** file.

| Bus | Peripheral | Base |
|-----|-----------|------|
| APB1 | TIM2 / TIM3 / TIM4 / TIM5 | `0x40000000` / `0400` / `0800` / `0C00` |
| APB1 | RTC / IWDG | `0x40002800` / `0x40003000` |
| APB1 | SPI2 / SPI3 | `0x40003800` / `0x40003C00` |
| APB1 | USART2 / USART3 / UART4 / UART5 | `0x40004400` / `4800` / `4C00` / `0x40005000` |
| APB1 | I2C1 / I2C2 / I2C3 | `0x40005400` / `5800` / `5C00` |
| APB1 | PWR | `0x40007000` |
| APB1 | LPTIM1 | `0x40007C00` |
| APB1 | LPUART1 / I2C4 | `0x40008000` / `0x40008400` |
| APB1 | LPTIM2 | `0x40009400` |
| APB2 | SYSCFG / EXTI | `0x40010000` / `0x40010400` |
| APB2 | TIM1 / SPI1 / USART1 | `0x40012C00` / `0x40013000` / `0x40013800` |
| APB2 | TIM15 / TIM16 / TIM17 | `0x40014000` / `4400` / `4800` |
| APB2 | SAI1 / SAI2 | `0x40015400` / `0x40015800` |
| APB2 | DFSDM1 | `0x40016000` |
| APB2 | **LTDC / DSI** | `0x40016800` / `0x40016C00` |
| AHB1 | DMA1 / DMA2 / DMAMUX1 | `0x40020000` / `0400` / `0800` |
| AHB1 | RCC / FLASH regs | `0x40021000` / `0x40022000` |
| AHB1 | **DMA2D / GFXMMU** | `0x4002B000` / `0x4002C000` |
| AHB2 | GPIOA … GPIOI | `0x48000000` + 0x400 × n |
| AHB2 | ADC | `0x50040000` |
| AHB2 | RNG | `0x50060800` |
| AHB2 | OCTOSPIM | `0x50061C00` |
| AHB2 | **SDMMC1** | `0x50062400` |
| AHB3 | FMC / OCTOSPI1 regs / OCTOSPI2 regs | `0xA0000000` / `0xA0001000` / `0xA0001400` |

**Still unknown, recover from the init code or a live register dump:** which I2C,
SPI or UART instance each chip uses; every GPIO pin and alternate function; the
DSI lane count and panel timings; the OCTOSPI flash part.

---

## 6. Boot and update security

- The update path calls `sign_verify` (it logs `sign_verify fail ret`) and checks
  CRC and MD5 on the eMMC firmware file. **Do not plan to install custom firmware
  over OTA.**
- The only realistic way in is **SWD** (ST-Link, J-Link or a CMSIS-DAP probe). Read
  the option bytes first:
  - **RDP 0:** dump everything right away (internal 2 MB, external OCTOSPI flash
    and, if possible, eMMC). This dump is your only recovery image.
  - **RDP 1:** flash cannot be read. Dropping to RDP 0 **mass-erases** the chip.
    You lose the stock firmware unless you have a dump from another unit.
  - **RDP 2:** SWD is disabled for good. Nothing can be done on that unit.

---

## 7. Open-source driver starting points

Write drivers from the **datasheets**.

| Chip | Starting point | License |
|------|---------------|---------|
| LSM6DSO | ST `lsm6dso-pid` (STMems_Standard_C_drivers) | BSD-3 |
| LPS27HHW | ST `lps27hhw-pid` | BSD-3 |
| STM32 HAL / CMSIS | ST `STM32CubeL4` (has DSI, LTDC, GFXMMU and OCTOSPI examples for the L4R9I-DISCO board) | BSD-3 |
| CYW43012 Wi-Fi | Infineon **wifi-host-driver (WHD)**, the open successor of WWD. Needs the CYW43012 firmware blob and CLM blob. | Apache-2.0 (blob is binary) |
| CYW43012 BT | BTstack (Cypress chipset support) or the Infineon btstack; needs the `.hcd` patch | BTstack: dual-licensed |
| CYTTSP5 | Linux `drivers/input/touchscreen/cyttsp5.c` | GPL-2.0 |
| AK09918 | Linux `ak8975.c` supports AK09918 (reference), plus the datasheet | GPL-2.0 |
| CS47L15 | Linux `madera` + `cs47l15.c` (reference); the register map is in the datasheet | GPL-2.0 |
| MAX1726x | ADI "ModelGauge m5 EZ" software implementation guide | App note |
| MAX86171 | ADI datasheet and reference code | Vendor |
| AW86225 / DRV2625 | Datasheets (TI's DRV2625 datasheet is complete) | — |
| Display panel | **Hardest part.** The driver IC and its init sequence are undocumented. Recover them from the stock DSI init code (DCS commands) or a logic-analyser capture. | — |
| Sony GNSS | Proprietary protocol and firmware blob; NMEA output may be the only open path | — |

Recommended open stack: **Zephyr** (it supports STM32L4R9, and has drivers for
sensors, FatFs/eMMC, LVGL and BT HCI) or FreeRTOS + **LVGL** in place of TouchGFX.

---

## 8. Bring-up order

1. SWD connection → read IDCODE and option bytes (RDP) → full dump.
2. Clocks (RCC) and a SysTick/LPTIM tick.
3. A debug console: find the UART pins (the stock image uses several UARTs).
4. GPIO: button and haptic motor (the first "it's alive" signal).
5. PMIC and fuel gauge over I2C (keep the battery safe before anything else).
6. OCTOSPI: identify the flash and map it at `0x90000000`.
7. eMMC (SDMMC1) + FatFs.
8. Display: DSI + LTDC + panel init + GFXMMU, then touch (CYTTSP5).
9. Sensors: LSM6DSO, AK09918, LPS27HHW/SPL1601, TSL2584, MAX86171.
10. Audio: SAI1 + CS47L15.
11. CYW43012: BT over UART first (HCI), then Wi-Fi over SDIO.
12. GNSS last.

### Ghidra settings

```
Language:   ARM:LE:32:Cortex (Thumb)
Base:       0x08011000 (file offset 0..0x1ED000)
Entry:      0x0801282C
SVD:        STM32L4R9.svd (SVD-Loader script)
Extra:      map file offset 0x1ED000..end at 0x00000000 (OCTOSPI1 remap)
Start from: HAL_DSI_MspInit, cs47l15_Init, max86171_init, sony_gps_init,
            pmic_init (follow the xrefs to their string pointers)
```

---

## 9. Open questions (need the physical device)

> Register values, the pin map, the panel reset (PB2) and PMIC/haptic settings extracted from the running stock firmware are in [DRIVERS.md](DRIVERS.md#values-taken-from-the-stock-firmware).

- [ ] DEV_ID / exact MCU (L4R9 vs L4S9), and the RDP level
- [ ] Display panel driver IC, DSI lanes, timings, DCS init sequence
- [ ] The full pinout (dump GPIOx MODER/AFR/PUPDR from a running stock unit over SWD)
- [ ] The I2C/SPI instance and address for each sensor
- [ ] OCTOSPI flash part (the code split is now known: section 3)
- [ ] Part numbers of the I2C4 device at 0x20/0x21 and the I2C2 device at 0x45
- [ ] What sits on SPI1/SPI3 (both used as SPI slaves)
- [x] Display panel init sequence: extracted, see docs/DISPLAY.md (verify on hardware)
- [x] Touch controller pins: INT = PG1, XRES = PF13 (from cyttsp5_init)
- [ ] PSRAM part (size: 16 MB, from emulation)
- [ ] Which second-source part your unit has (barometer, haptics)

## Corrections and additions (December 2026)

- **PPG sensor is a Maxim MAX86171**, not an ADI ADPD part: the driver
  functions are `max86171_init`, `max8617x_set_meas_sequence`,
  `could not read max8617x id`; "ADPD" is only a log tag in the firmware.
- **Audio:** the firmware contains ID checks for a Cirrus **CS47L15** codec
  and an NXP **TFA9896** speaker amplifier (`[Audio] ... Device ID (%X).
  Expected %X`), plus "get spk boost error". This strongly suggests a
  speaker; not confirmed on hardware.
- Haptics: besides AW86225 the firmware also has a TI DRV2625 driver
  (probably another hardware revision).
- IMU: two variants are supported, LSM6DSO and ICM40608.
- **RDP risk:** if read-out protection is at level 1, lowering it to level 0
  mass-erases the whole internal flash, **including the 68 KB bootloader**,
  which is not in the `.fw` file. Without a bootloader dump the stock
  firmware cannot be restored. Never lower RDP on the only watch.
- `tools/swd_readonly_check.sh`: read-only SWD check (DEV_ID, flash size,
  UID, RDP from `FLASH_OPTR` 0x40022020; dumps flash only if RDP is level 0).
  Not yet tested on hardware.
- **Public board photos** (to locate SWD pads before opening the watch):
  FCC ID 2AC8UA1969 (Amazfit GTS 2, model A1969, Anhui Huami), internal
  photos published 2021-03-17:
  https://fccid.io/2AC8UA1969/Internal-Photos/Internal-Photos-4912695 and
  https://fccid.io/2AC8UA1969/Internal-Photos/Internal-photo-4912623 .
  SWD on STM32L4: SWDIO = PA13, SWCLK = PA14. Check pads with a multimeter
  (continuity to the MCU pins) on your own unit; board revisions differ.
- Device data locations (from firmware strings, to verify on hardware):
  BLE address derived from the device ID (`use deviceid as bdaddr`; likely
  the STM32 UID, which survives a mass-erase); user data on eMMC
  (`DATA:/data/userdata.bin`); calibration (haptic f0, barometer, PPG DC)
  in a key-value store ("kv-flash") whose location (internal flash or eMMC)
  is still unknown, so back it up before any write.
- Open-source references for later work: Infineon publishes the CYW43012C0
  Bluetooth patch (github.com/Infineon/43012C0, Infineon/bluetooth-freertos);
  open PPG heart-rate methods (TROIKA, WFPV, SpaMa) and sleep actigraphy
  (Cole-Kripke, Sadeh) instead of the proprietary Huami algorithms.
