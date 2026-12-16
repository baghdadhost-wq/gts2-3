# GTS2-OS app SDK: build the example apps into installable packages.
#   make -C firmware/os/sdk          -> build/*.wasm and build/*.gapp
# Needs clang with the wasm32 target and wasm-ld (Ubuntu: clang lld).
CLANG   ?= clang
PACK    := python3 ../../../tools/gts2_app_pack.py
BUILD   := build
CFLAGS  := --target=wasm32 -O2 -nostdlib -ffreestanding -Iinclude -Wall -Wextra -Werror
LDFLAGS := -Wl,--no-entry -Wl,-z,stack-size=4096 -Wl,--initial-memory=65536 \
           -Wl,--max-memory=65536 -Wl,--strip-all

all: $(BUILD)/counter.gapp $(BUILD)/level.gapp $(BUILD)/spin.gapp

$(BUILD)/%.wasm: examples/%.c include/gts2_app.h
	@mkdir -p $(BUILD)
	$(CLANG) $(CFLAGS) $(LDFLAGS) $< -o $@

$(BUILD)/counter.gapp: $(BUILD)/counter.wasm
	$(PACK) --name Counter --version 1 $< $@

$(BUILD)/level.gapp: $(BUILD)/level.wasm
	$(PACK) --name Level --version 1 --perms sensors $< $@

$(BUILD)/spin.gapp: $(BUILD)/spin.wasm
	$(PACK) --name Spin --version 1 $< $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
