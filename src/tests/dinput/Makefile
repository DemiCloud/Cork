# SPDX-License-Identifier: LGPL-2.1-or-later
# DITEST.EXE: Win32 console test, buffered DirectInput keyboard data.
OUT := build
all: $(OUT)/DITEST.EXE
$(OUT)/dinput.lib: dinput.def | $(OUT)
	zig dlltool -m i386 -k -d dinput.def -l $@
$(OUT)/user32.lib: user32.def | $(OUT)
	zig dlltool -m i386 -k -d user32.def -l $@
$(OUT)/DITEST.EXE: ditest.c $(OUT)/dinput.lib $(OUT)/user32.lib Makefile | $(OUT)
	zig cc -target x86-windows-gnu -mcpu=pentium -O2 -ffreestanding -nostdlib \
	  -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ ditest.c $(OUT)/dinput.lib $(OUT)/user32.lib -lkernel32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
