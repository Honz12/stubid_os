#include <stdint.h>

#define EXT2_SUPER_MAGIC 0xEF53

typedef struct __attribute__((packed)) {
	uint32_t s_inodes_count;
	uint32_t s_blocks_count;
	uint32_t s_r_blocks_count; // reserved for superuser
	uint32_t s_free_blocks_count;
	uint32_t s_free_inodes_count;
	uint32_t s_first_data_block; // 0 for blocksize>1024, 1 for blocksize==1024
	uint32_t s_log_block_size; // block size = 1024 << s_log_block_size
	uint32_t s_log_frag_size;
	uint32_t s_blocks_per_group;
	uint32_t s_frags_per_group;
	uint32_t s_inodes_per_group;
	uint32_t s_mtime;
	uint32_t s_wtime;
	uint16_t s_mnt_count;
	uint16_t s_max_mnt_count;
	uint16_t s_magic; // 0xEF53
	uint16_t s_state; // 1 clean, 2 errors
	uint16_t s_errors;
	uint16_t s_minor_rev_level;
	uint32_t s_lastcheck;
	uint32_t s_checkinterval;
	uint32_t s_creator_os;
	uint32_t s_rev_level; // 0 = original, 1 = dynamic (EXT2_DYNAMIC_REV)
	uint16_t s_def_resuid;
	uint16_t s_def_resgid;

	// rev >= 1 fields
	uint32_t s_first_ino; // usually 11
	uint16_t s_inode_size; // usually 128 (rev0) or 256
	uint16_t s_block_group_nr;
	uint32_t s_feature_compat;
	uint32_t s_feature_incompat;
	uint32_t s_feature_ro_compat;
	uint8_t  s_uuid[16];
	uint8_t  s_volume_name[16];
	// ... rest can be ignored for a basic driver/formatter
} ext2_superblock_t;
