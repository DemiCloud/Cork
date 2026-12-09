#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# usage: run.sh DIR OUT [FRAMES] - run DIR's files as C: in DOSBox Pure, headless.
# DIR must hold RUN.BAT. Screenshots go to OUT; files the session wrote to C:
# are extracted to OUT/c. Needs ../doszer (TestProbe).
set -e
dir=$(realpath "$1"); out=$(realpath -m "$2"); frames=${3:-1800}
doszer=$(realpath "$(dirname "$0")/../../../doszer")
mkdir -p "$out"
dosz="$out/test.dosz"
rm -f "$dosz"
printf 'C:\\RUN.BAT' > "$out/AUTOBOOT.DBP"
(cd "$dir" && zip -q -r "$dosz" .)
(cd "$out" && zip -q "$dosz" AUTOBOOT.DBP)
(cd "$doszer" && DOSZER_PROBE_CONTENT="$dosz" DOSZER_PROBE_OUT="$out" \
  DOSZER_PROBE_FRAMES="$frames" DOSZER_PROBE_EVERY=300 \
  go test ./internal/libretro -run 'TestProbe$' -count=1 -v 2>&1 | grep -E "closed|PASS|FAIL|ok|probe" | tail -5)
mkdir -p "$out/c"
for z in "$out"/saves/*.pure.zip; do [ -f "$z" ] && unzip -q -o "$z" -d "$out/c"; done
ls "$out/c"
