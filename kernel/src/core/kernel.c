#define STUBIDOS_VER_MAIN 1
#define STUBIDOS_VER_SUB 0
#define STUBIDOS_VER_PATCH 0

#include <kernel.h>
#include <serial.h>
#include <stdio.h>
#include <memory.h>
#include <stdint.h>
#include <heap.h>
#include <task.h>
#include "idt.h"
#include "pic.h"

void halt(void) {
	for (;;) {
		__asm__ volatile ("hlt");
	}
}

static void main_task(void) {
	printf(
			"\x1b[2J\x1b[H" // Clear screen + Home
			"Welcome to StubidOS v%d.%d.%d\n",
			STUBIDOS_VER_MAIN, STUBIDOS_VER_SUB, STUBIDOS_VER_PATCH
	);
	serial_puts("main_task: started\n");

	/* Task work goes here. Returning will call task_exit() via task_start. */
	serial_puts("main_task: exiting\n");
}

void kmain(void) {
	serial_puts("kmain(void) entered.\n");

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

	task_create(main_task);

	__asm__ volatile ("sti");

	/* Idle loop: schedule ready tasks and reap dead ones. */
	for (;;) {
		yield();
		__asm__ volatile ("hlt");
	}
}

