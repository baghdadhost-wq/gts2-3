# Gaps

What is not modelled, not done, or not proven. A test that passes against
a gap below says nothing about the real watch. Updated 2026-12-16.

## 1. The watch itself

Nothing in GTS2-OS or gts2-boot has run on a watch. Before that:

- The stock bootloader's checks before it starts 0x08011000 are unknown
  ([BOOTLOADER.md](BOOTLOADER.md)): it may refuse an image without Huami's
  signature. Only a dump of the real bootloader answers this.
- Installing needs SWD and a backup of the watch (flash, OCTOSPI, eMMC).
  That is the owner's decision and was not part of this work.
- Pins not known yet: debug UART, USART2 (Bluetooth) and BT_REG_ON, I2C1
  (the LSM6DSO is probably on SPI on the watch), the eMMC supply.
- PSRAM FMC timings are assumed to be set by the stock bootloader.
- Option bytes (RDP, DBANK) of the watch are unknown; the FLASH model
  reports RDP 0 and DBANK = 1.

## 2. Emulator models

| Area | Current model | Missing | Closable without hardware? |
|------|---------------|---------|----------------------------|
| RCC | Register stub; **HCLK is computed from the registers and drives SysTick** | PLL lock times, clock security | Partly |
| FLASH interface | **Unlock keys, page/mass erase, DBANK geometry, PGSERR, lock** | Rejecting programming without PG or over non-erased data; erase/program time | Partly (needs a write hook on the flash memory) |
| IWDG | Renode's STM32 model (resets the machine) | LSI tolerance | No |
| PWR, SYSCFG, RTC, DMAMUX, OCTOSPI, FMC, ADC, DBGMCU | Register stubs | Behaviour (RTC counting, low-power modes) | RTC counting: yes (RM0432) |
| GFXMMU | Registers only | LUT translation | Yes |
| Display | Synthetic 60 Hz TE | Real refresh timing | No |
| LSM6DSO, AK09918, LPS27HHW | Register files: data and status set by tests | Realistic motion, FIFO, interrupts | Data format yes, realistic values no |
| MAX1726x, MAX14745 | Register files | ModelGauge, charger state machine | Partly |
| CYW43012 Bluetooth | Answers HCI commands with Command Complete | Patchram, LE connections, any radio behaviour | Partly |
| GNSS, audio, PPG | Not modelled | Everything | No / partly (datasheets) |
| Stock bootloader | Not available; a reset macro jumps to 0x08011000 | What it really checks | No |

## 3. GTS2-OS

| Area | Done | Not done |
|------|------|----------|
| Kernel | FreeRTOS, tickless idle on LPTIM1, crash record (RAM + eMMC) | Stop 2 mode; MPU protection between tasks |
| UI | LVGL, watch face, launcher, settings, battery, about, sensors | Swipe gestures, notifications, animations; DMA2D acceleration in LVGL |
| Arabic | Contextual letter forms, lam-alef, RTL layout, Iraqi month names, pixel-identical to LVGL on the host | Harakat (diacritics) placement; LVGL picks RTL when a text holds *any* Arabic letter (Unicode uses the first strong letter); Arabic-Indic digits option |
| Sensors | Datasheet register access and scales, power-down when unused | Step counting, heart rate (MAX86171), compass calibration |
| Storage | eMMC driver (1-bit, polling), two-copy records, crash log | 4/8-bit bus, DMA, a file system for user files |
| Bluetooth | HCI transport, controller bring-up, LE advertising | Host stack (NimBLE planned): no connections, no GATT, no pairing; patchram not available |
| Developer mode | System info, logs, monitor, display/touch/sensor tests, console | Remote debugging over Bluetooth |
| App SDK | WebAssembly sandbox, permissions with user consent, install over console | Install over Bluetooth; signed apps; interrupting a loop that makes no calls |
| Updates | Signed images, staging/backup slots, journal, trial boots, rollback, recovery, watchdog | Update over Bluetooth (console only); anti-rollback beyond "newer version" |
| Time | Software wall clock from LPTIM2 | RTC (keeps time over reset and Stop modes) |
| Power | Display off on timeout, interrupt-driven input, sensors off when unused | Measured current (needs the watch); haptics waveform library |

## 4. Open hardware questions

Kept in [HARDWARE.md section 9](HARDWARE.md#9-open-questions-need-the-physical-device).
