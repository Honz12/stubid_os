#include <io.h>
#include "pic.h"

static inline void io_wait(void) {
	outb(0x80, 0);
}

void pic_remap(void) {
	// Start initialization (ICW1)
	outb(PIC1_CMD, 0x11); io_wait();
	outb(PIC2_CMD, 0x11); io_wait();

	// Vector offsets (ICW2): Master -> 0x20, Slave -> 0x28
	outb(PIC1_DATA, 0x20); io_wait();
	outb(PIC2_DATA, 0x28); io_wait();

	// Wiring (ICW3)
	outb(PIC1_DATA, 0x04); io_wait();
	outb(PIC2_DATA, 0x02); io_wait();

	// 8086 mode (ICW4)
	outb(PIC1_DATA, 0x01); io_wait();
	outb(PIC2_DATA, 0x01); io_wait();

	// Mask everything EXCEPT IRQ1 (keyboard = bit 1 -> 0xFD = 1111_1101b)
	outb(PIC1_DATA, 0xFD);
	outb(PIC2_DATA, 0xFF);
}

