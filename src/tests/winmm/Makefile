# SPDX-License-Identifier: LGPL-2.1-or-later
# MMTEST.EXE: WINMM test (also runs on real Windows 98).
OUT := build
all: $(OUT)/MMTEST.EXE
$(OUT)/MMTEST.EXE: mmtest.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ mmtest.c -lkernel32 -luser32 -lwinmm
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
