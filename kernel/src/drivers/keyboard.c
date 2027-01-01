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
static const int scancode_set1[128] = {
	0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
	'\t','q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
	0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
	0, '\\','z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,
	'*', 0,   ' '
};

static const int scancode_set1_shift[128] = {
	0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
	'\t','Q','W','E','R','T','Y','U','I','O','P','{','}', '\n',
	0, 'A','S','D','F','G','H','J','K','L',':','"', '~',
	0, '|','Z','X','C','V','B','N','M','<','>','?',  0,
	'*', 0,  ' '
};

#define IB_LEN 64

static int input_buffer[IB_LEN];
static uint8_t inputb_write = 0;
static uint8_t inputb_read = 0;
static uint32_t buffered_keys = 0;

static bool left_shift = false;
static bool right_shift = false;

bool keyboard_driver_echo = false;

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

		if (code == 0x2a) { left_shift = !released; }
		else if (code == 0x36) { right_shift = !released; }
		else if (!released && code < 128) {
			bool shift = left_shift || right_shift;
			int c = (shift ? scancode_set1_shift : scancode_set1)[code];
			if (c != 0) {
				if (keyboard_driver_echo) {
					if (c == '\b') {
						puts("\b ");
					}
					putchar(c);
				}
				input_buffer[inputb_write++] = c;
				inputb_write %= IB_LEN;
				buffered_keys++;
			}
		}
	}
	
	// Send End of Interrupt (EOI) to master PIC
	outb(PIC1_CMD, PIC_EOI);
}

int keyboard_read_key(void) {
	if (buffered_keys) {
		int c = input_buffer[inputb_read++];
		inputb_write %= IB_LEN;
		buffered_keys--;
		return c;
	}
	return 0;
}

