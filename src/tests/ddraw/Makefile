# SPDX-License-Identifier: LGPL-2.1-or-later
# DDTEST.EXE: DirectDraw clipper test (also runs on real Windows 98).
OUT := build
all: $(OUT)/DDTEST.EXE
$(OUT)/DDTEST.EXE: ddtest.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ ddtest.c -lkernel32 -lddraw
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
