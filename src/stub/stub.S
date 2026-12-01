/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DPMI stub, stage 1: a 16-bit .COM that switches to protected mode
 * through a DPMI host (HDPMI32) and prints "PM OK". */
.code16
.text

.globl _start
_start:
	/* 1. Shrink the program block to 64 KB so the host can allocate. */
	mov %cs, %ax
	mov %ax, %es
	mov $0x1000, %bx
	movb $0x4a, %ah
	int $0x21
	jnc 1f
	mov $msg_err4a, %dx
	movb $9, %ah
	int $0x21
	mov $0x4c00, %ax
	int $0x21
1:
	/* 2. Ask for the DPMI host: INT 2Fh AX=1687h. AX=0 -> installed. */
	mov $0x1687, %ax
	int $0x2f
	test %ax, %ax
	jz 2f
	mov $msg_nodpmi, %dx
	movb $9, %ah
	int $0x21
	mov $0x4c00, %ax
	int $0x21
2:
	/* BX bit 0 set -> 32-bit clients supported. */
	testb $1, %bl
	jnz 3f
	mov $msg_no32, %dx
	movb $9, %ah
	int $0x21
	mov $0x4c00, %ax
	int $0x21
3:
	/* Save the mode-switch entry point ES:DI. */
	mov %es, es_entry
	mov %di, di_entry
	/* 3. Allocate the host's private data if it wants any. */
	test %si, %si
	jz 4f
	mov %si, %bx
	movb $0x48, %ah
	int $0x21
	jnc alloc_ok
	mov $msg_err48, %dx
	movb $9, %ah
	int $0x21
	mov $0x4c00, %ax
	int $0x21
alloc_ok:
	mov %ax, %es      /* ES = private-data segment */
4:
	/* 4. Switch to protected mode: AX=1 (32-bit client), far call ES:DI. */
	mov di_entry, %ax
	mov %ax, entry_ptr
	mov es_entry, %ax
	mov %ax, entry_ptr + 2
	mov $1, %ax
	lcall *entry_ptr
	jnc 5f
	mov $msg_errsw, %dx
	movb $9, %ah
	int $0x21
	mov $0x4c00, %ax
	int $0x21
5:
	/* 5. In protected mode now (CS still 16-bit code). Print "PM OK". */
	xor %edx, %edx
	mov $msg_pmok, %dx
	movb $9, %ah
	int $0x21
	/* 6. Exit. */
	mov $0x4c00, %ax
	int $0x21

	/* Messages and scratch data (kept in .text for the flat .COM image). */
msg_err4a:	.ascii "ERR 4A\r\n$"
msg_nodpmi:	.ascii "NO DPMI\r\n$"
msg_no32:	.ascii "NO 32BIT\r\n$"
msg_err48:	.ascii "ERR 48\r\n$"
msg_errsw:	.ascii "ERR SWITCH\r\n$"
msg_pmok:	.ascii "PM OK\r\n$"
es_entry:	.space 2
di_entry:	.space 2
entry_ptr:	.space 4
