#ifndef GTS2_UART_H
#define GTS2_UART_H

#include <stdint.h>

void uart_init(uint32_t clock_hz);
void uart_putc(char c);
void uart_puts(const char *s);
void uart_puthex(uint32_t value, int digits);
void uart_putdec(uint32_t value);

#endif
