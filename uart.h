/*
 * File:   uart.h
 *
 * Debug console on UART1, main pins: U1TX = RF3 (pin 25), U1RX = RF2 (pin 26).
 */

#ifndef UART_H
#define UART_H

#include <stdint.h>

void uart_init(uint32_t baud);

/* Queue bytes for transmit. Blocks (vTaskDelay) while the tx ring is full.
   Single writer: only call from one task (add a mutex if that changes). */
void uart_putc(char c);
void uart_puts(const char *s);

/* Non-blocking. Returns the next received byte or -1 if none. Also clears a
   receive overrun if one occurred. */
int uart_getc(void);

#endif /* UART_H */
