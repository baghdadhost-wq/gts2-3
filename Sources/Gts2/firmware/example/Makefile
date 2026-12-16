CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

BUILD   := build
TARGET  := $(BUILD)/gts2_example

CFLAGS  := -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 \
           -Os -g3 -std=gnu11 -Wall -Wextra -Werror \
           -ffreestanding -ffunction-sections -fdata-sections
LDFLAGS := -T linker.ld -nostartfiles -Wl,--gc-sections -Wl,-Map=$(TARGET).map \
           --specs=nano.specs --specs=nosys.specs

SRCS    := startup.c main.c clock.c uart.c i2c.c timebase.c display.c gfx.c \
           touch.c key.c irq.c power.c haptic.c
OBJS    := $(SRCS:%.c=$(BUILD)/%.o)

APP     := $(BUILD)/gts2_app

all: $(TARGET).elf $(TARGET).bin

# Image for the stock bootloader: linked at 0x08011000 (UNVERIFIED on a watch,
# see docs/BOOTLOADER.md).
app: $(APP).elf $(APP).bin

$(APP).elf: $(OBJS) linker_app.ld
	$(CC) $(CFLAGS) $(OBJS) $(subst linker.ld,linker_app.ld,$(subst $(TARGET),$(APP),$(LDFLAGS))) -o $@
	$(SIZE) $@

$(APP).bin: $(APP).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS) linker.ld
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)

.PHONY: all app clean
