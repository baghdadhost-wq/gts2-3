# The GTS 2 emulator: what it is and what it is not

## What is modelled

| Part | Model | Fidelity |
|------|-------|----------|
| Cortex-M4F CPU, NVIC, SysTick | Renode built-in | High |
| Flash 2 MB, SRAM 640 KB, OCTOSPI windows, 0x0 remap window, FMC PSRAM (8 MB) | Memory | High (as plain memory) |
| LPTIM1, LPTIM2 | `STM32L0_LpTimer` (same IP) | Good |
| USART1-3, UART4-5, LPUART1 | `STM32F7_USART` (same v2 IP) | High |
| I2C1-4 | `STM32F7_I2C` (same v2 IP) | Good. **NACK is not modelled**, so drivers must use timeouts. |
| GPIO A-I | `STM32_GPIOPort` | Good |
| TIM2, TIM3, RNG | Renode built-in | Good |
| RCC, PWR, FLASH, RTC, SYSCFG, EXTI, DMA, CRC, FMC, DBGMCU | Python register stubs | Low: reads back what was written; clocks report "ready" |
| DSI + panel | C# model (`Gts2Dsi.cs`) | ID reads, DCS log, TE on PF11 at 60 Hz after TEON, end-of-refresh interrupt (IRQ 78, see below), frame capture |
| DMA2D | C# model (`Gts2Dma2d.cs`) | Good: M2M, PFC, blend, R2M, CLUT load, all input/output formats; interrupt line follows ISR & CR enables |
| CRC | Renode `STM32_CRC` | Good. Required by TouchGFX's ST-MCU check. |
| LTDC | C# model (`Gts2Ltdc.cs`) | Registers, reload (SRCR), line/reload interrupts after each DSI frame |
| GFXMMU | Python register stub | Registers only; the virtual window 0x30000000 is plain memory |
| SDMMC1 + eMMC | C# model (`Gts2Sdmmc.cs`) | Good: CMD set, R1/R2/R3, EXT_CSD, FIFO and IDMA transfers, IRQ, sparse storage, optional raw image (`LoadImage`/`SaveImage`) |
| OCTOSPI | Python stub | Low. It logs commands. |
| CYW43012 Bluetooth (HCI over USART2) | C# model (`Gts2HciController.cs`) | Command Complete for every command, realistic replies for the common reads |
| SPI1-3 | `STM32SPI` + `Gts2SpiDevice` traffic logger | Master mode only. The stock firmware's slave mode is not supported. |
| TIM5 | Python one-pulse stub | CNT reads 0 |
| Bit-banding | Renode `BitBanding` | High |
| EXTI | Renode `STM32F4_EXTI` (same bank-1 layout) | Good. Fixed routing taken from the stock firmware (PA0, PG1, PC2, PF4, PF5, PA7, PF10, PF11). |
| DMA1/DMA2 | C# model (`Gts2Dma.cs`) | Good. Requests are derived from CPAR (I2C/USART/SPI/ADC flags); TC/HT IRQs, CIRC, PINC/MINC. |
| CYTTSP5 touch | C# model (`Gts2Cyttsp5.cs`) | HID descriptor, PIP GET_SYSINFO with matching versions, sentinel on XRES (PF13), INT on PG1 |
| LSM6DSO, LPS27HHW, AK09918, MAX1726x, TSL2584, CYTTSP5, plus I2C4 devices at 0x20/0x28 | `Gts2I2CDevice` register file | IDs are correct; measurement data is static (0) |

## Not modelled

- the AMOLED panel itself and its driver IC;
- the CYW43012 Wi-Fi side, CS47L15 (audio), MAX86171 (PPG) and the Sony GNSS (the PMIC, haptics, fuel gauge and touch are register files with no behaviour);
- the real pin assignment of every chip (all bus/address choices are **assumptions**).

## What "the tests pass" means

- **Pass:** your firmware boots on an STM32L4R9, uses correct register
  addresses, does not crash, and talks to each modelled chip correctly
  *according to the datasheet*.
- **It does NOT prove** your firmware will run on the watch. Clock trees, pin
  muxing, power sequencing, timing and every unmodelled chip are only
  verified on real hardware over SWD.

## Running locally

1. Install Renode 1.16 (https://renode.io) and the ARM GCC toolchain.
2. Build the example firmware:

   ```bash
   make -C firmware/example
   ```

3. Run the hardware tests on the example firmware:

   ```bash
   renode-test tests/gts2_hardware.robot
   ```

4. Run the same tests on your own firmware:

   ```bash
   GTS2_FIRMWARE=/path/to/your.elf renode-test tests/gts2_hardware.robot
   ```

5. For an interactive run with a UART window:

   ```bash
   renode emulator/scripts/run.resc
   ```

### Stock firmware (reverse engineering)

The stock image and its resource files live in `firmware/stock/`. They are
kept in the repository only because it is private.

```bash
python3 tools/prepare_stock.py          # split code + build the eMMC image (build/stock/)
renode emulator/scripts/stock.resc      # interactive
renode-test tests/stock_firmware.robot  # automated milestones
```

What `prepare_stock.py` builds:

- `internal.bin` (at `0x08011000`) and `external.bin` (at `0x0`), with the
  Renode instruction workaround applied;
- `emmc.img`: a sparse 3.7 GB eMMC. It holds the firmware's own partition
  table and FAT volumes (from `emulator/emmc/formatted.sectors.gz`, 66 KB),
  plus `SYSTEM:/res/base_res.bin`, `inc_res.bin` and `font.bin`.

`stock.resc` also presets the filesystem-version page at `0x081FF000`.
Without it the firmware repartitions and formats the eMMC on every boot.

**The firmware log:** the stock firmware keeps its log as text in SRAM.
After a run, `sysbus.sram DumpBinary @ram.bin` followed by
`strings ram.bin | grep '^\['` shows lines like
`[0.376][system :01]fs_init done`. That is the fastest way to see how far it
got and why.

How far it gets today: storage, resources and FreeType fonts, Bluetooth
patchram download, PMIC, sensors and the panel ID. The **touch controller
handshake completes** (`CYTTSP5 no need upgrade`, `ts_pass`), followed by
`ts_enable`, the ambient-light sensor and font/language setup in the display
task.

After that the user interface starts. With the resources installed the way
the watch stores them (see below) `is_resouce_match` passes, the firmware
extracts the watch faces and font caches from `inc_res`, and opens home page
10: the **language selection list**, fully drawn (text, arrows). Tapping
"English" (`Touch 165 152`) switches the UI to English and opens the phone
pairing screen ("Download the App and bind the watch" with a QR code that
decodes to the bind URL in the firmware log). The display path works end to
end (TouchGFX → DMA2D → GFXMMU → LTDC → DSI): frames are captured to
`build/stock/frames/`, and `tools/frame_to_png.py build/stock/frames`
converts them to PNG. In CI the PNGs are part of the `stock-firmware-report`
artifact.

**Fuel gauge in the stock run:** the MAX1726x model reports DevName 0x4031,
so the stock driver runs its full initialisation: it writes the battery
model (registers 0x80–0x9F) and then fails to verify it
(`maxim_max1726x_initialize_full_ini ... error`), because the model does not
implement the chip's model lock/unlock behaviour. The boot continues; this
is a known emulator limitation, not a firmware problem. It also delays boot
slightly, so timing-dependent log lines (e.g. `free type font`) are not used
as test milestones.

**Resource format** (`tools/huami_res.py`, `tools/emmc_image.py`):

- `NEWTON_W_*.res` in the update package is a chain of **QuickLZ level-3
  blocks** (9-byte header: flags `0x4F`, u32 compressed size including the
  header, u32 decompressed size `0x1000`), followed by a short stored tail.
  This is what the firmware's DFU tool (`bx_dfu_decompress_file`,
  ~0x080D9600) decompresses. `huami_res.py unpack` reproduces it
  (inc_res 3.8 MB → 16.0 MB, base_res 11.3 MB → 53.9 MB).
- The decompressed file starts with `NERES`, version byte, then four `FF`
  bytes. The watch writes `E8 09 1A D7` there once the resource is verified;
  `is_resouce_match` only accepts regions with that mark. The font (`NEZK`,
  not compressed) gets the same mark.
- `inc_res` contains sub-packages `LANGUAGE` (at the data offset stored in
  the header, 0x65A904), `DIAL`, `FTCACHE` and `INCFONT`. When the flag byte
  at offset 0x13 is 1 the firmware extracts them at boot into
  `SYSTEM:/res/dial/`, `/res/fontcache/` and `/res/fontinc/`.
- The firmware reads the resource regions through virtual addresses
  0xA0000000 (base_res), 0xA9000000 (inc_res) and 0xAB000000 (font).
- Many log messages use the `[I]` level, which the firmware does not print;
  hook the log function at 0x0801121C to see them.

**Input:**

- Touch: `sysbus.i2c2.cyttsp5 Touch X Y` (screen pixels, 0..347 × 0..441;
  call again to move the finger) and `sysbus.i2c2.cyttsp5 Release`. The
  model sends standard CYTTSP5 touch reports; the panel is mounted rotated,
  the stock driver maps screen_x = raw_y and screen_y = 442 − raw_x.
- Button: `sysbus.gpioPortF OnGPIO 10 false` presses key 0, `true` releases
  it (the firmware logs `key_irq_handle, id=0`).

Interrupt numbers that matter for the display (from the stock vector table):
IRQ 40 (EXTI15_10, panel TE on PF11) starts a refresh; IRQ 78 is the DSI
interrupt (its handler reads `DSI_WISR.ERIF` and finishes the refresh); IRQ
90 is DMA2D. TouchGFX enables and disables these three together.

Useful monitor commands:

- `sysbus.i2c2.cyttsp5 ResetChip` makes the touch controller send a sentinel.
