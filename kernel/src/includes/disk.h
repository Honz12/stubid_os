#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define MAX_DISK_COUNT 4

enum disk_type {
	DISK_TYPE_NONE = 0,
	DISK_TYPE_ATA,
	DISK_TYPE_ATAPI,
};

struct disk_dev {
	char readable_name[32]; // human-readable name, padded with '\0'
	
	uint32_t sector_size;
	uint64_t sector_count;

	uint8_t type;
	uint8_t drive_id;
	bool present;
	bool read_only;
	uint64_t lba_offset; // partition/start offset (sectors)

	void *driver_data;

	int (*read_sectors)(struct disk_dev *dev, uint64_t lba, uint32_t count, void *buf);
	int (*write_sectors)(struct disk_dev *dev, uint64_t lba, uint32_t count, const void *buf);
	// add more
};

extern struct disk_dev connected_disks[MAX_DISK_COUNT];
extern int disk_count;

void disk_init(void);

