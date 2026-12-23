# SPDX-License-Identifier: LGPL-2.1-or-later
# make: build dist/Cork.dosz, the ready-to-use runtime (drop it in the
# system/BIOS directory). make test: run the headless checks.
all dosz:
	$(MAKE) -C src/stub dosz
	mkdir -p dist && cp src/stub/build/Cork.dosz dist/Cork.dosz
	@echo dist/Cork.dosz

test:
	$(MAKE) -C src/stub test
	$(MAKE) -C src/stub test PROG=BSSTEST.EXE EXPECT="BSS OK"
	$(MAKE) -C src/stub test PROG=DITEST.EXE EXPECT="DI OK"
	$(MAKE) -C src/stub test RUNCMD="START.COM /W ARGTEST.EXE one two" EXPECT="ARGS OK"
	$(MAKE) -C src/stub test PROG=SHTEST.EXE SHT="1 e" EXPECT="SHT OK"
	test -s src/stub/build/probe/c/SHOTEND.PPM

clean:
	$(MAKE) -C src/stub clean
	rm -rf dist

.PHONY: all dosz test clean
