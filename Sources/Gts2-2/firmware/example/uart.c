#include "uart.h"
#include "board.h"

void uart_init(uint32_t clock_hz)
{
    BOARD_DEBUG_UART_EN();
    USART_CR1(BOARD_DEBUG_UART) = 0;
    USART_BRR(BOARD_DEBUG_UART) = clock_hz / BOARD_DEBUG_BAUD;
    USART_CR1(BOARD_DEBUG_UART) = USART_CR1_TE | USART_CR1_UE;
}

void uart_putc(char c)
{
    /* Bounded wait so a missing/unclocked UART can never hang the system. */
    for (uint32_t t = 0; t < 100000u; t++) {
        if (USART_ISR(BOARD_DEBUG_UART) & USART_ISR_TXE) {
            break;
        }
    }
    USART_TDR(BOARD_DEBUG_UART) = (uint8_t)c;
}

void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

void uart_puthex(uint32_t value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    uart_puts("0x");
    for (int i = digits - 1; i >= 0; i--) {
        uart_putc(hex[(value >> (4 * i)) & 0xF]);
    }
}

void uart_putdec(uint32_t value)
{
    char buf[11];
    int i = 0;
    do {
        buf[i++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && i < 10);
    while (i--) {
        uart_putc(buf[i]);
    }
}
