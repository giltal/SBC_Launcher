/* The header of a UEFI program (PE32+, arm64), written by hand as Linux does for its own: one section, code and constants, nothing to relocate. */
	.section .head, "ax"
base:
	.ascii "MZ"
	.zero 58
	.long pe - base
pe:	.ascii "PE\0\0"
	.short 0xaa64, 1                /* arm64, one section */
	.long 0, 0, 0
	.short sect - opt, 0x206        /* runnable, nothing to relocate */
opt:	.short 0x20b
	.byte 2, 0x14
	.long _size - 0x1000, 0, 0
	.long start - base, 0x1000
	.quad 0
	.long 0x1000, 0x200
	.short 0, 0, 0, 0, 0, 0
	.long 0, _size, 0x1000, 0
	.short 10, 0                    /* a UEFI application */
	.quad 0, 0, 0, 0
	.long 0, 6
	.quad 0, 0, 0, 0, 0, 0
sect:	.ascii ".text\0\0\0"
	.long _size - 0x1000, 0x1000, _size - 0x1000, 0x1000, 0, 0
	.short 0, 0
	.long 0x60000020                /* code, readable, runnable */
	.balign 0x1000
start:	b efi_main
