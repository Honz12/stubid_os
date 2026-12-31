#define STUBIDOS_VER_MAIN 1
#define STUBIDOS_VER_SUB 0
#define STUBIDOS_VER_PATCH 0

#include <kernel.h>
#include <serial.h>
#include <stdio.h>
#include <memory.h>
#include <stdint.h>

void halt(void) {
	for (;;) {
		__asm__ volatile ("cli; hlt");
	}
}

void kmain(void) {
	serial_puts("kmain(void) entered.\n");

	printf(
			"\x1b[2J\x1b[H" // Clear screen + Home
			"Welcome to StubidOS v%d.%d.%d\n",
			STUBIDOS_VER_MAIN, STUBIDOS_VER_SUB, STUBIDOS_VER_PATCH
	);

	halt();
}

