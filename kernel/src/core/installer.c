#include <serial.h>
#include <stdio.h>
#include <heap.h>
#include <task.h>
#include <disk.h>
#include <memory.h>
#include <stdint.h>
#include <stdbool.h>
#include <io.h>
#include "../drivers/fs_ext2.h"
#include "file.h"
#include "idt.h"
#include "pic.h"

static int sputc(char c){ serial_putc(c); return 0; }

static void wait_keypress(void) {
	serial_puts("Press any key to continue (or wait 5s)...\n");
	/* simple delay loop; also accept key if IRQ handler already read it */
	for (volatile uint32_t i = 0; i < 500000000; i++) {
		uint8_t status = inb(0x64);
		if (status & 0x01) {
			(void)inb(0x60);
			return;
		}
		__asm__ volatile("pause");
	}
}

static int read_raw(struct disk_dev *dev, uint64_t lba, uint32_t count, void *buf) {
	uint64_t saved = dev->lba_offset;
	dev->lba_offset = 0;
	int r = dev->read_sectors(dev, lba, count, buf);
	dev->lba_offset = saved;
	return r;
}

static int write_raw(struct disk_dev *dev, uint64_t lba, uint32_t count, const void *buf) {
	uint64_t saved = dev->lba_offset;
	dev->lba_offset = 0;
	int r = dev->write_sectors(dev, lba, count, buf);
	dev->lba_offset = saved;
	return r;
}

static struct disk_dev *find_installer_disk(void) {
	for (int i = 0; i < disk_count; i++) {
		if (connected_disks[i].present && connected_disks[i].type == DISK_TYPE_ATAPI) {
			return &connected_disks[i];
		}
	}
	return NULL;
}

static struct disk_dev *find_main_drive(void) {
	for (int i = 0; i < disk_count; i++) {
		struct disk_dev *d = &connected_disks[i];
		if (d->present && d->type == DISK_TYPE_ATA && !d->read_only) {
			return d;
		}
	}
	return NULL;
}

/* Minimal ISO9660 file reader (for reading kernel.bin from installer ISO). */
static int iso_name_match(const char *rec_name, uint8_t rec_len, const char *want) {
	/* rec_name may be "KERNEL.BIN;1" */
	uint32_t i = 0;
	while (want[i] && i < rec_len) {
		char a = rec_name[i];
		char b = want[i];
		if (a >= 'a' && a <= 'z') a = (char)(a - 32);
		if (b >= 'a' && b <= 'z') b = (char)(b - 32);
		if (a != b) return 0;
		i++;
	}
	if (want[i] != '\0') return 0;
	if (i == rec_len) return 1;
	if (rec_name[i] == ';' || rec_name[i] == '.') return 1; /* version/terminator */
	return 0;
}

static int iso9660_read_file(struct disk_dev *cd, const char *name, uint8_t *out, uint32_t max_size, uint32_t *out_size) {
	if (!cd || cd->type != DISK_TYPE_ATAPI) return -1;

	uint8_t *sector = kmalloc(2048);
	if (!sector) return -1;

	/* Primary Volume Descriptor at LBA 16 */
	if (read_raw(cd, 16, 1, sector) != 0) { kfree(sector); return -1; }
	if (sector[0] != 1 || sector[1] != 'C' || sector[2] != 'D' || sector[3] != '0' || sector[4] != '0' || sector[5] != '1') {
		kfree(sector);
		return -1;
	}

	/* Root directory record at offset 156 in PVD */
	uint8_t *rr = sector + 156;
	uint32_t root_extent = (uint32_t)rr[2] | ((uint32_t)rr[3] << 8) | ((uint32_t)rr[4] << 16) | ((uint32_t)rr[5] << 24);
	uint32_t root_size   = (uint32_t)rr[10] | ((uint32_t)rr[11] << 8) | ((uint32_t)rr[12] << 16) | ((uint32_t)rr[13] << 24);

	uint32_t dir_sectors = (root_size + 2047) / 2048;
	uint8_t *dirbuf = kmalloc(dir_sectors * 2048);
	if (!dirbuf) { kfree(sector); kfree(dirbuf); return -1; }

	for (uint32_t i = 0; i < dir_sectors; i++) {
		if (read_raw(cd, root_extent + i, 1, dirbuf + i * 2048) != 0) {
			kfree(dirbuf); kfree(sector); return -1;
		}
	}

	uint32_t pos = 0;
	while (pos < root_size) {
		uint8_t len = dirbuf[pos];
		if (len == 0) {
			/* move to next sector boundary */
			uint32_t next = ((pos / 2048) + 1) * 2048;
			if (next <= pos) break;
			pos = next;
			continue;
		}
		uint32_t extent = (uint32_t)dirbuf[pos + 2] | ((uint32_t)dirbuf[pos + 3] << 8) | ((uint32_t)dirbuf[pos + 4] << 16) | ((uint32_t)dirbuf[pos + 5] << 24);
		uint32_t size   = (uint32_t)dirbuf[pos + 10] | ((uint32_t)dirbuf[pos + 11] << 8) | ((uint32_t)dirbuf[pos + 12] << 16) | ((uint32_t)dirbuf[pos + 13] << 24);
		uint8_t name_len = dirbuf[pos + 32];
		const char *fname = (const char *)(dirbuf + pos + 33);

		if (name_len > 1 && iso_name_match(fname, name_len, name)) {
			if (out == NULL) {
				if (out_size) *out_size = size;
				kfree(dirbuf);
				kfree(sector);
				return 0;
			}
			if (size > max_size) size = max_size;
			uint32_t file_sectors = (size + 2047) / 2048;
			for (uint32_t s = 0; s < file_sectors; s++) {
				uint32_t chunk = 2048;
				uint32_t off = s * 2048;
				if (off + chunk > size) chunk = size - off;
				if (chunk == 2048) {
					if (read_raw(cd, extent + s, 1, out + off) != 0) { kfree(dirbuf); kfree(sector); return -1; }
				} else {
					if (read_raw(cd, extent + s, 1, sector) != 0) { kfree(dirbuf); kfree(sector); return -1; }
					memcpy(out + off, sector, chunk);
				}
			}
			if (out_size) *out_size = size;
			kfree(dirbuf);
			kfree(sector);
			return 0;
		}

		pos += len;
	}

	kfree(dirbuf);
	kfree(sector);
	return -1;
}

extern uint8_t grub_boot_img[];
extern uint8_t grub_boot_img_end[];
extern uint8_t grub_core_img[];
extern uint8_t grub_core_img_end[];

static int install_grub_mbr(struct disk_dev *source, struct disk_dev *target) {
	(void)source;
	uint32_t boot_size = (uint32_t)(grub_boot_img_end - grub_boot_img);
	uint32_t core_size = (uint32_t)(grub_core_img_end - grub_core_img);
	fprintf(&sputc, "[grub] embedded boot=%d core=%d\n", (int)boot_size, (int)core_size);
	if (boot_size != 512) { serial_puts("[grub] bad boot.img size\n"); return -1; }
	if (core_size == 0) { serial_puts("[grub] empty core.img\n"); return -1; }

	/* Build MBR: boot.img + our partition table */
	uint8_t *mbr = kmalloc(512);
	if (!mbr) return -1;
	memcpy(mbr, grub_boot_img, 512);

	memset(mbr + 446, 0, 64);
	uint8_t *p = mbr + 446;
	p[0] = 0x80; /* bootable */
	p[1] = 0x20; p[2] = 0x21; p[3] = 0x00; /* CHS start (dummy) */
	p[4] = 0x83; /* Linux/ext2 */
	p[5] = 0xFF; p[6] = 0xFF; p[7] = 0xFF; /* CHS end (dummy) */
	uint32_t start_lba = 2048;
	uint64_t total_512 = ((uint64_t)target->sector_count * target->sector_size) / 512;
	uint32_t part_sectors = (uint32_t)((total_512 > start_lba) ? (total_512 - start_lba) : 0);
	p[8]  = (uint8_t)(start_lba & 0xFF);
	p[9]  = (uint8_t)((start_lba >> 8) & 0xFF);
	p[10] = (uint8_t)((start_lba >> 16) & 0xFF);
	p[11] = (uint8_t)((start_lba >> 24) & 0xFF);
	p[12] = (uint8_t)(part_sectors & 0xFF);
	p[13] = (uint8_t)((part_sectors >> 8) & 0xFF);
	p[14] = (uint8_t)((part_sectors >> 16) & 0xFF);
	p[15] = (uint8_t)((part_sectors >> 24) & 0xFF);
	mbr[510] = 0x55;
	mbr[511] = 0xAA;

	if (write_raw(target, 0, 1, mbr) != 0) {
		serial_puts("[grub] MBR write failed\n");
		kfree(mbr);
		return -1;
	}
	kfree(mbr);
	serial_puts("[grub] MBR written\n");

	/* Write core.img starting at LBA 1 */
	uint32_t tgt_ss = target->sector_size;
	uint32_t total_bytes = (core_size + tgt_ss - 1) / tgt_ss * tgt_ss;
	uint8_t *buf = kmalloc(total_bytes);
	if (!buf) { serial_puts("[grub] core buf alloc failed\n"); return -1; }
	memset(buf, 0, total_bytes);
	memcpy(buf, grub_core_img, core_size);

	uint32_t sectors = total_bytes / tgt_ss;
	fprintf(&sputc, "[grub] writing core.img sectors=%d at lba=1\n", (int)sectors);
	for (uint32_t i = 0; i < sectors; i += 8) {
		uint32_t count = sectors - i;
		if (count > 8) count = 8;
		if (write_raw(target, 1 + i, count, buf + i * tgt_ss) != 0) {
			fprintf(&sputc, "[grub] core write failed at sector %d\n", (int)(1+i));
			kfree(buf);
			return -1;
		}
	}
	kfree(buf);
	serial_puts("[grub] core.img written\n");
	return 0;
}

static int write_file_to_ext2(ext2_fs_t *fs, const char *path, const uint8_t *data, uint32_t size) {
	FILE *f = ext2_fopen(fs, path, "w");
	if (!f) return -1;
	size_t written = ext2_fwrite(data, 1, size, f);
	ext2_fclose(f);
	return (written == size) ? 0 : -1;
}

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

	printf("\x1b[2J\x1b[HStubidOS Installer\n------------------\n");

	serial_puts("Initializing disks...\n");
	disk_init();

	printf("Detected disks (%d):\n", disk_count);
	for (int i = 0; i < disk_count; i++) {
		struct disk_dev *d = &connected_disks[i];
		printf(" [%d] %s type=%d sectors=%d size=%d\n",
		       i, d->readable_name, (int)d->type,
		       (uint32_t)d->sector_count, (uint32_t)d->sector_size);
	}

	struct disk_dev *source = find_installer_disk();
	struct disk_dev *target = find_main_drive();

	if (!source) {
		printf("ERROR: No installer (ATAPI/ISO) disk found.\n");
		serial_puts("ERROR: No installer disk.\n");
		goto halt;
	}
	if (!target) {
		printf("ERROR: No target ATA disk found.\n");
		serial_puts("ERROR: No target disk.\n");
		goto halt;
	}
	if (source == target) {
		printf("ERROR: Source and target are the same disk.\n");
		goto halt;
	}

	printf("\nSource (installer): %s\n", source->readable_name);
	printf("Target (main drive): %s\n", target->readable_name);
	printf("\nThis will ERASE target and install StubidOS+GRUB.\n");
	printf("Starting in 5 seconds...\n");
	wait_keypress();

	printf("\n[1/5] Installing GRUB MBR + core image...\n");
	if (install_grub_mbr(source, target) != 0) {
		printf("ERROR: Failed to install GRUB boot code.\n");
		goto halt;
	}
	printf("      OK\n");

	printf("[2/5] Formatting target partition as ext2...\n");
	struct disk_dev part = *target;
	part.lba_offset = 2048;
	uint64_t total_512 = ((uint64_t)target->sector_count * target->sector_size) / 512;
	if (total_512 > 2048) part.sector_count = ((total_512 - 2048) * 512) / part.sector_size;
	else { printf("ERROR: Disk too small.\n"); goto halt; }
	if (ext2_format(&part) != 0) {
		printf("ERROR: ext2_format failed.\n");
		goto halt;
	}
	printf("      OK\n");

	printf("[3/5] Mounting target ext2...\n");
	static ext2_fs_t target_fs;
	if (ext2_mount(&target_fs, &part) != 0) {
		printf("ERROR: mount failed.\n");
		goto halt;
	}
	printf("      OK\n");

	printf("[4/5] Copying kernel.bin from installer...\n");
	/* Find KERNEL.BIN on ISO and stream-copy to ext2 */
	uint32_t kernel_size = 0;
	{
		/* get size */
		if (iso9660_read_file(source, "KERNEL.BIN", NULL, 0, &kernel_size) != 0 || kernel_size == 0) {
			printf("ERROR: Could not find KERNEL.BIN on installer ISO.\n");
			goto halt;
		}
		printf("      kernel.bin size=%d bytes\n", (int)kernel_size);
		uint8_t *kernel_buf = kmalloc(kernel_size);
		if (!kernel_buf) { printf("ERROR: out of memory for kernel.bin\n"); goto halt; }
		if (iso9660_read_file(source, "KERNEL.BIN", kernel_buf, kernel_size, &kernel_size) != 0) {
			printf("ERROR: Could not read KERNEL.BIN from installer ISO.\n");
			kfree(kernel_buf);
			goto halt;
		}

		ext2_mkdir(&target_fs, "/boot");
		ext2_mkdir(&target_fs, "/boot/grub");

		if (write_file_to_ext2(&target_fs, "/boot/kernel.bin", kernel_buf, kernel_size) != 0) {
			printf("ERROR: Failed to write /boot/kernel.bin\n");
			kfree(kernel_buf);
			goto halt;
		}
		kfree(kernel_buf);
	}
	printf("      OK\n");

	printf("[5/5] Writing grub.cfg...\n");
	const char *grub_cfg =
		"set timeout=0\n"
		"set default=0\n\n"
		"menuentry \"StubidOS\" {\n"
		"    multiboot2 /boot/kernel.bin\n"
		"    boot\n"
		"}\n";
	uint32_t cfg_len = 0;
	while (grub_cfg[cfg_len]) cfg_len++;
	if (write_file_to_ext2(&target_fs, "/boot/grub/grub.cfg", (const uint8_t *)grub_cfg, cfg_len) != 0) {
		printf("ERROR: Failed to write /boot/grub/grub.cfg\n");
		goto halt;
	}
	printf("      OK\n");

	printf("\nInstallation complete.\n");
	printf("You can reboot from the main drive.\n");
	serial_puts("Installation complete.\n");

halt:
	for (;;) {
		yield();
		__asm__ volatile("hlt");
	}
}

void kmain(void) {
	installer_main();
}
