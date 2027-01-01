#pragma once
#include <stdint.h>

typedef struct {
	uint16_t offset_low; // addr bits 0..15
	uint16_t selector; // 0x08 from boot.s gdt64
	uint8_t ist; // 0 (unused)
	uint8_t type_attr; // 0x8E = present | ring 0 | interrupt gate
	uint16_t offset_mid; // addr bits 16..31
	uint32_t offset_high; // addr bits 32..63
	uint32_t zero; // reserved
} __attribute__((packed)) idt_entry_t;

typedef struct {
	uint16_t limit;
	uint64_t base;
} __attribute__((packed)) idt_ptr_t;

void idt_init(void);

