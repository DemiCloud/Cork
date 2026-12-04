# SPDX-License-Identifier: LGPL-2.1-or-later
# make: build dist/cork.dosz, the ready-to-use runtime (drop it in the
# system/BIOS directory). make test: run the headless checks.
all dosz:
	$(MAKE) -C src/stub dosz
	mkdir -p dist && cp src/stub/build/cork.dosz dist/cork.dosz
	@echo dist/cork.dosz

test:
	$(MAKE) -C src/stub test

clean:
	$(MAKE) -C src/stub clean
	rm -rf dist

.PHONY: all dosz test clean
