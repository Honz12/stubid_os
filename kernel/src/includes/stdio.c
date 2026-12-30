#include "stdio.h"
#include "../drivers/vga.h"

static uint8_t current_attr = 0x07;
static char ansi_buffer[64];
static int8_t ansi_caret = -1;

uint32_t str_to_uint32(const char *str, uint32_t *value) {
	/// Returns the lenght of the string converted
	
	uint32_t l = 0;
	*value = 0;

	while (str[l]) {
		if ('0' <= str[l] && str[l] <= '9') {
			*value *= 10;
			*value += str[l] - '0';
		}
		else {
			return l;
		}
		l++;
	}
	return l;
}

int add_ansi_code_char(char c) {
	switch (c) {
		case 'A':
			{
				uint16_t vga_caret = vga_get_caret();
				uint8_t caret_x = vga_caret & 0x00FF;
				uint8_t caret_y = vga_caret >> 8;
				uint32_t n;
				if (!str_to_uint32(ansi_buffer + 1, &n)) {
					n = 1;
				}
				vga_home(caret_y - n, caret_x);
			}
			break;
		case 'B':
			{
				uint16_t vga_caret = vga_get_caret();
				uint8_t caret_x = vga_caret & 0x00FF;
				uint8_t caret_y = vga_caret >> 8;
				uint32_t n;
				if (!str_to_uint32(ansi_buffer + 1, &n)) {
					n = 1;
				}
				vga_home(caret_y + n, caret_x);
			}
			break;
		case 'C':
			{
				uint16_t vga_caret = vga_get_caret();
				uint8_t caret_x = vga_caret & 0x00FF;
				uint8_t caret_y = vga_caret >> 8;
				uint32_t n;
				if (!str_to_uint32(ansi_buffer + 1, &n)) {
					n = 1;
				}
				vga_home(caret_y, caret_x - n);
			}
			break;
		case 'D':
			{
				uint16_t vga_caret = vga_get_caret();
				uint8_t caret_x = vga_caret & 0x00FF;
				uint8_t caret_y = vga_caret >> 8;
				uint32_t n;
				if (!str_to_uint32(ansi_buffer + 1, &n)) {
					n = 1;
				}
				vga_home(caret_y, caret_x - n);
			}
			break;

		if (ansi_caret >= (long)sizeof(ansi_buffer)) {
			return 1;
		}
		ansi_buffer[ansi_caret] = c;
		ansi_caret++;
	
	return 0;
}

int putchar(char c) {
	if (ansi_caret < 0) {
		vga_putc(c, current_attr);
	}
	else { // ANSI escape code sequence started
		add_ansi_code_char(c);
	}
	return 0;
}

int puts(const char *s) {
	while (*s) {
		putchar(*s);
		s++;
	}
	return 0;
}

