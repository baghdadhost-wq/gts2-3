#!/bin/sh
# Build the example firmware with clang + ld.lld (for machines without
# arm-none-eabi-gcc). CI uses the Makefile. Usage: sh build_clang.sh [outdir]
set -e
SRC=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$SRC/build}
mkdir -p "$OUT"
CFLAGS="--target=thumbv7em-none-eabihf -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -Os -g -std=gnu11 -Wall -Wextra -Werror -ffreestanding -fno-builtin -ffunction-sections -fdata-sections"
OBJS=""
for f in startup main clock uart i2c timebase display gfx touch key irq power haptic; do
  clang $CFLAGS -c "$SRC/$f.c" -o "$OUT/$f.o"
  OBJS="$OBJS $OUT/$f.o"
done
ld.lld -T "$SRC/linker.ld" --gc-sections -o "$OUT/gts2_example.elf" $OBJS
echo "built $OUT/gts2_example.elf"
