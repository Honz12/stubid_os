#include <serial.h>
#include <memory.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "stdio.h"
#include "../drivers/vga.h"
#include "../drivers/keyboard.h"

#ifndef VGA_WIDTH
#define VGA_WIDTH 80
#endif

#ifndef VGA_HEIGHT
#define VGA_HEIGHT 25
#endif

static uint8_t current_attr = 0x07;
static char ansi_buffer[64];
static int8_t ansi_caret = -1;

uint32_t str_to_uint32(const char *str, uint32_t *value) {
	/// Returns the length of the string converted
	uint32_t l = 0;
	*value = 0;

	while (str[l]) {
		if ('0' <= str[l] && str[l] <= '9') {
			*value *= 10;
			*value += (uint32_t)(str[l] - '0');
		}
		else {
			return l;
		}
		l++;
	}
	return l;
}

static void ansi_buffer_clear(void) {
	memset(ansi_buffer, 0, sizeof(ansi_buffer));
	ansi_caret = -1;
}

static uint8_t clamp_u8(int32_t val, int32_t min_v, int32_t max_v) {
	if (val < min_v) return (uint8_t)min_v;
	if (val > max_v) return (uint8_t)max_v;
	return (uint8_t)val;
}

static void parse_csi_params(const char *buf, uint32_t *out, int max_params, int *count) {
	/* buf points at CSI params (after '['). Parses semicolon-separated decimal params. */
	*count = 0;
	const char *p = buf;
	while (*p && *count < max_params) {
		if (*p == ';') {
			out[*count] = 0; /* missing param => 0 (caller applies default) */
			(*count)++;
			p++;
			continue;
		}
		if (*p >= '0' && *p <= '9') {
			uint32_t v = 0;
			uint32_t len = str_to_uint32(p, &v);
			if (len == 0) break;
			out[*count] = v;
			(*count)++;
			p += len;
			if (*p == ';') {
				p++;
				/* allow trailing semicolon to mean an empty next param */
				if (*p == '\0') {
					if (*count < max_params) out[*count] = 0;
					(*count)++;
				}
				continue;
			}
			break;
		}
		/* unknown char inside params */
		break;
	}
}

static uint8_t ansi_color_to_vga(uint32_t n, bool bright) {
	/* ANSI: 0 black,1 red,2 green,3 yellow,4 blue,5 magenta,6 cyan,7 white */
	static const uint8_t map[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
	uint8_t base = map[n & 7];
	if (bright) base += 8;
	return base;
}

int add_ansi_code_char(char c) {
	switch (c) {
		case 'A': // CUU - Cursor Up
		case 'B': // CUD - Cursor Down
		case 'C': // CUF - Cursor Forward (Right)
		case 'D': // CUB - Cursor Back (Left)
			{
				uint16_t vga_caret = vga_get_caret();
				int32_t caret_x = (int32_t)(vga_caret & 0xFF);
				int32_t caret_y = (int32_t)((vga_caret >> 8) & 0xFF);
				uint32_t n = 1;

				if (ansi_caret > 0 && ansi_buffer[0] == '[') {
					if (!str_to_uint32(ansi_buffer + 1, &n) || n == 0) {
						n = 1;
					}
				}

				if (c == 'A') caret_y -= (int32_t)n;
				else if (c == 'B') caret_y += (int32_t)n;
				else if (c == 'C') caret_x += (int32_t)n;
				else if (c == 'D') caret_x -= (int32_t)n;

				vga_home(
					clamp_u8(caret_y, 1, VGA_HEIGHT),
					clamp_u8(caret_x, 1, VGA_WIDTH)
				);
				ansi_buffer_clear();
			}
			break;
		case 'H': // CUP - Cursor Position (row;col, 1-based). \x1b[H or \x1b[;H => home
		case 'f':
			{
				uint32_t params[2] = {0, 0};
				int count = 0;
				if (ansi_caret > 0 && ansi_buffer[0] == '[') {
					parse_csi_params(ansi_buffer + 1, params, 2, &count);
				}
				uint32_t row = (count >= 1 && params[0] != 0) ? params[0] : 1;
				uint32_t col = (count >= 2 && params[1] != 0) ? params[1] : 1;
				if (count == 0) { row = 1; col = 1; }
				vga_home(
					clamp_u8((int32_t)row, 1, VGA_HEIGHT),
					clamp_u8((int32_t)col, 1, VGA_WIDTH)
				);
				ansi_buffer_clear();
			}
			break;
		case 'J': // ED - Erase in Display
			{
				uint32_t n = 0;
				if (ansi_caret > 0 && ansi_buffer[0] == '[') {
					/* if param missing, default 0 */
					if (ansi_buffer[1] != '\0') {
						uint32_t parsed = 0;
						if (str_to_uint32(ansi_buffer + 1, &parsed) > 0 || ansi_buffer[1] == '0') {
							n = parsed;
						}
					}
				}
				vga_erase_display((uint8_t)n, current_attr);
				ansi_buffer_clear();
			}
			break;
		case 'm': // SGR - Select Graphic Rendition (colors)
			{
				uint32_t params[8];
				int count = 0;
				if (ansi_caret > 0 && ansi_buffer[0] == '[') {
					parse_csi_params(ansi_buffer + 1, params, 8, &count);
				}
				if (count == 0) {
					params[0] = 0;
					count = 1;
				}

				for (int i = 0; i < count; i++) {
					uint32_t p = params[i];
					if (p == 0) {
						current_attr = 0x07; /* reset */
					} else if (p >= 30 && p <= 37) {
						uint8_t fg = ansi_color_to_vga(p - 30, false);
						current_attr = (current_attr & 0xF0) | fg;
					} else if (p == 39) {
						current_attr = (current_attr & 0xF0) | 0x07; /* default fg */
					} else if (p >= 40 && p <= 47) {
						uint8_t bg = ansi_color_to_vga(p - 40, false);
						current_attr = (current_attr & 0x0F) | (uint8_t)(bg << 4);
					} else if (p == 49) {
						current_attr = (current_attr & 0x0F) | 0x00; /* default bg */
					} else if (p >= 90 && p <= 97) {
						uint8_t fg = ansi_color_to_vga(p - 90, true);
						current_attr = (current_attr & 0xF0) | fg;
					} else if (p >= 100 && p <= 107) {
						uint8_t bg = ansi_color_to_vga(p - 100, true);
						current_attr = (current_attr & 0x0F) | (uint8_t)(bg << 4);
					}
					/* ignore unsupported SGR params */
				}
				ansi_buffer_clear();
			}
			break;
		default:
			{
				if (ansi_caret < 0 || ansi_caret >= (int8_t)(sizeof(ansi_buffer) - 1)) {
					ansi_buffer_clear();
					return 1;
				}
				ansi_buffer[ansi_caret++] = c;
				ansi_buffer[ansi_caret] = '\0';
			}
			break;
	}

	return 0;
}

int putchar(char c) {
	if (ansi_caret < 0) {
		if (c == '\x1b') {
			memset(ansi_buffer, 0, sizeof(ansi_buffer));
			ansi_caret = 0;
		}
		else {
			vga_putc(c, current_attr);
		}
	}
	else {
		add_ansi_code_char(c);
	}
	return (unsigned char)c;
}

int putchar_raw(char c) {
	vga_putcr(c, current_attr);
	return (unsigned char)c;
}

int puts(const char *s) {
	int count = 0;
	while (*s) {
		putchar(*s++);
		count++;
	}
	return count;
}

enum printf_state {
	PFS_NONE,
	PFS_WIDTH,
	PFS_LENGTH,
	PFS_SPECIFIER
};

static int format_uint(uint64_t v, uint8_t base, bool uppercase, bool negative,
                       uint32_t width, bool neg_width, bool zero_pad, int (*putc_f)(char c)) {
	static const char lower_chars[16] = "0123456789abcdef";
	static const char upper_chars[16] = "0123456789ABCDEF";
	const char *chars = uppercase ? upper_chars : lower_chars;

	char buffer[65];
	uint32_t p = 0;
	int written = 0;

	if (base < 2 || base > 16) {
		return 0;
	}

	do {
		buffer[p++] = chars[v % base];
		v /= base;
	} while (v != 0 && p < sizeof(buffer));

	uint32_t digit_count = p;
	uint32_t total_len = digit_count + (negative ? 1 : 0);

	/* '-' overrides '0' */
	if (neg_width) {
		zero_pad = false;
	}

	/* Left padding with spaces */
	if (!neg_width && !zero_pad && width > total_len) {
		uint32_t diff = width - total_len;
		for (uint32_t i = 0; i < diff; i++) {
			putc_f(' ');
			written++;
		}
	}

	/* Sign */
	if (negative) {
		putc_f('-');
		written++;
	}

	/* Zero padding */
	if (!neg_width && zero_pad && width > total_len) {
		uint32_t diff = width - total_len;
		for (uint32_t i = 0; i < diff; i++) {
			putc_f('0');
			written++;
		}
	}

	/* Digits (reverse) */
	while (p > 0) {
		putc_f(buffer[--p]);
		written++;
	}

	/* Right padding with spaces */
	if (neg_width && width > total_len) {
		uint32_t diff = width - total_len;
		for (uint32_t i = 0; i < diff; i++) {
			putc_f(' ');
			written++;
		}
	}

	return written;
}

static int format_int(int64_t v, uint8_t base, bool uppercase,
                      uint32_t width, bool neg_width, bool zero_pad, int (*putc_f)(char c)) {
	bool negative = false;
	uint64_t uv;

	if (v < 0) {
		negative = true;
		// Safe conversion for INT64_MIN
		uv = (uint64_t)(-(v + 1)) + 1ULL;
	}
	else {
		uv = (uint64_t)v;
	}

	return format_uint(uv, base, uppercase, negative, width, neg_width, zero_pad, putc_f);
}

int vfprintf(int (*putc_f)(char c), const char *fmt, va_list args) {
	int written = 0;
	bool neg_width = false;
	bool zero_pad = false;
	uint32_t width = 0;
	char lengthc[2] = { 0, 0 };
	uint8_t lengthp = 0;
	enum printf_state state = PFS_NONE;

	if (putc_f == NULL || fmt == NULL) {
		return 0;
	}

	while (*fmt) {
		switch (state) {
			case PFS_NONE:
				if (*fmt == '%') {
					neg_width = false;
					zero_pad = false;
					width = 0;
					lengthc[0] = 0;
					lengthc[1] = 0;
					lengthp = 0;
					state = PFS_WIDTH;
				}
				else {
					putc_f(*fmt);
					written++;
				}
				fmt++;
				break;

			case PFS_WIDTH:
				if (*fmt == '-') {
					neg_width = true;
					fmt++;
				}
				else if (*fmt == '0' && width == 0 && !zero_pad) {
					/* leading 0 is zero-pad flag; '0' digits after width-start are width digits */
					zero_pad = true;
					fmt++;
				}
				else if ('0' <= *fmt && *fmt <= '9') {
					width *= 10;
					width += (uint32_t)(*fmt - '0');
					fmt++;
				}
				else {
					state = PFS_LENGTH;
				}
				break;

			case PFS_LENGTH:
				if (lengthp < 2 && (*fmt == 'h' || *fmt == 'l')) {
					lengthc[lengthp++] = *fmt++;
				}
				else {
					state = PFS_SPECIFIER;
				}
				break;

			case PFS_SPECIFIER:
				{
					bool is_long = (lengthc[0] == 'l' && lengthc[1] == 0);
					bool is_llong = (lengthc[0] == 'l' && lengthc[1] == 'l');

					switch (*fmt) {
						case 'd':
						case 'i':
							{
								int64_t v;
								if (is_llong) v = va_arg(args, long long);
								else if (is_long) v = va_arg(args, long);
								else v = va_arg(args, int);
								written += format_int(v, 10, false, width, neg_width, zero_pad, putc_f);
							}
							break;

						case 'u':
							{
								uint64_t v;
								if (is_llong) v = va_arg(args, unsigned long long);
								else if (is_long) v = va_arg(args, unsigned long);
								else v = va_arg(args, unsigned int);
								written += format_uint(v, 10, false, false, width, neg_width, zero_pad, putc_f);
							}
							break;

						case 'b':
							{
								uint64_t v;
								if (is_llong) v = va_arg(args, unsigned long long);
								else if (is_long) v = va_arg(args, unsigned long);
								else v = va_arg(args, unsigned int);
								written += format_uint(v, 2, false, false, width, neg_width, zero_pad, putc_f);
							}
							break;

						case 'x':
						case 'X':
							{
								uint64_t v;
								if (is_llong) v = va_arg(args, unsigned long long);
								else if (is_long) v = va_arg(args, unsigned long);
								else v = va_arg(args, unsigned int);
								written += format_uint(v, 16, (*fmt == 'X'), false, width, neg_width, zero_pad, putc_f);
							}
							break;

						case 'c':
							{
								char c = (char)va_arg(args, int);
								putc_f(c);
								written++;
							}
							break;

						case 's':
							{
								const char *s = va_arg(args, const char *);
								if (s == NULL) s = "(null)";
								while (*s) {
									putc_f(*s++);
									written++;
								}
							}
							break;

						case '%':
							putc_f('%');
							written++;
							break;

						default:
							putc_f('%');
							putc_f(*fmt);
							written += 2;
							break;
					}

					state = PFS_NONE;
					fmt++;
				}
				break;
		}
	}

	return written;
}

int printf(const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	int written = vfprintf(putchar, fmt, args);
	va_end(args);
	return written;
}

static int serial_putc_wintret(char c) {
	serial_putc(c);
	return 0;
}

int serial_printf(const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	int written = vfprintf(&serial_putc_wintret, fmt, args);
	va_end(args);
	return written;
}

int fprintf(int (*putc_f)(char c), const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	int written = vfprintf(putc_f, fmt, args);
	va_end(args);
	return written;
}

int getchar(void) {
	int key;
	do {
		key = keyboard_read_key();
	} while (key);
	return key;
}

int check_confirm(const char *prompt) {
	while (1) {
		printf("%s [y/n]: ", prompt);
		int c = getchar();
		if (c != '\n' && c != '\b' && c != '\t') putchar(c);
		putchar('\n');

		if (c == 'y' || c == 'Y') {
			return 1;
		}
		if (c == 'n' || c == 'N') {
			return 0;
		}
	}
}

