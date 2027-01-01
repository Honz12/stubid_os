#include "file.h"
#include "../drivers/fs_ext2.h"
#include <stddef.h>

static ext2_fs_t *g_fs = NULL;

void file_set_fs(ext2_fs_t *fs) {
	g_fs = fs;
}

FILE *fopen(const char *name, const char *mode) {
	if (!g_fs) return NULL;
	return ext2_fopen(g_fs, name, mode);
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream) {
	return ext2_fread(ptr, size, nmemb, stream);
}

size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream) {
	return ext2_fwrite(ptr, size, nmemb, stream);
}

int fseek(FILE *stream, long offset, int whence) {
	return ext2_fseek(stream, offset, whence);
}

long ftell(FILE *stream) {
	return ext2_ftell(stream);
}

int fclose(FILE *stream) {
	return ext2_fclose(stream);
}

int mkdir(const char *path) {
	if (!g_fs) return -1;
	return ext2_mkdir(g_fs, path);
}

int rename(const char *oldpath, const char *newpath) {
	if (!g_fs) return -1;
	return ext2_rename(g_fs, oldpath, newpath);
}
