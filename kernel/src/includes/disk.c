#include "disk.h"
#include <heap.h>
#include <io.h>
#include <memory.h>
#include <serial.h>
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define ATA_REG_DATA       0
#define ATA_REG_ERROR      1
#define ATA_REG_FEATURES   1
#define ATA_REG_SECCOUNT0  2
#define ATA_REG_LBA0       3
#define ATA_REG_LBA1       4
#define ATA_REG_LBA2       5
#define ATA_REG_HDDEVSEL   6
#define ATA_REG_COMMAND    7
#define ATA_REG_STATUS     7

#define ATA_SR_BSY  0x80
#define ATA_SR_DRDY 0x40
#define ATA_SR_DF   0x20
#define ATA_SR_DRQ  0x08
#define ATA_SR_ERR  0x01

#define ATA_CMD_READ_PIO        0x20
#define ATA_CMD_READ_PIO_EXT    0x24
#define ATA_CMD_WRITE_PIO       0x30
#define ATA_CMD_WRITE_PIO_EXT   0x34
#define ATA_CMD_IDENTIFY        0xEC
#define ATA_CMD_IDENTIFY_PACKET 0xA1
#define ATA_CMD_PACKET          0xA0

#define ATAPI_SECTOR_SIZE 2048

typedef struct {
	uint16_t io_base;
	uint16_t ctrl_base;
	uint8_t  drive_sel;   /* 0xA0 master, 0xB0 slave */
	bool     lba48;
	bool     atapi;
} ata_dev_t;

struct disk_dev connected_disks[MAX_DISK_COUNT];
static ata_dev_t ata_devs[MAX_DISK_COUNT];
int disk_count = 0;

static int sputc(char c){ serial_putc(c); return 0; }

static inline void ata_io_wait(uint16_t ctrl_base) {
	/* 400ns delay: read alternate status 4 times */
	(void)inb(ctrl_base);
	(void)inb(ctrl_base);
	(void)inb(ctrl_base);
	(void)inb(ctrl_base);
}

static int ata_poll(uint16_t io_base, bool wait_drq) {
	/* Wait for BSY to clear, then optionally require DRQ */
	uint8_t status = 0;
	for (uint32_t i = 0; i < 100000; i++) {
		status = inb(io_base + ATA_REG_STATUS);
		if (status == 0) { fprintf(&sputc,"[ata_poll] status=0\n"); return -1; }
		if (status & (ATA_SR_ERR | ATA_SR_DF)) {
			uint8_t err = inb(io_base + ATA_REG_ERROR);
			fprintf(&sputc,"[ata_poll] err status=%x err=%x\n", (unsigned)status, (unsigned)err);
			return -1;
		}
		if (!(status & ATA_SR_BSY)) {
			if (!wait_drq) return 0;
			if (status & ATA_SR_DRQ) return 0;
		}
	}
	fprintf(&sputc,"[ata_poll] timeout status=%x\n", (unsigned)status);
	return -1;
}

static void ata_select(uint16_t io_base, uint16_t ctrl_base, uint8_t drive_sel) {
	outb(io_base + ATA_REG_HDDEVSEL, drive_sel);
	ata_io_wait(ctrl_base);
}

static void ata_copy_model(char *dst, const uint16_t *identify_words) {
	/* Model string is words 27..46 (40 chars), bytes swapped within each word */
	for (int i = 0; i < 20; i++) {
		uint16_t w = identify_words[27 + i];
		dst[i * 2] = (char)(w >> 8);
		dst[i * 2 + 1] = (char)(w & 0xFF);
	}
	dst[40] = '\0';
	/* Trim trailing spaces */
	for (int i = 39; i >= 0; i--) {
		if (dst[i] == ' ' || dst[i] == '\0') dst[i] = '\0';
		else break;
	}
	/* If empty, give a default */
	if (dst[0] == '\0') {
		const char *def = "ATA Device";
		for (int i = 0; def[i] && i < 31; i++) dst[i] = def[i];
		dst[31] = '\0';
	}
}

static int ata_pio_read_sectors(struct disk_dev *dev, uint64_t lba, uint32_t count, void *buf) {
	ata_dev_t *d = (ata_dev_t *)dev->driver_data;
	if (!d || count == 0) return -1;

	uint8_t *out = (uint8_t *)buf;
	for (uint32_t i = 0; i < count; i++) {
		uint64_t cur = lba + dev->lba_offset + i;

		ata_select(d->io_base, d->ctrl_base, d->drive_sel);
		if (d->lba48 && cur > 0x0FFFFFFFULL) {
			outb(d->io_base + ATA_REG_HDDEVSEL, (uint8_t)(0x40 | ((d->drive_sel & 0x10) ? 0x10 : 0)));
			outb(d->io_base + ATA_REG_SECCOUNT0, 0);
			outb(d->io_base + ATA_REG_LBA0, (uint8_t)(cur >> 24));
			outb(d->io_base + ATA_REG_LBA1, (uint8_t)(cur >> 32));
			outb(d->io_base + ATA_REG_LBA2, (uint8_t)(cur >> 40));
			outb(d->io_base + ATA_REG_SECCOUNT0, 1);
			outb(d->io_base + ATA_REG_LBA0, (uint8_t)(cur));
			outb(d->io_base + ATA_REG_LBA1, (uint8_t)(cur >> 8));
			outb(d->io_base + ATA_REG_LBA2, (uint8_t)(cur >> 16));
			outb(d->io_base + ATA_REG_COMMAND, ATA_CMD_READ_PIO_EXT);
		} else {
			outb(d->io_base + ATA_REG_HDDEVSEL, (uint8_t)(0xE0 | ((d->drive_sel & 0x10) ? 0x10 : 0) | ((cur >> 24) & 0x0F)));
			outb(d->io_base + ATA_REG_SECCOUNT0, 1);
			outb(d->io_base + ATA_REG_LBA0, (uint8_t)(cur));
			outb(d->io_base + ATA_REG_LBA1, (uint8_t)(cur >> 8));
			outb(d->io_base + ATA_REG_LBA2, (uint8_t)(cur >> 16));
			outb(d->io_base + ATA_REG_COMMAND, ATA_CMD_READ_PIO);
		}

		if (ata_poll(d->io_base, true) != 0) return -1;

		uint16_t *wout = (uint16_t *)(out + i * dev->sector_size);
		for (uint32_t w = 0; w < dev->sector_size / 2; w++) {
			wout[w] = inw(d->io_base + ATA_REG_DATA);
		}
	}
	return 0;
}

static int ata_pio_write_sectors(struct disk_dev *dev, uint64_t lba, uint32_t count, const void *buf) {
	ata_dev_t *d = (ata_dev_t *)dev->driver_data;
	if (!d || count == 0) return -1;

	const uint8_t *inbuf = (const uint8_t *)buf;
	for (uint32_t i = 0; i < count; i++) {
		uint64_t cur = lba + dev->lba_offset + i;

		ata_select(d->io_base, d->ctrl_base, d->drive_sel);
		if (d->lba48 && cur > 0x0FFFFFFFULL) {
			outb(d->io_base + ATA_REG_HDDEVSEL, (uint8_t)(0x40 | ((d->drive_sel & 0x10) ? 0x10 : 0)));
			outb(d->io_base + ATA_REG_SECCOUNT0, 0);
			outb(d->io_base + ATA_REG_LBA0, (uint8_t)(cur >> 24));
			outb(d->io_base + ATA_REG_LBA1, (uint8_t)(cur >> 32));
			outb(d->io_base + ATA_REG_LBA2, (uint8_t)(cur >> 40));
			outb(d->io_base + ATA_REG_SECCOUNT0, 1);
			outb(d->io_base + ATA_REG_LBA0, (uint8_t)(cur));
			outb(d->io_base + ATA_REG_LBA1, (uint8_t)(cur >> 8));
			outb(d->io_base + ATA_REG_LBA2, (uint8_t)(cur >> 16));
			outb(d->io_base + ATA_REG_COMMAND, ATA_CMD_WRITE_PIO_EXT);
		} else {
			outb(d->io_base + ATA_REG_HDDEVSEL, (uint8_t)(0xE0 | ((d->drive_sel & 0x10) ? 0x10 : 0) | ((cur >> 24) & 0x0F)));
			outb(d->io_base + ATA_REG_SECCOUNT0, 1);
			outb(d->io_base + ATA_REG_LBA0, (uint8_t)(cur));
			outb(d->io_base + ATA_REG_LBA1, (uint8_t)(cur >> 8));
			outb(d->io_base + ATA_REG_LBA2, (uint8_t)(cur >> 16));
			outb(d->io_base + ATA_REG_COMMAND, ATA_CMD_WRITE_PIO);
		}

		if (ata_poll(d->io_base, true) != 0) return -1;

		const uint16_t *win = (const uint16_t *)(inbuf + i * dev->sector_size);
		for (uint32_t w = 0; w < dev->sector_size / 2; w++) {
			outw(d->io_base + ATA_REG_DATA, win[w]);
		}

		/* Flush cache (simple: wait for BSY clear) */
		ata_io_wait(d->ctrl_base);
		if (ata_poll(d->io_base, false) != 0) return -1;
	}
	return 0;
}

static int atapi_read_sectors(struct disk_dev *dev, uint64_t lba, uint32_t count, void *buf) {
	ata_dev_t *d = (ata_dev_t *)dev->driver_data;
	if (!d || !d->atapi || count == 0) return -1;

	uint8_t *out = (uint8_t *)buf;
	for (uint32_t i = 0; i < count; i++) {
		uint32_t cur_lba = (uint32_t)(lba + dev->lba_offset + i);

		ata_select(d->io_base, d->ctrl_base, d->drive_sel);
		outb(d->io_base + ATA_REG_FEATURES, 0x00);
		outb(d->io_base + ATA_REG_LBA1, (uint8_t)(ATAPI_SECTOR_SIZE & 0xFF));      /* byte count limit low */
		outb(d->io_base + ATA_REG_LBA2, (uint8_t)((ATAPI_SECTOR_SIZE >> 8) & 0xFF)); /* byte count limit high */
		outb(d->io_base + ATA_REG_COMMAND, ATA_CMD_PACKET);

		if (ata_poll(d->io_base, true) != 0) return -1;

		/* SCSI READ(12) packet (12 bytes = 6 words, big-endian fields) */
		uint8_t packet[12];
		memset(packet, 0, sizeof(packet));
		packet[0] = 0xA8; /* READ(12) */
		packet[2] = (uint8_t)(cur_lba >> 24);
		packet[3] = (uint8_t)(cur_lba >> 16);
		packet[4] = (uint8_t)(cur_lba >> 8);
		packet[5] = (uint8_t)(cur_lba);
		packet[9] = 1; /* transfer length = 1 block */

		const uint16_t *pw = (const uint16_t *)packet;
		for (int w = 0; w < 6; w++) {
			outw(d->io_base + ATA_REG_DATA, pw[w]);
		}

		if (ata_poll(d->io_base, true) != 0) return -1;

		/* Read actual byte count transferred */
		uint16_t hi = inb(d->io_base + ATA_REG_LBA2);
		uint16_t lo = inb(d->io_base + ATA_REG_LBA1);
		uint16_t byte_count = (hi << 8) | lo;
		if (byte_count == 0) byte_count = ATAPI_SECTOR_SIZE;

		uint16_t *wout = (uint16_t *)(out + i * ATAPI_SECTOR_SIZE);
		uint16_t words = (byte_count + 1) / 2;
		for (uint16_t w = 0; w < words; w++) {
			uint16_t val = inw(d->io_base + ATA_REG_DATA);
			if (w < ATAPI_SECTOR_SIZE / 2) wout[w] = val;
		}

		/* Drain any leftover data */
		while (inb(d->io_base + ATA_REG_STATUS) & ATA_SR_DRQ) {
			(void)inw(d->io_base + ATA_REG_DATA);
		}
	}
	return 0;
}

static int atapi_write_sectors(struct disk_dev *dev, uint64_t lba, uint32_t count, const void *buf) {
	(void)dev; (void)lba; (void)count; (void)buf;
	return -1; /* read-only */
}

static uint64_t atapi_read_capacity(ata_dev_t *d) {
	/* SCSI READ CAPACITY(10) */
	ata_select(d->io_base, d->ctrl_base, d->drive_sel);
	outb(d->io_base + ATA_REG_FEATURES, 0x00);
	outb(d->io_base + ATA_REG_LBA1, 8);    /* byte count limit low */
	outb(d->io_base + ATA_REG_LBA2, 0);    /* byte count limit high */
	outb(d->io_base + ATA_REG_COMMAND, ATA_CMD_PACKET);

	if (ata_poll(d->io_base, true) != 0) return 0;

	uint8_t packet[12];
	memset(packet, 0, sizeof(packet));
	packet[0] = 0x25; /* READ CAPACITY(10) */

	const uint16_t *pw = (const uint16_t *)packet;
	for (int w = 0; w < 6; w++) {
		outw(d->io_base + ATA_REG_DATA, pw[w]);
	}

	if (ata_poll(d->io_base, true) != 0) return 0;

	uint16_t hi = inb(d->io_base + ATA_REG_LBA2);
	uint16_t lo = inb(d->io_base + ATA_REG_LBA1);
	uint16_t byte_count = (hi << 8) | lo;
	if (byte_count == 0) byte_count = 8;

	uint8_t data[8];
	memset(data, 0, sizeof(data));
	uint16_t words = (byte_count + 1) / 2;
	for (uint16_t w = 0; w < words; w++) {
		uint16_t val = inw(d->io_base + ATA_REG_DATA);
		if (w * 2 < sizeof(data)) data[w * 2] = (uint8_t)(val & 0xFF);
		if (w * 2 + 1 < sizeof(data)) data[w * 2 + 1] = (uint8_t)(val >> 8);
	}

	/* Drain leftover */
	while (inb(d->io_base + ATA_REG_STATUS) & ATA_SR_DRQ) {
		(void)inw(d->io_base + ATA_REG_DATA);
	}

	uint32_t last_lba = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
	                    ((uint32_t)data[2] << 8) | (uint32_t)data[3];
	/* READ CAPACITY returns last LBA, so total sectors = last_lba + 1 */
	return (uint64_t)last_lba + 1;
}

static bool probe_ata_slot(uint16_t io_base, uint16_t ctrl_base, uint8_t drive) {
	if (disk_count >= MAX_DISK_COUNT) return false;

	struct disk_dev tmp;
	ata_dev_t adtmp;
	memset(&tmp, 0, sizeof(tmp));
	memset(&adtmp, 0, sizeof(adtmp));

	tmp.sector_size = 512;

	/* Select drive */
	outb(io_base + ATA_REG_HDDEVSEL, 0xA0 | (drive << 4));
	ata_io_wait(ctrl_base);

	/* Zero LBA/count regs */
	outb(io_base + ATA_REG_SECCOUNT0, 0);
	outb(io_base + ATA_REG_LBA0, 0);
	outb(io_base + ATA_REG_LBA1, 0);
	outb(io_base + ATA_REG_LBA2, 0);

	/* Send IDENTIFY */
	outb(io_base + ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
	ata_io_wait(ctrl_base);

	uint8_t status = inb(io_base + ATA_REG_STATUS);
	if (status == 0x00 || status == 0xFF) {
		return false; /* no device */
	}

	/* Wait for BSY to clear */
	for (uint32_t i = 0; i < 100000; i++) {
		status = inb(io_base + ATA_REG_STATUS);
		if (!(status & ATA_SR_BSY)) break;
	}

	/* Detect ATAPI */
	uint8_t lba1 = inb(io_base + ATA_REG_LBA1);
	uint8_t lba2 = inb(io_base + ATA_REG_LBA2);
	bool atapi = false;
	if ((lba1 == 0x14 && lba2 == 0xEB) || (lba1 == 0x69 && lba2 == 0x96)) {
		atapi = true;
	}

	if (atapi) {
		outb(io_base + ATA_REG_COMMAND, ATA_CMD_IDENTIFY_PACKET);
		ata_io_wait(ctrl_base);
		for (uint32_t i = 0; i < 100000; i++) {
			status = inb(io_base + ATA_REG_STATUS);
			if (status & ATA_SR_ERR) return false;
			if (!(status & ATA_SR_BSY) && (status & ATA_SR_DRQ)) break;
		}
	} else {
		/* ATA device: wait for DRQ or ERR */
		for (uint32_t i = 0; i < 100000; i++) {
			status = inb(io_base + ATA_REG_STATUS);
			if (status & ATA_SR_ERR) return false;
			if (!(status & ATA_SR_BSY) && (status & ATA_SR_DRQ)) break;
		}
	}

	status = inb(io_base + ATA_REG_STATUS);
	if (!(status & ATA_SR_DRQ)) {
		return false;
	}

	uint16_t identify[256];
	for (int i = 0; i < 256; i++) {
		identify[i] = inw(io_base + ATA_REG_DATA);
	}

	adtmp.io_base = io_base;
	adtmp.ctrl_base = ctrl_base;
	adtmp.drive_sel = (uint8_t)(0xA0 | (drive << 4));
	adtmp.atapi = atapi;
	adtmp.lba48 = (!atapi && (identify[83] & (1 << 10)) != 0);

	ata_copy_model(tmp.readable_name, identify);

	tmp.present = true;
	tmp.drive_id = (uint8_t)disk_count;

	if (atapi) {
		tmp.type = DISK_TYPE_ATAPI;
		tmp.sector_size = ATAPI_SECTOR_SIZE;
		tmp.read_only = true;
		tmp.read_sectors = atapi_read_sectors;
		tmp.write_sectors = atapi_write_sectors;
		/* Store temp driver so we can query capacity */
		ata_devs[disk_count] = adtmp;
		connected_disks[disk_count] = tmp;
		connected_disks[disk_count].driver_data = &ata_devs[disk_count];
		connected_disks[disk_count].sector_count = atapi_read_capacity(&ata_devs[disk_count]);
		disk_count++;
		return true;
	} else {
		tmp.type = DISK_TYPE_ATA;
		tmp.sector_size = 512;
		if (adtmp.lba48) {
			uint64_t sectors = 0;
			sectors |= (uint64_t)identify[100];
			sectors |= (uint64_t)identify[101] << 16;
			sectors |= (uint64_t)identify[102] << 32;
			sectors |= (uint64_t)identify[103] << 48;
			tmp.sector_count = sectors;
		} else {
			tmp.sector_count = (uint32_t)identify[60] | ((uint32_t)identify[61] << 16);
		}
		tmp.read_only = false;
		tmp.read_sectors = ata_pio_read_sectors;
		tmp.write_sectors = ata_pio_write_sectors;

		ata_devs[disk_count] = adtmp;
		connected_disks[disk_count] = tmp;
		connected_disks[disk_count].driver_data = &ata_devs[disk_count];
		disk_count++;
		return true;
	}
}

void disk_init(void) {
	memset(connected_disks, 0, sizeof(connected_disks));
	memset(ata_devs, 0, sizeof(ata_devs));
	disk_count = 0;

	/* Probe in a stable order; only present disks are added to the list. */
	probe_ata_slot(0x1F0, 0x3F6, 0); /* primary master */
	probe_ata_slot(0x1F0, 0x3F6, 1); /* primary slave */
	probe_ata_slot(0x170, 0x376, 0); /* secondary master */
	probe_ata_slot(0x170, 0x376, 1); /* secondary slave */
}
