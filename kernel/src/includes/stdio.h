#pragma once
#include <stdarg.h>

int putchar(char c);
int putchar_raw(char c);
int puts(const char *s);
int vfprintf(int (*putc_f)(char c), const char *fmt, va_list args);
int printf(const char *fmt, ...);
int serial_printf(const char *fmt, ...);
int fprintf(int (*putc_f)(char c), const char *fmt, ...);

int getchar(void);

