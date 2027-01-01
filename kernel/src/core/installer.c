#include <serial.h>
#include <stdio.h>
#include <heap.h>
#include <task.h>
#include "idt.h"
#include "pic.h"

static void installer_main(void) {
	serial_puts("installer_main() entered.\n");

	serial_puts("Initializing heap allocator...\n");
	heap_init();
	serial_puts("\t[DONE]\n");

	serial_puts("Initializing tasking...\n");
	tasking_init();
	serial_puts("\t[DONE]\n");

	serial_puts("Remapping PIC...\n");
	pic_remap();
	serial_puts("\t[DONE]\n");

	serial_puts("Initializing IDT...\n");
	idt_init();
	serial_puts("\t[DONE]\n");

	__asm__ volatile("sti");

	printf(
		"\x1b[2J\x1b[H"
		"StubidOS Installer\n"
		"------------------\n"
	);

	for (;;) {
		yield();
		__asm__ volatile("hlt");
	}
}

void kmain(void) {
	installer_main();
}
