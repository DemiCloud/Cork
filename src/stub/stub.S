/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DPMI stub, stage 1: a 16-bit .COM that switches to protected mode
 * through a DPMI host (HDPMI32) and prints "PM OK". */
.code16
.text

.globl _start
_start:
	mov %cs, rm_seg            /* .COM: DS = CS; linear address of label L = rm_seg*16 + L */
	/* 0. fpath = directory of this program (path after the environment
	 * block) + "LOADER.BIN", so the game's own directory is never searched.
	 * Any problem leaves fpath as the bare name. */
	cld
	mov 0x2c, %ax              /* PSP: environment segment */
	test %ax, %ax
	jz 9f
	mov %ax, %es
	xor %di, %di
	xor %al, %al
3:	cmpb $0, %es:(%di)         /* end of the environment: empty string */
	je 4f
	mov $0xffff, %cx
	repne scasb                /* skip one "NAME=value" string */
	jcxz 9f
	jmp 3b
4:	add $3, %di                /* NUL, then the word 0001, then the path */
	push %di                   /* progpath = the program's path, for the loader: */
	mov $progpath, %bx         /* the DPMI host turns PSP:2Ch into a selector */
41:	mov %es:(%di), %al
	mov %al, (%bx)
	inc %di
	inc %bx
	test %al, %al
	jz 42f
	cmp $progpath+127, %bx
	jb 41b
	movb $0, (%bx)
42:	pop %di
	mov $fpath, %bx
	mov $fpath, %dx            /* where the file name goes */
5:	mov %es:(%di), %al
	inc %di
	test %al, %al
	jz 6f
	mov %al, (%bx)
	inc %bx
	cmp $0x5c, %al             /* backslash */
	je 7f
	cmp $0x3a, %al             /* colon */
	jne 8f
7:	mov %bx, %dx
8:	cmp $fpath+120, %bx
	jb 5b
	mov $fpath, %dx            /* too long: bare name */
6:	mov %dx, %bx
	mov $fname, %si
10:	lodsb
	mov %al, (%bx)
	inc %bx
	test %al, %al
	jnz 10b
9:
	/* 0b. Make C:\ findable: append ";C:\" to PATH in the shell's (parent's)
	 * environment, in place, if the block has room. REGEDIT.COM, START.COM
	 * and RUNDLL.COM in C:\ are copies of this program; once a batch file
	 * has changed drive (D:) they are found through PATH only. Idempotent. */
	mov 0x16, %ax              /* PSP: parent PSP segment */
	test %ax, %ax
	jz 29f
	mov %ax, %es
	mov %es:0x2c, %ax          /* the parent's environment segment */
	test %ax, %ax
	jz 29f
	mov %ax, %es
	dec %ax
	push %ds
	mov %ax, %ds
	mov 3, %bp                 /* MCB: size in paragraphs */
	pop %ds
	cmp $0x0fff, %bp
	ja 29f
	shl $4, %bp                /* bytes */
	xor %di, %di
31:	cmpb $0, %es:(%di)
	je 29f
	cmpl $0x48544150, %es:(%di) /* "PATH" */
	jne 32f
	cmpb $0x3d, %es:4(%di)
	je 33f
32:	mov $0xffff, %cx
	xor %al, %al
	repne scasb
	cmp %bp, %di
	jb 31b
	jmp 29f
33:	add $5, %di
36:	cmpb $0, %es:(%di)         /* DI = the NUL ending the PATH value */
	je 37f
	inc %di
	jmp 36b
37:	cmpl $0x5c3a433b, %es:-4(%di) /* already ends in ";C:\" */
	je 29f
	mov %di, %si
38:	inc %si                    /* SI = next string, or the final NUL */
	cmpb $0, %es:(%si)
	je 40f
39:	inc %si
	cmpb $0, %es:(%si)
	jne 39b
	jmp 38b
40:	lea 5(%si), %ax            /* final NUL plus 4 new bytes must fit */
	cmp %bp, %ax
	ja 29f
	mov %si, %cx
	sub %di, %cx
	inc %cx                    /* PATH's NUL .. final NUL */
	mov %di, %bx
	lea 4(%si), %di
	push %ds
	mov %es, %ax
	mov %ax, %ds
	std
	rep movsb
	cld
	pop %ds
	movl $0x5c3a433b, %es:(%bx)
29:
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
dpmi_try:
	mov $0x1687, %ax
	int $0x2f
	test %ax, %ax
	jz 2f
	/* Not installed (a game's startup batch file does not load it): once,
	 * run "C:\CORK\HDPMI32.EXE -r" (resident) and ask again. */
	cmpb $0, hd_tried
	jne 20f
	movb $1, hd_tried
	mov %cs, %ax
	mov %ax, pblk+4
	mov %ax, pblk+8
	mov %ax, pblk+12
	mov %ax, %es
	mov $hd_path, %dx
	mov $pblk, %bx
	mov $0x4b00, %ax
	int $0x21
	mov %cs, %ax
	mov %ax, %ds
	mov %ax, %es
	jmp dpmi_try
20:	mov $msg_nodpmi, %dx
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
	/* Stage 2: flat 32-bit code and data descriptors (base 0, limit 4 GB). */
	xor %ax, %ax               /* INT 31h 0000h: allocate CX descriptors */
	mov $2, %cx
	int $0x31
	jc err_desc
	mov %ax, sel_code
	mov $0x0003, %ax           /* selector increment */
	int $0x31
	add sel_code, %ax
	mov %ax, sel_data
	mov %cs, %ax               /* DPL must equal the client's CPL */
	and $3, %ax
	shl $5, %ax
	mov %al, dpl_bits
	mov sel_code, %bx
	movb $0x9a, %cl            /* present, code, readable */
	call set_desc
	mov sel_data, %bx
	movb $0x92, %cl            /* present, data, writable */
	call set_desc

	/* Far jump to pm32 through a 6-byte pointer: offset32, selector. */
	movzwl rm_seg, %esi
	shl $4, %esi               /* ESI = linear base of this program */
	mov %esi, %eax
	add $pm32, %eax
	mov %eax, fptr
	mov sel_code, %ax
	mov %ax, fptr + 4
	mov sel_data, %bx
	ljmpl *fptr

/* BX = selector, CL = access byte without DPL. */
set_desc:
	push %cx
	mov $0x0007, %ax           /* base = 0 */
	xor %cx, %cx
	xor %dx, %dx
	int $0x31
	jc err_desc_pop
	mov $0x0008, %ax           /* limit = 4 GB */
	mov $0xffff, %cx
	mov $0xffff, %dx
	int $0x31
	jc err_desc_pop
	pop %cx
	orb dpl_bits, %cl
	movb $0xc0, %ch            /* 4 KB granularity, 32-bit */
	mov $0x0009, %ax
	int $0x31
	jc err_desc
	ret
err_desc_pop:
	pop %cx
err_desc:
	mov $msg_errdesc, %dx
	movb $9, %ah
	int $0x21
	mov $0x4c01, %ax
	int $0x21

	.code32
pm32:
	mov %bx, %ds
	mov %bx, %es
	mov %bx, %ss
	lea 0xfff0(%esi), %esp
	lea msg_32ok(%esi), %edx
	mov $0x0900, %eax
	int $0x21

	/* Stage 3: load LOADER.BIN (16-byte header, then the image) at its fixed
	 * address and call its entry. ESI stays the linear base of this program. */
	lea fpath(%esi), %edx
	mov $0x3d00, %eax          /* open, read-only */
	int $0x21
	jnc ldopen
	lea fpath2(%esi), %edx     /* aliases in C:\ (REGEDIT.COM...) find it here */
	mov $0x3d00, %eax
	int $0x21
	jc err_load
ldopen:
	movzwl %ax, %eax
	mov %eax, handle(%esi)
	mov %eax, %ebx
	lea hdr(%esi), %edx
	mov $16, %ecx
	mov $0x3f00, %eax          /* read header */
	int $0x21
	jc err_load
	cmp $16, %eax
	jne err_load
	cmpl $0x52444c44, hdr(%esi) /* "DLDR" */
	jne err_load
	push %esi
	mov hdr+4(%esi), %ebx      /* DPMI 1.0 0504h: allocate at EBX, ECX bytes, committed */
	mov hdr+12(%esi), %ecx
	mov $1, %edx
	mov $0x0504, %eax
	int $0x31
	pop %esi
	jc err_alloc
	cmp hdr+4(%esi), %ebx
	jne err_alloc
	mov handle(%esi), %ebx
	mov hdr+4(%esi), %edx
	mov hdr+12(%esi), %ecx
	mov $0x3f00, %eax          /* read the image to its address */
	int $0x21
	jc err_load
	cmp hdr+12(%esi), %eax
	jne err_load
	mov $0x3e00, %eax          /* close */
	int $0x21
	mov hdr+8(%esi), %eax
	lea progpath(%esi), %edx
	push %edx                  /* second argument: the program's path */
	push %esi                  /* first argument: linear address of the PSP */
	call *%eax                 /* the loader exits through INT 21h 4Ch itself */
	mov $0x4c00, %eax
	int $0x21
err_load:
	lea msg_errload(%esi), %edx
	jmp 1f
err_alloc:
	lea msg_erralloc(%esi), %edx
1:	mov $0x0900, %eax
	int $0x21
	mov $0x4c02, %eax
	int $0x21
	.code16

	/* Messages and scratch data (kept in .text for the flat .COM image). */
msg_err4a:	.ascii "ERR 4A\r\n$"
msg_nodpmi:	.ascii "NO DPMI\r\n$"
msg_no32:	.ascii "NO 32BIT\r\n$"
msg_err48:	.ascii "ERR 48\r\n$"
msg_errsw:	.ascii "ERR SWITCH\r\n$"
progpath:	.space 128
hd_tried:	.byte 0
hd_path:	.asciz "C:\\CORK\\HDPMI32.EXE"
hd_tail:	.byte 3
		.ascii " -r\r"
pblk:		.word 0, hd_tail, 0, 0x5c, 0, 0x6c, 0
msg_pmok:	.ascii "PM OK\r\n$"
es_entry:	.space 2
di_entry:	.space 2
entry_ptr:	.space 4

rm_seg:      .word 0
sel_code:    .word 0
sel_data:    .word 0
dpl_bits:    .byte 0
fptr:        .long 0
             .word 0
msg_errdesc: .ascii "ERR DESC\r\n$"
msg_32ok:    .ascii "32 OK\r\n$"
handle:      .long 0
hdr:         .space 16
fname:       .asciz "LOADER.BIN"
fpath2:      .asciz "C:\\CORK\\LOADER.BIN"
fpath:       .asciz "LOADER.BIN"
             .space 140
msg_errload: .ascii "ERR LOAD\r\n$"
msg_erralloc: .ascii "ERR ALLOC\r\n$"
