#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <disk.h>

#define EXT2_SUPER_MAGIC 0xEF53
#define EXT2_ROOT_INO 2

#define EXT2_S_IFREG  0x8000
#define EXT2_S_IFDIR  0x4000

#define EXT2_FT_UNKNOWN  0
#define EXT2_FT_REG_FILE 1
#define EXT2_FT_DIR      2

#define EXT2_O_READ  0x1
#define EXT2_O_WRITE 0x2
#define EXT2_O_CREATE 0x4
#define EXT2_O_TRUNC 0x8
#define EXT2_O_APPEND 0x10

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

typedef struct __attribute__((packed)) {
	uint32_t s_inodes_count;
	uint32_t s_blocks_count;
	uint32_t s_r_blocks_count;
	uint32_t s_free_blocks_count;
	uint32_t s_free_inodes_count;
	uint32_t s_first_data_block;
	uint32_t s_log_block_size;
	uint32_t s_log_frag_size;
	uint32_t s_blocks_per_group;
	uint32_t s_frags_per_group;
	uint32_t s_inodes_per_group;
	uint32_t s_mtime;
	uint32_t s_wtime;
	uint16_t s_mnt_count;
	uint16_t s_max_mnt_count;
	uint16_t s_magic;
	uint16_t s_state;
	uint16_t s_errors;
	uint16_t s_minor_rev_level;
	uint32_t s_lastcheck;
	uint32_t s_checkinterval;
	uint32_t s_creator_os;
	uint32_t s_rev_level;
	uint16_t s_def_resuid;
	uint16_t s_def_resgid;

	/* rev >= 1 */
	uint32_t s_first_ino;
	uint16_t s_inode_size;
	uint16_t s_block_group_nr;
	uint32_t s_feature_compat;
	uint32_t s_feature_incompat;
	uint32_t s_feature_ro_compat;
	uint8_t  s_uuid[16];
	uint8_t  s_volume_name[16];
	uint8_t  s_last_mounted[64];
	uint32_t s_algo_bitmap;
	uint8_t  s_prealloc_blocks;
	uint8_t  s_prealloc_dir_blocks;
	uint16_t s_align;
	uint8_t  s_journal_uuid[16];
	uint32_t s_journal_inum;
	uint32_t s_journal_dev;
	uint32_t s_last_orphan;
} ext2_superblock_t;

typedef struct __attribute__((packed)) {
	uint32_t bg_block_bitmap;
	uint32_t bg_inode_bitmap;
	uint32_t bg_inode_table;
	uint16_t bg_free_blocks_count;
	uint16_t bg_free_inodes_count;
	uint16_t bg_used_dirs_count;
	uint16_t bg_pad;
	uint8_t  bg_reserved[12];
} ext2_bgdt_t;

#define EXT2_NDIR_BLOCKS  12
#define EXT2_IND_BLOCK    12
#define EXT2_DIND_BLOCK   13
#define EXT2_TIND_BLOCK   14
#define EXT2_N_BLOCKS     15

typedef struct __attribute__((packed)) {
	uint16_t i_mode;
	uint16_t i_uid;
	uint32_t i_size;
	uint32_t i_atime;
	uint32_t i_ctime;
	uint32_t i_mtime;
	uint32_t i_dtime;
	uint16_t i_gid;
	uint16_t i_links_count;
	uint32_t i_blocks;
	uint32_t i_flags;
	uint32_t i_osd1;
	uint32_t i_block[EXT2_N_BLOCKS];
	uint32_t i_generation;
	uint32_t i_file_acl;
	uint32_t i_dir_acl;
	uint32_t i_faddr;
	uint8_t  i_osd2[12];
} ext2_inode_t;

typedef struct __attribute__((packed)) {
	uint32_t inode;
	uint16_t rec_len;
	uint8_t  name_len;
	uint8_t  file_type;
	char     name[];
} ext2_dirent_t;

typedef struct {
	struct disk_dev *dev;
	ext2_superblock_t sb;
	uint32_t block_size;
	uint32_t inode_size;
	uint32_t groups_count;
	uint32_t bgdt_block;
	bool mounted;
} ext2_fs_t;

typedef struct FILE FILE;

int ext2_format(struct disk_dev *dev);
int ext2_mount(ext2_fs_t *fs, struct disk_dev *dev);
FILE *ext2_fopen(ext2_fs_t *fs, const char *name, const char *mode);
size_t ext2_fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
size_t ext2_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
int ext2_fseek(FILE *stream, long offset, int whence);
long ext2_ftell(FILE *stream);
int ext2_fclose(FILE *stream);
int ext2_mkdir(ext2_fs_t *fs, const char *path);
int ext2_rename(ext2_fs_t *fs, const char *oldpath, const char *newpath);
