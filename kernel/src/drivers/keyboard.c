#include <stdio.h>
#include <io.h>
#include <serial.h>
#include <stdbool.h>
#include "../core/pic.h"

#define KBD_DATA_PORT 0x60
#define KBD_STATUS_PORT 0x64
#define PIC_EOI 0x20

#define FORMAT_BOOL(b) (b ? "true" : "false")

// Minimal US QWERTY Scancode Set 1 table (make codes only)
static const char scancode_set1[128] = {
	0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
	'\t','q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
	0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
	0, '\\','z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,
	'*', 0,   ' '
};

static const char scancode_set1_shift[128] = {
	0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
	'\t','Q','W','E','R','T','Y','U','I','O','P','{','}', '\n',
	0, 'A','S','D','F','G','H','J','K','L',':','"', '~',
	0, '|','Z','X','C','V','B','N','M','<','>','?',  0,
	'*', 0,  ' '
};

static bool left_shift = false;
static bool right_shift = false;

int serial_putc_with_int_return(char c) {
	serial_putc(c);
	return 0;
}

void keyboard_irq_handler(void) {
	uint8_t status = inb(KBD_STATUS_PORT);
	
	if (status & 0x01) {
		uint8_t scancode = inb(KBD_DATA_PORT);
		bool released = (scancode & 0x80) != 0;
		uint8_t code = scancode & 0x7f;

		fprintf(&serial_putc_with_int_return, "KEYBOARD: %08b\n", scancode);

		if (code == 0x2a) { left_shift = !released; }
		else if (code == 0x36) { right_shift = !released; }
		else if (!released && code < 128) {
			bool shift = left_shift || right_shift;
			char c = (shift ? scancode_set1_shift : scancode_set1)[code];
			if (c != 0) {
				if (c == '\b') {
					puts("\b ");
				}
				putchar(c);
				fprintf(
						&serial_putc_with_int_return,
						"KEYBOARD: code { %02x } shift { %s = %s || %s } character { '%c' (0x%02x) }\n",
						code, FORMAT_BOOL(shift), FORMAT_BOOL(left_shift), FORMAT_BOOL(right_shift),
						c, c
				);
			}
		}
	}
	
	// Send End of Interrupt (EOI) to master PIC
	outb(PIC1_CMD, PIC_EOI);
}
