# SPDX-License-Identifier: LGPL-2.1-or-later
# DPMI stub: a 16-bit DOS .COM that enters protected mode through HDPMI32.
ROOT   := ../..
OUT    := build
PROBE  := $(ROOT)/tests/probe/run.sh
HDPMI  := $(ROOT)/third_party/hx/HDPMI32.EXE
EXPECT := C OK
PROG   ?= greet.exe
RUNCMD ?= DPMI.COM $(PROG)
FRAMES ?= 1500
LOADER := ../loader/build/LOADER.BIN
HELLO  := ../tests/hello/build/HELLO.EXE

all: $(OUT)/DPMI.COM

$(OUT)/stub.o: stub.S | $(OUT)
	zig cc -target x86-freestanding-none -c $< -o $@

$(OUT)/DPMI.COM: $(OUT)/stub.o com.ld
	zig ld.lld -m elf_i386 -T com.ld -o $(OUT)/stub.elf $<
	objcopy -O binary -j .text $(OUT)/stub.elf $@

$(OUT):
	mkdir -p $@

# Runs DPMI.COM in DOSBox Pure (headless) and checks its output.
test: $(OUT)/DPMI.COM
	$(MAKE) -C ../loader
	$(MAKE) -C ../tests/hello
	$(MAKE) -C ../tests/dll
	$(MAKE) -C ../tests/k32
	$(MAKE) -C ../tests/u32
	$(MAKE) -C ../tests/gdi32
	$(MAKE) -C ../tests/ddraw
	$(MAKE) -C ../tests/winmm
	$(MAKE) -C ../tests/adv32
	$(MAKE) -C ../tests/crash
	$(MAKE) -C ../tests/bss
	$(MAKE) -C ../tests/dinput
	$(MAKE) -C ../tests/args
	$(MAKE) -C ../tests/shot
	rm -rf $(OUT)/c $(OUT)/t && mkdir -p $(OUT)/t
	cp $(OUT)/DPMI.COM $(HDPMI) $(LOADER) $(HELLO) $(OUT)/t/
	cd ../tests/dll/build && cp GLIB.DLL GLIB2.DLL GLIB3.DLL GDYN.DLL GEXE.DLL DLLTEST.EXE ../../../stub/$(OUT)/t/
	mkdir -p $(OUT)/t/SUB && cd ../tests/dll/build && cp GPATH.DLL GPATH2.DLL ../../../stub/$(OUT)/t/SUB/
	cp ../tests/k32/build/K32TEST.EXE $(OUT)/t/
	cp ../tests/u32/build/U32TEST.EXE $(OUT)/t/
	cp ../tests/gdi32/build/GDITEST.EXE $(OUT)/t/
	cp ../tests/ddraw/build/DDTEST.EXE $(OUT)/t/
	cp ../tests/winmm/build/MMTEST.EXE $(OUT)/t/
	cp ../tests/adv32/build/ADVTEST.EXE $(OUT)/t/
	cp ../tests/adv32/CORK.REG $(OUT)/t/
	cp ../tests/crash/build/CRASH.EXE ../tests/crash/build/GUARD.EXE $(OUT)/t/
	cp ../tests/bss/build/BSSTEST.EXE $(OUT)/t/
	cp ../tests/dinput/build/DITEST.EXE $(OUT)/t/
	cp ../tests/args/build/ARGTEST.EXE $(OUT)/t/
	cp ../tests/shot/build/SHTEST.EXE $(OUT)/t/
	$(if $(SHT),printf '$(SHT)' > $(OUT)/t/CORK.SHT)
	cp $(OUT)/DPMI.COM $(OUT)/t/START.COM
	mv $(OUT)/t/HELLO.EXE $(OUT)/t/GREET.EXE
	printf 'HDPMI32 -r > C:\\HDPMI.TXT\r\n$(RUNCMD) > C:\\OUT.TXT\r\n' > $(OUT)/t/RUN.BAT
	$(PROBE) $(OUT)/t $(OUT)/probe $(FRAMES) > /dev/null
	@echo "--- C:\\OUT.TXT"; cat $(OUT)/probe/c/OUT.TXT 2>/dev/null || echo "(missing)"
	@grep -q "$(EXPECT)" $(OUT)/probe/c/OUT.TXT

# The product: build/Cork.dosz, a doszer shell (spec section 13: RUNTIME.TOML;
# section 8: deterministic archive). Also copied to .scratch/system/cork/ for
# the headless probe (DOSZER_PROBE_SYSTEM). No WINDOWS.BAT/AUTOEXEC.BAT: the
# game's archive supplies the startup batch file. REGEDIT/START/RUNDLL.COM are
# copies of the stub: the commands its WINDOWS.BAT uses (loader/cmd.c).
SYSDIR := $(ROOT)/.scratch/system
DOSZ   := $(OUT)/Cork.dosz
VERSION := $(shell cat $(ROOT)/VERSION)
shell dosz: $(OUT)/DPMI.COM
	$(MAKE) -C ../loader
	rm -rf $(OUT)/shell && mkdir -p $(OUT)/shell/CORK $(SYSDIR)/cork
	cp $(OUT)/DPMI.COM $(HDPMI) $(LOADER) $(ROOT)/third_party/hx/HXRT.TXT $(OUT)/shell/CORK/
	cp $(ROOT)/COPYING $(OUT)/shell/CORK/COPYING
	for c in REGEDIT START RUNDLL; do cp $(OUT)/DPMI.COM $(OUT)/shell/$$c.COM; done
	cp runtime/DOSZ.TOML $(OUT)/shell/
	sed 's/@VERSION@/$(VERSION)/' runtime/RUNTIME.TOML > $(OUT)/shell/RUNTIME.TOML
	rm -f $(DOSZ)
	python3 -I $(ROOT)/tools/mkdosz.py $(DOSZ) $(OUT)/shell
	cp $(DOSZ) $(SYSDIR)/cork/Cork.dosz
	@echo $(DOSZ)

clean:
	rm -rf $(OUT)

.PHONY: all test clean shell dosz
