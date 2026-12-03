# SPDX-License-Identifier: LGPL-2.1-or-later
# GDITEST.EXE: GDI32/VERSION/ADVAPI32/SHELL32 test (also runs on real Windows 98).
OUT := build
all: $(OUT)/GDITEST.EXE
$(OUT)/GDITEST.EXE: gditest.c gditest.rc Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ gditest.c gditest.rc -lkernel32 -lgdi32 -lversion -ladvapi32 -lshell32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
