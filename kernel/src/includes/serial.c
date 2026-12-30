#include <io.h>

#define COM1 0x3F8

void serial_init(void) {
	outb(COM1 + 1, 0x00); // Disable interrupts
	outb(COM1 + 3, 0x80); // Enable DLAB to set baud rate divisor
	outb(COM1 + 0, 0x03); // 38400 baud (divisor = 3)
	outb(COM1 + 1, 0x00);
	outb(COM1 + 3, 0x03); // 8 bits, no parity, 1 stop bit (8N1)
	outb(COM1 + 2, 0xC7); // Enable and clear FIFOs
	outb(COM1 + 4, 0x0B); // IRQs enabled, RTS/DSR set
}

void serial_putc(char c) {
	while ((inb(COM1 + 5) & 0x20) == 0) {
		// Wait until transmit buffer is empty
	}
	if (c == '\n') {
		outb(COM1, '\r');
	}
	outb(COM1, (unsigned char)c);
}

void serial_puts(const char *s) {
	while (*s) {
		serial_putc(*s++);
	}
}

