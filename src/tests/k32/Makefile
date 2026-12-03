# SPDX-License-Identifier: LGPL-2.1-or-later
# K32TEST.EXE: KERNEL32 mem/string test (also runs on real Windows 98).
OUT := build
all: $(OUT)/K32TEST.EXE
$(OUT)/K32TEST.EXE: k32test.c k32test.rc crtdll.def Makefile | $(OUT)
	zig dlltool -d crtdll.def -l $(OUT)/libcrtdll.a -m i386
	zig cc -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ k32test.c k32test.rc -L$(OUT) -lkernel32 -lcrtdll
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
