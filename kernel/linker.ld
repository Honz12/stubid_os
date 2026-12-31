ENTRY(_start)

SECTIONS
{
	. = 1M;

	.boot : ALIGN(8)
	{
		KEEP(*(.multiboot_header))
		*(.text)
	}

	.rodata : ALIGN(4K)
	{
		*(.rodata)
	}

	.data : ALIGN(4K)
	{
		*(.data)
	}

	.bss : ALIGN(4K)
	{
		__bss_start = .;
		*(COMMON)
		*(.bss)
		__bss_end = .;
	}
}
