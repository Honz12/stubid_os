#pragma once
#include <stdint.h>

void vga_putc(char c, uint8_t attr);
void vga_putcr(char c, uint8_t attr);
void vga_home(uint8_t y, uint8_t x);
void vga_clear(uint8_t attr);
void vga_erase_display(uint8_t mode, uint8_t attr);
uint16_t vga_get_caret(void);

