# CORK.SHT: framebuffer dump

A debugging switch for deterministic screenshots. Put `CORK.SHT` in the
current directory (or `C:\`). It is independent of `CORK.TRC`.

Content: up to 8 decimal present numbers, separated by commas or spaces, and
optionally `e` for a dump at process exit. Example: `1, 50 300 e`.

- A present number is the 1-based count of `vbe_present()` calls (BitBlt to
  the screen, DirectDraw flips, ...). Frame N is written to `SHOTnnnn.PPM`
  (zero-padded to 4 digits).
- `e` writes `SHOTEND.PPM` once, from `dos_exit()` (normal exit, crash exit
  and the watchdog alike), if anything was presented.
- Format: binary PPM (P6, maxval 255) of the 8-bit screen buffer through the
  current palette: 640x480, or the top-left 320x240 in the pixel-doubled
  mode. No timestamps; the same run gives the same bytes.
- Files go to the current directory. No heap is used, so the exit dump is
  safe in the watchdog.

Test: `make -C src/stub test PROG=SHTEST.EXE SHT="1 e" EXPECT="SHT OK"`.
