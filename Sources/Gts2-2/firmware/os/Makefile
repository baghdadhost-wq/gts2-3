# GTS2-OS build.
#   make            build/gts2_os.elf + .bin, linked at 0x08000000 (emulator, no bootloader)
#   make image      build/gts2_os.gimg: linked for the loader's OS slot (0x08021000) and
#                   signed (docs/UPDATE.md). UPDATE_KEY / UPDATE_PUBKEY select the key pair
#                   (default: the public TEST key in keys/test, emulator only).
#   make app        build/gts2_os_app.elf, linked for the stock bootloader (0x08011000)
#   make clean
# Needs the submodules: git submodule update --init --depth 1

CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

BUILD   := build
EX      := ../example
COMMON  := ../common
MONO    := ../third_party/monocypher/src
LVGL    := third_party/lvgl
RTOS    := third_party/FreeRTOS-Kernel
WASM3   := third_party/wasm3/source

ARCH    := -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
CFLAGS_COMMON := $(ARCH) -Os -g3 -std=gnu11 -ffreestanding -ffunction-sections -fdata-sections \
           -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -DGTS2_LV_MEM_ADR=0x60200000u \
           -Iinclude -Isrc -I$(EX) -I$(COMMON) -I$(MONO) -I$(LVGL) -I$(LVGL)/src \
           -I$(RTOS)/include -I$(RTOS)/portable/GCC/ARM_CM4F -I$(WASM3)
# Our code: strict. Third-party code: their own warnings are not ours to fix.
CFLAGS_OWN := $(CFLAGS_COMMON) -Wall -Wextra -Werror -Wno-missing-field-initializers
CFLAGS_3RD := $(CFLAGS_COMMON) -w -DNDEBUG

UPDATE_KEY    ?= ../../keys/test/update_test_key.pem
UPDATE_PUBKEY ?= ../../keys/test/update_test_key.pub
BUILD_NUMBER  ?= 1
EXTRA_CFLAGS  ?=
CFLAGS_OWN += -DGTS2_BUILD_NUMBER=$(BUILD_NUMBER) $(EXTRA_CFLAGS)

LDFLAGS := -nostartfiles -Wl,--gc-sections --specs=nano.specs --specs=nosys.specs -lm

# Shared bare-metal drivers from the example firmware.
EX_SRCS := startup.c clock.c uart.c i2c.c timebase.c display.c gfx.c touch.c key.c irq.c power.c haptic.c
OWN_SRCS := $(wildcard src/*.c src/ui/*.c src/sdk/*.c src/drivers/*.c src/apps/*.c) $(wildcard fonts/*.c)
COMMON_SRCS := crc32.c record.c image.c
MONO_SRCS := monocypher.c optional/monocypher-ed25519.c
RTOS_SRCS := tasks.c queue.c list.c timers.c event_groups.c stream_buffer.c \
             portable/GCC/ARM_CM4F/port.c portable/MemMang/heap_4.c
LVGL_SRCS := $(shell find $(LVGL)/src -name '*.c')
# wasm3 core only (no WASI / libc / tracer); its allocations go to the LVGL heap in PSRAM.
WASM3_SRCS := m3_bind.c m3_code.c m3_compile.c m3_core.c m3_emit.c m3_env.c m3_exec.c m3_function.c \
              m3_info.c m3_module.c m3_parse.c
WASM3_FLAGS := -Dcalloc=gts2_wasm_calloc -Drealloc=gts2_wasm_realloc -Dfree=gts2_wasm_free \
               -Dd_m3MaxLinearMemoryPages=1 -Dd_m3VerboseErrorMessages=0 -Dd_m3LogOutput=0

OBJS := $(BUILD)/update_key.o \
        $(EX_SRCS:%.c=$(BUILD)/ex/%.o) \
        $(COMMON_SRCS:%.c=$(BUILD)/common/%.o) \
        $(MONO_SRCS:%.c=$(BUILD)/mono/%.o) \
        $(OWN_SRCS:%.c=$(BUILD)/own/%.o) \
        $(RTOS_SRCS:%.c=$(BUILD)/rtos/%.o) \
        $(WASM3_SRCS:%.c=$(BUILD)/wasm3/%.o) \
        $(LVGL_SRCS:$(LVGL)/%.c=$(BUILD)/lvgl/%.o)

TARGET := $(BUILD)/gts2_os
APP    := $(BUILD)/gts2_os_app
SLOT   := $(BUILD)/gts2_os_slot

all: $(TARGET).elf $(TARGET).bin

app: $(APP).elf $(APP).bin

image: $(BUILD)/gts2_os.gimg

$(SLOT).elf: $(OBJS) $(BUILD)/os_slot.ld
	$(CC) $(ARCH) $(OBJS) -T $(BUILD)/os_slot.ld $(LDFLAGS) -Wl,-Map=$(SLOT).map -o $@
	$(SIZE) $@

$(BUILD)/gts2_os.gimg: $(SLOT).bin $(UPDATE_KEY)
	python3 ../../tools/gts2_image.py sign --key $(UPDATE_KEY) $< $@

$(BUILD)/ex/%.o: $(EX)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_OWN) -c $< -o $@

$(BUILD)/update_key.c: $(UPDATE_PUBKEY)
	@mkdir -p $(BUILD)
	python3 ../../tools/gts2_image.py pubc $< $@

$(BUILD)/update_key.o: $(BUILD)/update_key.c
	$(CC) $(CFLAGS_OWN) -c $< -o $@

$(BUILD)/common/%.o: $(COMMON)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_OWN) -c $< -o $@

$(BUILD)/mono/%.o: $(MONO)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_3RD) -c $< -o $@

$(BUILD)/own/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_OWN) -c $< -o $@

$(BUILD)/own/fonts/%.o: fonts/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_3RD) -c $< -o $@

$(BUILD)/rtos/%.o: $(RTOS)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_3RD) -c $< -o $@

$(BUILD)/wasm3/%.o: $(WASM3)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_3RD) $(WASM3_FLAGS) -c $< -o $@

$(BUILD)/lvgl/%.o: $(LVGL)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS_3RD) -c $< -o $@

$(BUILD)/%.ld: os.ld.in
	@mkdir -p $(BUILD)
	$(CC) -E -P -x c $(LDDEFS) $< -o $@

$(BUILD)/os.ld: LDDEFS := -DFLASH_BASE=0x08000000 -DFLASH_SIZE=2048K -DBOOT_HEADER=0 -DIMAGE_HEADER=0
$(BUILD)/os_app.ld: LDDEFS := -DFLASH_BASE=0x08011000 -DFLASH_SIZE=1980K -DBOOT_HEADER=1 -DIMAGE_HEADER=0
$(BUILD)/os_slot.ld: LDDEFS := -DFLASH_BASE=0x08021000 -DFLASH_SIZE=1916K -DBOOT_HEADER=0 -DIMAGE_HEADER=1

$(TARGET).elf: $(OBJS) $(BUILD)/os.ld
	$(CC) $(ARCH) $(OBJS) -T $(BUILD)/os.ld $(LDFLAGS) -Wl,-Map=$(TARGET).map -o $@
	$(SIZE) $@

$(APP).elf: $(OBJS) $(BUILD)/os_app.ld
	$(CC) $(ARCH) $(OBJS) -T $(BUILD)/os_app.ld $(LDFLAGS) -Wl,-Map=$(APP).map -o $@
	$(SIZE) $@

%.bin: %.elf
	$(OBJCOPY) -O binary $< $@

# Images for tests/gts2_update.robot: build 1, build 2, and build 3 that
# hangs at boot (never confirms). Signed with the TEST key.
test-images:
	$(MAKE) BUILD=build/test/v1 BUILD_NUMBER=1 image
	$(MAKE) BUILD=build/test/v2 BUILD_NUMBER=2 image
	$(MAKE) BUILD=build/test/v3hang BUILD_NUMBER=3 EXTRA_CFLAGS=-DGTS2_TEST_HANG_AT_BOOT image
	# v2 signed with a fresh key the loader does not know (test 05 of
	# gts2_update.robot). Made here, because the tests' Python may lack
	# the cryptography package.
	rm -rf build/test/otherkey && mkdir -p build/test/otherkey
	python3 ../../tools/gts2_image.py keygen build/test/otherkey
	python3 ../../tools/gts2_image.py sign --key build/test/otherkey/update_key.pem \
		build/test/v2/gts2_os_slot.bin build/test/otherkey/gts2_os.gimg

clean:
	rm -rf $(BUILD)

.PHONY: all app image test-images clean
