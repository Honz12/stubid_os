#include "idt.h"

static idt_entry_t idt[256];
static idt_ptr_t idt_ptr;

extern void isr_keyboard_stub(void);

static void idt_set_gate(uint8_t vec, uint64_t handler, uint8_t flags) {
	idt[vec].offset_low = handler & 0xFFFF;
	idt[vec].selector = 0x08;
	idt[vec].ist = 0;
	idt[vec].type_attr = flags;
	idt[vec].offset_mid = (handler >> 16) & 0xFFFF;
	idt[vec].offset_high = (handler >> 32) & 0xFFFFFFFF;
	idt[vec].zero = 0;
}

void idt_init(void) {
	idt_set_gate(0x21, (uint64_t)isr_keyboard_stub, 0x8E);

	idt_ptr.limit = sizeof(idt) - 1;
	idt_ptr.base = (uint64_t)&idt;

	__asm__ volatile ("lidt %0" : : "m"(idt_ptr));
}

