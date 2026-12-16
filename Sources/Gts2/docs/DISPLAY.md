# GTS 2 display: panel ID, timings and DCS init sequence

Recovered from the stock firmware 4.4.1.1 in two independent ways, and the
two agree:

1. **Statically:** every `HAL_DSI_ShortWrite` (`0x08025FC0`) and
   `HAL_DSI_LongWrite` (`0x08025A28`) call was traced with its constant
   arguments.
2. **In emulation:** the unmodified firmware sent this exact sequence to the
   emulated DSI host (`gts2_dsi_dcs.log`). That happened once the touch
   controller, EXTI, DMA and CRC models were in place. A C version is in
[`firmware/example/panel_gts2.h`](../firmware/example/panel_gts2.h).

> Verify on hardware before relying on it. The sequence is what the stock
> firmware sends, but delays between commands are not visible in the code
> paths read so far (use ≥120 ms after `0x11` SLPOUT, the usual MIPI DCS
> requirement).

## 1. Panel identification

| Step | Packet | Detail |
|------|--------|--------|
| Read ID1 | generic read, 1 param (DT `0x14`), reg `0xDA` | each register is read **twice** and must match |
| Read ID2 | DT `0x14`, reg `0xDB` | |
| Read ID3 | DT `0x14`, reg `0xDC` | |
| Result | `lcdId = ID1<<16 \| ID2<<8 \| ID3` | the stock firmware special-cases **`0x009190`** (`00 91 90`) |

The init path depends on **ID1**: `ID1 == 0` takes path A (the `0x009190`
panel), any other value takes path B (a second panel source).

## 2. Video timings (LTDC, from the init code)

| Field | Value | Meaning |
|-------|-------|---------|
| HorizontalSync / VerticalSync | 1 / 1 | HSYNC/VSYNC width 2 |
| AccumulatedHBP / VBP | 2 / 2 | |
| AccumulatedActiveW / H | 350 / 444 | **348 × 442 active** |
| TotalWidth / TotalHeight | 351 / 445 | |
| Polarities | 0 | active low |
| Layer window (CASET/RASET) | cols 6-353, rows 0-441 | see below |

LTDC is at `0x40016800`. The GFXMMU (`0x4002C000`) is configured with LUTs
stored in flash at `0x081CE6B0` and `0x081CF480`.

## 3. Init sequence, path A (panel `0x009190`)

DT `0x15` = DCS short write, 1 parameter; `0x05` = no parameter; `0x39` = DCS long write.

| # | DT | Cmd | Params | Purpose |
|---|----|-----|--------|---------|
| 1 | 15 | `FE` | `01` | select manufacturer command page 1 |
| 2 | 15 | `28` | `6A` | vendor register (page 1) |
| 3 | 15 | `0A` | `F0` | vendor register (page 1) |
| 4 | 15 | `FE` | `00` | back to the user command set |
| 5 | 15 | `53` | `20` | WRCTRLD: brightness control on |
| 6 | 39 | `2A` | `00 06 01 61` | CASET: columns 6-353 (348 px) |
| 7 | 39 | `2B` | `00 00 01 B9` | RASET: rows 0-441 (442 px) |
| 8 | 39 | `31` | `00 07 01 60` | partial columns (vendor) |
| 9 | 39 | `30` | `00 01 01 B8` | PTLAR: partial rows 1-440 |
| 10 | 05 | `12` | — | PTLON: partial mode on |
| 11 | 05 | `11` | — | SLPOUT: sleep out (then wait ≥120 ms) |
| 12 | 15 | `3A` | `75` | COLMOD: pixel format |
| 13 | 15 | `36` | `02` | MADCTL (only when the firmware's rotation flag is set; **not sent** on this unit/config) |
| 14 | 15 | `FE` | `00` | user command set (after DSI/LTDC reconfiguration) |
| 15 | 39 | `44` | `00 00` | STESL: tearing-effect scanline 0 |
| 16 | 15 | `35` | `02` | TEON: tearing-effect output on |
| 17 | 15 | `FE` | `00` | user command set |
| 18 | 15 | `53` | `20` | WRCTRLD |
| 19 | 15 | `51` | `99` | brightness (boot default `0x99`) |

### Captured in emulation (verbatim `gts2_dsi_dcs.log`)

```
READ  DT=0x14 reg=0xDA -> 0x00     (x2)
READ  DT=0x14 reg=0xDB -> 0x91     (x2)
READ  DT=0x14 reg=0xDC -> 0x90     (x2)
SHORT DT=0x05 cmd=0x28             DISPOFF  (LCD_OffOnBootup)
SHORT DT=0x05 cmd=0x10             SLPIN
SHORT DT=0x15 cmd=0xFE param=0x01
SHORT DT=0x15 cmd=0x28 param=0x6A
SHORT DT=0x15 cmd=0x0A param=0xF0
SHORT DT=0x15 cmd=0xFE param=0x00
SHORT DT=0x15 cmd=0x53 param=0x20
LONG  DT=0x39 cmd=0x2A data=[00 06 01 61]
LONG  DT=0x39 cmd=0x2B data=[00 00 01 B9]
LONG  DT=0x39 cmd=0x31 data=[00 07 01 60]
LONG  DT=0x39 cmd=0x30 data=[00 01 01 B8]
SHORT DT=0x05 cmd=0x12
SHORT DT=0x05 cmd=0x11
SHORT DT=0x15 cmd=0x3A param=0x75
SHORT DT=0x15 cmd=0xFE param=0x00
LONG  DT=0x39 cmd=0x44 data=[00 00]
SHORT DT=0x15 cmd=0x35 param=0x02
SHORT DT=0x15 cmd=0xFE param=0x00
SHORT DT=0x15 cmd=0x53 param=0x20
SHORT DT=0x15 cmd=0x51 param=0x99
```

**Path B** (ID1 ≠ 0) is the same except that step 2 is absent and `51 FF`
(full brightness) follows step 5.

## 4. Runtime commands

| Action | Sequence | Source in firmware |
|--------|----------|--------------------|
| Display on | `51 <brightness>` (DT 15), then `29` (DT 05) | `0x0803B2E0` |
| Display off at boot (`LCD_OffOnBootup`) | `28` (DT 05), `10` (DT 05) | `0x0802E8C8` |
| Tearing-effect output on | `35 02` (DT 15) | `0x0802E954` |
| Brightness | `51 <level>` | several places |
| Always-on / idle mode | `FE 00`, `51 33` or `51 45`, `39` (idle on); `38` (idle off) | `0x08114C60` |
| High-brightness / mode switch | `FE 00`, `53 20`, `FE 05`, ... | `0x08040180` |

## 5. Display pipeline (from the stock firmware)

| Piece | Detail |
|-------|--------|
| TE (tearing effect) | Panel TE pin → **PF11**, `GPIO_MODE_IT_RISING`; the panel gets `44 00 00` + `35 02` |
| DSI | Adapted command mode; each frame is sent by `HAL_DSI_Refresh` (WCR.LTDCEN) |
| LTDC layer 1 | RGB565, 348×442, framebuffer `0x30400000` (GFXMMU virtual buffer 1), pitch 3072 |
| GFXMMU | 192-block mode (CR `0x40`). Physical buffers in PSRAM: B0 `0x602B4C90`, B1 `0x60300C10`, 704 bytes per line |
| GFXMMU LUTs | Flash `0x081CE6B0` (lines 0-441, normal) and `0x081CF480` (vertically flipped, loaded at virtual line 512) |
| Drawing | TouchGFX with DMA2D (Chrom-ART). It checks it runs on an ST MCU through the CRC unit. |
| First screen on a reset watch | Home screen, then the **pairing screen** with a QR code linking to `api-watch.huami.com/.../watchUS?macAddress=...` |

## 6. Reproducing in the emulator

`emulator/peripherals/Gts2Dsi.cs` answers the ID reads with `00 91 90`,
drives TE on PF11 after TEON, completes refreshes, and logs every packet to
`gts2_dsi_dcs.log` (in Renode's working directory). Run
`tools/prepare_stock.py`, then boot `emulator/scripts/stock.resc` for about
12 s of emulated time to reproduce the capture above.

**Frame capture:** on every refresh the model reads LTDC layer 1 and saves
`build/stock/frames/frame_NNNN.raw`. When the layer points into the GFXMMU
virtual window it reads that window directly (virtual pitch 3072 bytes in
192-block mode), because in the emulator the window is plain memory that
the CPU and DMA2D draw into; the LUT translation is the fallback.
`python3 tools/frame_to_png.py build/stock/frames` converts the frames to
PNG.

**Refresh handshake (verified in the stock firmware):**

1. TE rising edge on PF11 → EXTI15_10 (IRQ 40) → `HAL_GPIO_EXTI_Callback`
   (pin 0x800) → flush routine `0x0803EA54`.
2. If the "refresh busy" byte (`0x20002930`) is clear and a frame is
   pending, the routine toggles LTDC `GCR.LTDCEN` and calls
   `HAL_DSI_Refresh` (`0x08025D08`).
3. At the end of the transfer the DSI raises `WISR.ERIF`; the handler on
   **IRQ 78** (`0x0801FD5C`) clears it (`WIFCR = 2`) and calls the
   end-of-refresh routine `0x0803E9F4`, which clears the busy byte.
4. If three TEs pass while busy, the firmware logs a missing end-of-refresh
   and recovers.

The panel signals TE on the GPIO only; `DSI_WISR.TEIF` must stay clear
(`Gts2Dsi.TeOverLink = false`), otherwise IRQ 78 fires forever.

The first frame after boot is black; the next ones show the UI. On a
fresh, unpaired watch that is the phone pairing screen with a QR code
(348x442, RGB565).
