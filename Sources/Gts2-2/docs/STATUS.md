# Project status

Updated: 2026-12-16. Repository: `baghdadhost-wq/Gts2-2` (private),
continued from `baghdadhost-wq/Gts2` with full history.

## Test results (local run, Renode 1.16.1, versions in TOOLCHAIN.lock)

| Suite | Result | Date |
|-------|--------|------|
| `firmware/os/tests/host` (Arabic shaping, bidi, glyphs; LVGL on the host) | **12 / 12 OK** | 2026-12-16 |
| `tests/gts2_os.robot` (GTS2-OS) | **37 / 37 OK** (test 24 re-run alone after a fix to its expected value) | 2026-12-16 |
| `tests/gts2_update.robot` (loader, signed updates, power loss, rollback) | **14 / 14 OK** | 2026-12-16 |
| `tests/gts2_hardware.robot` (bare-metal example firmware) | **34 / 34 OK** (after the shared driver and emulator changes) | 2026-12-16 |
| `tests/stock_firmware.robot` (unmodified stock 4.4.1.1) | **OK** (with the new FLASH, IWDG and clock models) | 2026-12-16 |

CI (GitHub Actions) runs all of these; all jobs passed at commit 6c46c19.

Emulator results are evidence against the model and the datasheets only.
They are **not** evidence that code runs on the watch ([GAPS.md](GAPS.md)).

## Phases

| Phase | State | Evidence |
|-------|-------|----------|
| 0. Environment | Done. Reproducible with `tools/setup_env.sh` | TOOLCHAIN.lock |
| 1. Stock materials | Done: `.fw`, `.res`, `.ft`, `.gps` in `firmware/stock/` (private) | HARDWARE.md §1 |
| 2. Reverse engineering | Largely done; structure confirmed across all 7 releases (2.22.48.01 → 4.4.1.1) | HARDWARE.md, STOCK_FW_HISTORY.md |
| 2b. Merge plan and dangerous parts | Documented | MERGE.md |
| 3. Hardware model | Register/ID level; FLASH erase, IWDG and clock tree added | GAPS.md §2 |
| 4. Emulator | Boot, display, touch, key, storage, sensors (register level), BT HCI | EMULATOR.md |
| 5. Stock firmware on emulator | Boots to its UI from the app entry point; not a full boot | stock_firmware.robot |
| 6. Install / recovery study | Documented from the image only; nothing tried on a watch | BOOTLOADER.md |
| 7. Our OS (GTS2-OS) | FreeRTOS + LVGL; text, Arabic and RTL; settings; watch face and apps; sensors; eMMC storage; BT controller bring-up | [OS.md](OS.md), gts2_os.robot |
| 8. Developer mode | System info, logs, monitor, display/touch/sensor tests, console, WebAssembly app SDK | [OS.md](OS.md), [SDK.md](SDK.md) |
| 9. Updates and recovery | Our loader, Ed25519-signed images, backup + trial + rollback, power loss tested | [UPDATE.md](UPDATE.md), gts2_update.robot |
| 10. Tests | All suites in CI (`.github/workflows/hardware-tests.yml`) and locally | this file |

## Next steps (in order)

1. Bluetooth host stack (NimBLE, Apache-2.0) on the existing HCI transport:
   connections, a GATT service for the console, app install and updates.
2. RTC for wall time across resets; Stop 2 mode in the tickless idle.
3. Step counting from the LSM6DSO pedometer; heart rate (MAX86171) needs
   a model from its datasheet first.
4. Notifications and swipe navigation in the UI.
5. Everything in GAPS.md §1 before any attempt on a real watch.
