/* Flat .COM image: code and data at offset 0x100 of one segment. */
SECTIONS { . = 0x100; .text : { *(.text) *(.rodata*) *(.data) *(.bss) } }
