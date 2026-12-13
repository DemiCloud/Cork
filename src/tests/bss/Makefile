# SPDX-License-Identifier: LGPL-2.1-or-later
# BSSTEST.EXE: Win32 console test, .bss header patched (PointerToRawData 0).
OUT := build
all: $(OUT)/BSSTEST.EXE
$(OUT)/BSS.EXE: bss.c Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ $< -lkernel32
$(OUT)/BSSTEST.EXE: $(OUT)/BSS.EXE nobss.py
	python3 -I nobss.py $< $@
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
