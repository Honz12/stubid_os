#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <disk.h>

#include "../drivers/fs_ext2.h"

typedef struct FILE {
	ext2_fs_t *fs;
	uint32_t inode_no;
	uint32_t pos;
	uint32_t flags;
	bool eof;
	bool error;
	bool used;
	ext2_inode_t inode;
} FILE;

FILE *fopen(const char *name, const char *mode);
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
int fseek(FILE *stream, long offset, int whence);
long ftell(FILE *stream);
int fclose(FILE *stream);
int mkdir(const char *path);
int rename(const char *oldpath, const char *newpath);

/* Bind the generic file API to an ext2 filesystem */
void file_set_fs(ext2_fs_t *fs);
