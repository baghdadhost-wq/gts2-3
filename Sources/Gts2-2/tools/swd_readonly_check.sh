#!/usr/bin/env bash
# swd_readonly_check.sh - read-only SWD inspection of an Amazfit GTS 2.
#
# NOT YET TESTED ON HARDWARE. Review it before use.
#
# What it does (reads only; no flash, option-byte or register writes):
#   1. DBGMCU_IDCODE  0xE0042000  -> DEV_ID (0x470 = STM32L4R/L4S), revision
#   2. Flash size     0x1FFF75E0  -> KB of internal flash
#   3. Unique ID      0x1FFF7590  -> 96-bit UID
#   4. FLASH_OPTR     0x40022020  -> RDP level (low byte):
#                       0xAA = level 0 (open), 0xCC = level 2, other = level 1
#   5. Only if RDP = 0xAA: dump the 2 MB internal flash (bootloader included)
#
# It does not reset or halt the CPU; reads go through the debug port while
# the watch runs. It never unlocks, never changes RDP, never mass-erases.
#
# WIRING (important): connect SWDIO (PA13), SWCLK (PA14) and GND. Connect the
# probe's VREF/VTref to the watch's 3V3 only as a voltage SENSE input. Do NOT
# let the probe supply power to the watch while the battery is connected
# (on ST-Link clones the "3.3V" pin is an output: leave it unconnected).
#
# Usage: OPENOCD_IFACE=interface/stlink.cfg ./tools/swd_readonly_check.sh [outdir]
set -euo pipefail
OUT="${1:-gts2_swd_$(date +%Y%m%d_%H%M%S)}"
IFACE="${OPENOCD_IFACE:-interface/stlink.cfg}"
TARGET="${OPENOCD_TARGET:-target/stm32l4x.cfg}"
mkdir -p "$OUT"

ocd() {
    openocd -f "$IFACE" -c "transport select hla_swd" -c "adapter speed 500" \
        -f "$TARGET" -c "init" "$@" -c "shutdown" 2>&1
}
# stlink uses hla_swd; other probes (cmsis-dap, jlink) use plain swd.
case "$IFACE" in *stlink*) ;; *) ocd() {
    openocd -f "$IFACE" -c "transport select swd" -c "adapter speed 500" \
        -f "$TARGET" -c "init" "$@" -c "shutdown" 2>&1
}; esac

echo "[1-4] identification and protection level"
ocd -c "mdw 0xE0042000" -c "mdh 0x1FFF75E0" -c "mdw 0x1FFF7590 3" -c "mdw 0x40022020" \
    | tee "$OUT/ident.txt"

idcode=$(grep -i '^0xe0042000:' "$OUT/ident.txt" | awk '{print $2}')
optr=$(grep -i '^0x40022020:' "$OUT/ident.txt" | awk '{print $2}')
if [ -z "$optr" ] || [ -z "$idcode" ]; then
    echo "!! Could not read the registers. Check wiring and power. Nothing was dumped."
    exit 1
fi
devid=$(( 0x$idcode & 0xFFF ))
rdp=$(( 0x$optr & 0xFF ))
printf 'DEV_ID = 0x%03X (%s)\n' "$devid" "$([ $devid -eq $((0x470)) ] && echo 'STM32L4R/L4S' || echo 'NOT L4R/L4S - stop and check')"
printf 'RDP    = 0x%02X -> ' "$rdp"
case $rdp in
    $((0xAA))) echo "level 0 (open)";;
    $((0xCC))) echo "level 2 (debug permanently disabled)";;
    *)         echo "level 1 (flash read blocked)";;
esac | tee -a "$OUT/ident.txt"

if [ "$rdp" -ne $((0xAA)) ]; then
    echo "Flash is protected: no dump attempted. Do NOT lower RDP: it erases the"
    echo "whole internal flash, including the bootloader (not in the .fw file)."
    exit 0
fi

echo "[5] dumping 2 MB internal flash (read only)"
ocd -c "dump_image $OUT/internal_flash_0x08000000.bin 0x08000000 0x200000" | tee "$OUT/dump.txt"
sha256sum "$OUT/internal_flash_0x08000000.bin" | tee -a "$OUT/dump.txt"
echo "Keep this file safe and offline. It contains the bootloader."
