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
#include <disk.h>
#include "idt.h"
#include "pic.h"

void halt(void) {
	for (;;) {
		__asm__ volatile ("hlt");
	}
}

static int shorten_disk_size(uint64_t bytes) {
	if ((bytes >> 30) << 30 == bytes) {
		return 3;
	}
	if ((bytes >> 20) << 20 == bytes) {
		return 2;
	}
	if ((bytes >> 10) << 10 == bytes) {
		return 1;
	}
	return 0;
}

static void main_task(void) {
	printf(
			"\x1b[2J\x1b[H" // Clear screen + Home
			"Welcome to StubidOS v%d.%d.%d\n",
			STUBIDOS_VER_MAIN, STUBIDOS_VER_SUB, STUBIDOS_VER_PATCH
	);
	serial_puts("main_task: started\n");

	char *disk_type_names[] = {
		NULL, "ATA", "ATAPI"
	};

	char *size_units[] = { "B", "KiB", "MiB", "GiB" };

	struct disk_dev *main_disk = NULL;
	struct disk_dev *installer_disk = NULL;

	for (int d = 0; d < MAX_DISK_COUNT; d++) {
		struct disk_dev *disk = &connected_disks[d];

		if (disk->type == 0) continue;

		uint64_t disk_size = disk->sector_count * disk->sector_size;
		int size_cut = shorten_disk_size(disk_size);

		serial_printf(
				"Drive \"%s\" %s%s(id: %02x)\n"
				" -\tSectors: %dx%d bytes\n"
				" -\tTotal size: %d %s\n"
				" -\tDevice type: %s\n",
				disk->readable_name, disk->read_only ? "[read only] " : "",
				disk->present ? "[present] " : "", disk->drive_id,
				disk->sector_count, disk->sector_size,
				disk_size >> (size_cut * 10), size_units[size_cut],
				disk_type_names[disk->type]
		);

		if (disk->type == 1 && !main_disk) {
			// ATA disk
			main_disk = disk;
		}
		else if (disk->type == 2 && !installer_disk) {
			// ATAPI disk
			installer_disk = disk;
		}
	}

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

	serial_puts("Searching for disk devices...\n");
		disk_init();
	serial_puts("\t[DONE]\n");

	task_create(main_task);

	__asm__ volatile ("sti");

	/* Idle loop: schedule ready tasks and reap dead ones. */
	for (;;) {
		yield();
		__asm__ volatile ("hlt");
	}
}

