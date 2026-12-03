# SPDX-License-Identifier: LGPL-2.1-or-later
# GLIB.DLL and DLLTEST.EXE: Win32 DLL loading test (also runs on real Windows 98).
OUT := build
CFLAGS := -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib
all: $(OUT)/GLIB.DLL $(OUT)/DLLTEST.EXE
$(OUT)/GLIB.DLL: glib.c glib.def Makefile | $(OUT)
	zig cc $(CFLAGS) -shared -Wl,--entry=DllMain@12 -Wl,--subsystem,windows,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ glib.c glib.def -lkernel32
$(OUT)/DLLTEST.EXE: dlltest.c $(OUT)/GLIB.DLL Makefile | $(OUT)
	zig cc $(CFLAGS) -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ dlltest.c $(OUT)/glib.lib -lkernel32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
