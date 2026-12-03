# SPDX-License-Identifier: LGPL-2.1-or-later
# GLIB.DLL, GLIB2/3, GDYN, GEXE, GPATH, GPATH2 and DLLTEST.EXE: Win32 DLL loading test
# (also runs on real Windows 98). GLIB and GLIB2/3 share a preferred base on purpose.
OUT := build
CFLAGS := -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -nostdlib
DLLFLAGS := -shared -Wl,--entry=DllMain@12 -Wl,--subsystem,windows,--major-subsystem-version,4,--minor-subsystem-version,0
GX := GLIB2 GLIB3 GDYN GEXE GPATH GPATH2
all: $(OUT)/GLIB.DLL $(foreach d,$(GX),$(OUT)/$(d).DLL) $(OUT)/DLLTEST.EXE
$(OUT)/GLIB.DLL: glib.c glib.def Makefile | $(OUT)
	zig cc $(CFLAGS) $(DLLFLAGS) -o $@ glib.c glib.def -lkernel32
# per-DLL tag and value for the generic source gx.c
VAL_GLIB2 := 2
VAL_GLIB3 := 3
VAL_GDYN := 4
VAL_GEXE := 5
VAL_GPATH2 := 6
VAL_GPATH := 7
$(foreach d,$(GX),$(OUT)/$(d).DLL): $(OUT)/%.DLL: gx.c Makefile | $(OUT)
	zig cc $(CFLAGS) $(DLLFLAGS) -DTAG=$* -DVAL=$(VAL_$*) -Wl,--out-implib=$(OUT)/$(shell echo $* | tr A-Z a-z).lib -o $@ gx.c $(shell echo $* | tr A-Z a-z).def -lkernel32
$(foreach d,$(GX),$(eval $(OUT)/$(d).DLL: $(shell echo $(d) | tr A-Z a-z).def))
# GLIB2 forwards to GLIB and GLIB3 (not imported by DLLTEST): needs their import libs
$(OUT)/GLIB2.DLL: $(OUT)/GLIB.DLL $(OUT)/GLIB3.DLL
$(OUT)/DLLTEST.EXE: dlltest.c $(OUT)/GLIB.DLL $(OUT)/GLIB2.DLL Makefile | $(OUT)
	zig cc $(CFLAGS) -Wl,--entry=start@0 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0 \
	  -o $@ dlltest.c $(OUT)/glib.lib $(OUT)/glib2.lib -lkernel32
$(OUT):
	mkdir -p $@
clean:
	rm -rf $(OUT)
.PHONY: all clean
