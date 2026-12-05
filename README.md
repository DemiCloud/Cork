# DSMIX Library

This is a DirectSound-style mixer implementation in plain C99.

## Files

- `dsmix.h` - Header file with struct definition and function declarations
- `dsmix.c` - Implementation of dsmix_add() and dsmix_gain() functions  
- `test.c` - Test file with assertions

## Features

- 32-bit unsigned/int only (no 64-bit math or float)
- Support for 8-bit unsigned and 16-bit signed little-endian samples
- Proper looping and non-looping behavior
- Gain control with interpolation
- Fractional sample rate handling