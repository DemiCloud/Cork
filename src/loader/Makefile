# SPDX-License-Identifier: LGPL-2.1-or-later
# LOADER.EXE: a 32-bit PE image the DPMI stub (src/stub) loads and calls.
OUT := build
CFLAGS := -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -fno-stack-protector -nostdlib
LDFLAGS := -Wl,--image-base=0x60000000 -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0

all: $(OUT)/LOADER.BIN

$(OUT)/LOADER.BIN: $(OUT)/LOADER.EXE mkbin.py
	python3 -I mkbin.py $< $@

$(OUT)/LOADER.EXE: loader.c Makefile | $(OUT)
	zig cc $(CFLAGS) $(LDFLAGS) -o $@ $<
	@! objdump -d $@ | grep -qiE "\bcmov|xmm" || (echo "CMOV/SSE in output" && false)

$(OUT):
	mkdir -p $@

clean:
	rm -rf $(OUT)

.PHONY: all clean
