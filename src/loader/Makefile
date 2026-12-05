# SPDX-License-Identifier: LGPL-2.1-or-later
# LOADER.EXE: a 32-bit PE image the DPMI stub (src/stub) loads and calls.
OUT := build
CFLAGS := -target x86-windows-gnu -mcpu=pentium_mmx -O2 -ffreestanding -fno-stack-protector -nostdlib
LDFLAGS := -Wl,--image-base=0x60000000 -Wl,--entry=start@8 -Wl,--subsystem,console,--major-subsystem-version,4,--minor-subsystem-version,0

all: $(OUT)/LOADER.BIN

$(OUT)/LOADER.BIN: $(OUT)/LOADER.EXE mkbin.py
	python3 -I mkbin.py $< $@

SRCS := $(wildcard *.c)
HDRS := $(wildcard *.h)

$(OUT)/LOADER.EXE: $(SRCS) $(HDRS) Makefile | $(OUT)
	zig cc $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)
	@! objdump -d $@ | grep -qiE "\bcmov|xmm" || (echo "CMOV/SSE in output" && false)

$(OUT):
	mkdir -p $@

# Runs the stub and this loader in DOSBox Pure; passes if the output has EXPECT.
EXPECT ?= C OK
test: all
	$(MAKE) -C ../stub test EXPECT="$(EXPECT)" $(if $(PROG),PROG=$(PROG))

clean:
	rm -rf $(OUT)

.PHONY: all test clean
