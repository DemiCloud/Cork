# SPDX-License-Identifier: LGPL-2.1-or-later
# SHTEST.EXE: CORK.SHT framebuffer dump test (run with CORK.SHT = "1 e").
OUT := build
all: $(OUT)/SHTEST.EXE
$(OUT)/SHTEST.EXE: shot.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ $< -lkernel32 -lgdi32 -luser32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
