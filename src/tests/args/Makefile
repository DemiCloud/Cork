# SPDX-License-Identifier: LGPL-2.1-or-later
# ARGTEST.EXE: Win32 console test of the command line under START /W.
OUT := build
all: $(OUT)/ARGTEST.EXE
$(OUT)/ARGTEST.EXE: args.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ $< -lkernel32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
