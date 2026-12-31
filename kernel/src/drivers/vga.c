#include <stdint.h>
#include <memory.h>
#include "vga.h"

#define VGA_WIDTH 80
#define VGA_HEIGHT 25

#define VGA_ADDR 0xB8000

#define TAB_WIDTH 4

static uint16_t caret = 0;

void vga_scroll(uint8_t attr) {
	volatile uint16_t *vga = (uint16_t *)VGA_ADDR;
	size_t row_bytes = VGA_WIDTH * sizeof(uint16_t);

	memmove(vga, vga + VGA_WIDTH, (VGA_HEIGHT - 1) * row_bytes);

	uint16_t blank = (uint8_t)(' ') | (attr << 8);
	for (int col = 0; col < VGA_WIDTH; col++) {
		vga[(VGA_HEIGHT - 1) * VGA_WIDTH + col] = blank;
	}
	caret -= VGA_WIDTH;
}

void vga_putc(char c, uint8_t attr) {
	while (caret >= VGA_WIDTH * VGA_HEIGHT) {
		vga_scroll(attr);
	}

	if (c == '\n') {
		caret = (caret / VGA_WIDTH + 1) * VGA_WIDTH;
	}

	else if (c == '\t') {
		caret = (caret / TAB_WIDTH + 1) * TAB_WIDTH;
	}

	else if (c == '\r') {
		caret = (caret / VGA_WIDTH) * VGA_WIDTH;
	}

	else if (c == '\b') {
		if (caret) caret--;
	}

	else if (c == '\a') {
		vga_putc('[', attr);
		vga_putc('b', attr);
		vga_putc('e', attr);
		vga_putc('l', attr);
		vga_putc('l', attr);
		vga_putc(']', attr);
	}

	else {
		volatile uint16_t *vga = (uint16_t *)VGA_ADDR;
		vga[caret] = ((uint16_t)attr << 8) | (uint8_t)c;
		caret++;
	}
}

void vga_putcr(char c, uint8_t attr) {
	while (caret >= VGA_WIDTH * VGA_HEIGHT) {
		vga_scroll(attr);
	}

	volatile uint16_t *vga = (uint16_t *)VGA_ADDR;
	vga[caret] = ((uint16_t)attr << 8) | (uint8_t)c;
	caret++;
}


void vga_home(uint8_t y, uint8_t x) {
	if (
			0 < x && x <= VGA_WIDTH &&
			0 < y && y <= VGA_HEIGHT
	) {
		caret = (x - 1) + (y - 1) * VGA_WIDTH;
	}
}

void vga_clear(uint8_t attr) {
	volatile uint16_t *vga = (uint16_t *)VGA_ADDR;

	for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
		vga[i] = (uint8_t)(' ') | ((uint16_t)attr << 8);
	}
	caret = 0;
}

void vga_erase_display(uint8_t mode, uint8_t attr) {
	volatile uint16_t *vga = (uint16_t *)VGA_ADDR;
	uint16_t blank = (uint8_t)(' ') | ((uint16_t)attr << 8);
	int start = 0;
	int end = VGA_WIDTH * VGA_HEIGHT;

	if (mode == 0) {
		/* Cursor to end of screen */
		start = caret;
	} else if (mode == 1) {
		/* Start of screen to cursor */
		end = caret + 1;
	} else if (mode == 2) {
		/* Entire screen */
		start = 0;
		end = VGA_WIDTH * VGA_HEIGHT;
	} else {
		return;
	}

	if (start < 0) start = 0;
	if (end > VGA_WIDTH * VGA_HEIGHT) end = VGA_WIDTH * VGA_HEIGHT;
	for (int i = start; i < end; i++) {
		vga[i] = blank;
	}
}

uint16_t vga_get_caret() {
	/// Returns caret position as X, Y
	/// RETURN VALUE: [B2 : b8-15] [B1 : b0-7]
	///                 Y coord      X coord
	uint8_t x = caret % VGA_WIDTH + 1;
	uint8_t y = caret / VGA_WIDTH + 1;

	return (uint16_t)x | ((uint16_t)y << 8);
}

