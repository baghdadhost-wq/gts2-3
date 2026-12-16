# Host builds of LVGL with the GTS2-OS configuration.
#   make -C firmware/os/tests/host test      unit tests (Arabic shaping, bidi, glyphs)
#   make -C firmware/os/tests/host           also build render_text (reference frames)
OS      := ../..
LVGL    := $(OS)/third_party/lvgl
BUILD   := build
CC      ?= gcc
CFLAGS  := -O1 -g -std=gnu11 -w -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
           -DGTS2_LV_MEM_ADR=0 -DLV_USE_PRIVATE_API=1 \
           -I$(OS)/include -I$(LVGL) -I$(LVGL)/src

LVGL_SRCS := $(shell find $(LVGL)/src -name '*.c')
FONT_SRCS := $(wildcard $(OS)/fonts/*.c)
LIB_OBJS  := $(LVGL_SRCS:$(LVGL)/%.c=$(BUILD)/lvgl/%.o) $(FONT_SRCS:$(OS)/fonts/%.c=$(BUILD)/fonts/%.o)

all: $(BUILD)/test_arabic $(BUILD)/render_text

test: $(BUILD)/test_arabic
	$(BUILD)/test_arabic

$(BUILD)/lvgl/%.o: $(LVGL)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/fonts/%.o: $(OS)/fonts/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/liblvgl_gts2.a: $(LIB_OBJS)
	ar rcs $@ $^

$(BUILD)/%: %.c $(BUILD)/liblvgl_gts2.a
	$(CC) $(CFLAGS) -Wall $< $(BUILD)/liblvgl_gts2.a -lm -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all test clean
