# gts2-boot, the GTS2-OS loader (docs/UPDATE.md).
#   make        build/gts2_boot.elf + .bin, linked at 0x08011000 with the stock bootloader's header
# UPDATE_PUBKEY selects the public key built in (default: the public TEST key, emulator only).
CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

BUILD   := build
EX      := ../example
COMMON  := ../common
OSSRC   := ../os/src
MONO    := ../third_party/monocypher/src
UPDATE_PUBKEY ?= ../../keys/test/update_test_key.pub

ARCH    := -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
CFLAGS  := $(ARCH) -Os -g3 -std=gnu11 -ffreestanding -ffunction-sections -fdata-sections \
           -I. -I$(EX) -I$(COMMON) -I$(OSSRC) -I$(MONO) -Wall -Wextra -Werror
LDFLAGS := -nostartfiles -Wl,--gc-sections --specs=nano.specs --specs=nosys.specs

SRCS := main.c flash.c
EX_SRCS := startup.c clock.c uart.c timebase.c
COMMON_SRCS := crc32.c record.c image.c
OBJS := $(BUILD)/update_key.o $(SRCS:%.c=$(BUILD)/%.o) $(EX_SRCS:%.c=$(BUILD)/ex/%.o) \
        $(COMMON_SRCS:%.c=$(BUILD)/common/%.o) $(BUILD)/emmc.o \
        $(BUILD)/mono/monocypher.o $(BUILD)/mono/monocypher-ed25519.o

TARGET := $(BUILD)/gts2_boot

all: $(TARGET).elf $(TARGET).bin

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/ex/%.o: $(EX)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/common/%.o: $(COMMON)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/emmc.o: $(OSSRC)/drivers/emmc.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/mono/%.o: $(MONO)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -Wall -Wextra -Werror,$(CFLAGS)) -w -DNDEBUG -c $< -o $@

$(BUILD)/mono/monocypher-ed25519.o: $(MONO)/optional/monocypher-ed25519.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -Wall -Wextra -Werror,$(CFLAGS)) -w -DNDEBUG -c $< -o $@

$(BUILD)/update_key.c: $(UPDATE_PUBKEY)
	@mkdir -p $(BUILD)
	python3 ../../tools/gts2_image.py pubc $< $@

$(BUILD)/update_key.o: $(BUILD)/update_key.c
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/boot.ld: ../os/os.ld.in
	@mkdir -p $(BUILD)
	$(CC) -E -P -x c -DFLASH_BASE=0x08011000 -DFLASH_SIZE=64K -DBOOT_HEADER=1 -DIMAGE_HEADER=0 $< -o $@

$(TARGET).elf: $(OBJS) $(BUILD)/boot.ld
	$(CC) $(ARCH) $(OBJS) -T $(BUILD)/boot.ld $(LDFLAGS) -Wl,-Map=$(TARGET).map -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
