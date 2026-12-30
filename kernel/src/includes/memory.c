#include <stddef.h>
#include <stdint.h>

void *memcpy(void *restrict dst, const void *restrict src, size_t n) {
	uint8_t *d = (uint8_t *)dst;
	const uint8_t *s = (const uint8_t *)src;
	for (size_t i = 0; i < n; i++) {
		d[i] = s[i];
	}
	return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
	uint8_t *d = (uint8_t *)dst;
	const uint8_t *s = (const uint8_t *)src;

	if (d == s || n == 0) {
		return dst;
	}

	if (d < s) {
		// Safe to copy forward
		for (size_t i = 0; i < n; i++) {
			d[i] = s[i];
		}
	} else {
		// Overlapping region where dst is ahead of src: copy backward
		for (size_t i = n; i > 0; i--) {
			d[i - 1] = s[i - 1];
		}
	}
	return dst;
}

void *memset(void *dst, int val, size_t n) {
	uint8_t *d = (uint8_t *)dst;
	uint8_t byte = (uint8_t)val;
	for (size_t i = 0; i < n; i++) {
		d[i] = byte;
	}
	return dst;
}
