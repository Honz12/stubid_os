#define STUBIDOS_VER_MAIN 1
#define STUBIDOS_VER_SUB 0
#define STUBIDOS_VER_PATCH 0

#include <kernel.h>
#include <serial.h>
#include <stdio.h>
#include <memory.h>
#include <stdint.h>
#include <heap.h>
#include "idt.h"
#include "pic.h"

void halt(void) {
	for (;;) {
		__asm__ volatile ("hlt");
	}
}

void kmain(void) {
	serial_puts("kmain(void) entered.\n");

	serial_puts("Initializing heap allocator...\n");
		heap_init();
	serial_puts("\t[DONE]\n");

	serial_puts("Remapping PIC...\n");
		pic_remap();
	serial_puts("\t[DONE]\n");

	serial_puts("Initializing IDT...\n");
		idt_init();
	serial_puts("\t[DONE]\n");

	__asm__ volatile ("sti");

	printf(
			"\x1b[2J\x1b[H" // Clear screen + Home
			"Welcome to StubidOS v%d.%d.%d\n",
			STUBIDOS_VER_MAIN, STUBIDOS_VER_SUB, STUBIDOS_VER_PATCH
	);

	halt();
}

