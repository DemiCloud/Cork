# SPDX-License-Identifier: LGPL-2.1-or-later
# U32TEST.EXE: USER32 test (also runs on real Windows 98).
OUT := build
all: $(OUT)/U32TEST.EXE
$(OUT)/U32TEST.EXE: u32test.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ u32test.c -lkernel32 -luser32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
