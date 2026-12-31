#include <kernel.h>
#include <serial.h>
#include <stdio.h>
#include <memory.h>
#include "../drivers/vga.h"

void halt(void) {
	for (;;) {
		__asm__ volatile ("cli; hlt");
	}
}

void prepare_vga_buffer(void) {
	vga_clear(0x00);
}

void kmain(void) {
	serial_puts("kmain(void) entered.\n");

	prepare_vga_buffer();

	puts("Hello \x1b[Bworld!");

	halt();
}

