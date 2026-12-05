# SPDX-License-Identifier: LGPL-2.1-or-later
# CRASH.EXE: Win32 console test program (also runs on real Windows 98).
OUT := build
all: $(OUT)/CRASH.EXE $(OUT)/GUARD.EXE
$(OUT)/CRASH.EXE: crash.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ $< -lkernel32
$(OUT)/GUARD.EXE: guard.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ $< -lkernel32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
