.set MB2_MAGIC, 0xe85250d6
.set MB2_ARCH_I386, 0
.set MB2_HEADER_LEN, (mb2_header_end - mb2_header_start)
.set MB2_CHECKSUM, -(MB2_MAGIC + MB2_ARCH_I386 + MB2_HEADER_LEN)

.section .multiboot_header, "a"
.align 8
mb2_header_start:
	.long MB2_MAGIC
	.long MB2_ARCH_I386
	.long MB2_HEADER_LEN
	.long MB2_CHECKSUM

	/* End tag (type = 0, flags = 0, size = 8) */
	.short 0
	.short 0
	.long 8
mb2_header_end:

.section .bss
.align 4096
pml4:
	.skip 4096
pdpt:
	.skip 4096
pd:
	.skip 4096

.align 16
stack_bottom:
	.skip 16384
stack_top:

.section .rodata
.align 16
gdt64:
	.quad 0x0000000000000000  /* 0x00: Null descriptor */
	.quad 0x00af9a000000ffff  /* 0x08: 64-bit code segment (L=1, D=0, P=1, ring 0) */
	.quad 0x00cf92000000ffff  /* 0x10: 64-bit data segment (P=1, ring 0) */
gdt64_end:

gdt64_ptr:
	.short gdt64_end - gdt64 - 1
	.long  gdt64

.section .text
.code32
.global _start
.type _start, @function
_start:
	cli

	/* Zero out BSS (includes page tables, stack, and kernel globals) */
	mov $__bss_start, %edi
	mov $__bss_end, %ecx
	sub %edi, %ecx
	shr $2, %ecx
	xor %eax, %eax
	rep stosl

	/* Link PML4[0] -> PDPT (Present | Writable) */
	mov $pdpt, %eax
	or $0x3, %eax
	mov %eax, pml4

	/* Link PDPT[0] -> PD (Present | Writable) */
	mov $pd, %eax
	or $0x3, %eax
	mov %eax, pdpt

	/* Map first 2 MiB using a single 2 MiB huge page (Present | Writable | PageSize) */
	mov $0x83, %eax
	mov %eax, pd

	/* Load CR3 with PML4 physical address */
	mov $pml4, %eax
	mov %eax, %cr3

	/* Enable PAE (CR4.PAE = bit 5) */
	mov %cr4, %eax
	or $(1 << 5), %eax
	mov %eax, %cr4

	/* Enable SSE/SSE2 (CR0.EM=0, CR0.MP=1, CR4.OSFXSR=1, CR4.OSXMMEXCPT=1) */
	mov %cr0, %eax
	and $~(1 << 2), %eax
	or $(1 << 1), %eax
	mov %eax, %cr0
	mov %cr4, %eax
	or $((1 << 9) | (1 << 10)), %eax
	mov %eax, %cr4

	/* Enable Long Mode in IA32_EFER (MSR 0xc0000080, LME = bit 8) */
	mov $0xc0000080, %ecx
	rdmsr
	or $(1 << 8), %eax
	wrmsr

	/* Enable Paging (CR0.PG = bit 31) and Protected Mode (CR0.PE = bit 0) */
	mov %cr0, %eax
	or $((1 << 31) | (1 << 0)), %eax
	mov %eax, %cr0

	/* Load 64-bit GDT and far-jump to 64-bit code segment (0x08) */
	lgdt gdt64_ptr
	ljmp $0x08, $long_mode_start

.code64
long_mode_start:
	mov $0x10, %ax
	mov %ax, %ds
	mov %ax, %es
	mov %ax, %fs
	mov %ax, %gs
	mov %ax, %ss

	/* Set up 16-byte aligned 64-bit stack */
	mov $stack_top, %rsp
	and $-16, %rsp
	xor %rbp, %rbp

	call kmain

.halt_loop:
	cli
	hlt
	jmp .halt_loop
