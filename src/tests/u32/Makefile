# SPDX-License-Identifier: LGPL-2.1-or-later
# U32TEST.EXE: USER32 test (also runs on real Windows 98).
OUT := build
all: $(OUT)/U32TEST.EXE
$(OUT)/u32inj.lib: u32inj.def | $(OUT)
	zig dlltool -m i386 -k -d u32inj.def -l $@
$(OUT)/U32TEST.EXE: u32test.c u32test.rc test.ico test.cur $(OUT)/u32inj.lib Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ u32test.c u32test.rc $(OUT)/u32inj.lib -lkernel32 -luser32 -lgdi32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
