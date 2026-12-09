/*
 * File:   uart.c
 *
 * Interrupt driven transmit, polled receive (the 4 deep hardware FIFO is
 * plenty for keys typed at a terminal, and it is drained every 100 ms).
 */

#include "global_includes.h"
#include "uart.h"

#define TX_BUF_SIZE     64u             /* power of 2; small to save RAM, the
                                           writer just waits a tick when full */
#define TX_BUF_MASK     (TX_BUF_SIZE - 1u)

static volatile uint8_t txBuf[TX_BUF_SIZE];
static volatile uint8_t txHead = 0;     /* written by task */
static volatile uint8_t txTail = 0;     /* written by ISR  */

void uart_init(uint32_t baud)
{
    U1MODE = 0;                         /* ALTIO = 0: main pins RF2/RF3, 8N1 */
    U1STA = 0;                          /* UTXISEL = 0: int when FIFO has room */

    /* BRG = Fcy / (16 * baud) - 1, rounded. 115200 @ 20 MIPS -> 10 (-1.4 %) */
    U1BRG = (uint16_t)(((FCY + 8UL * baud) / (16UL * baud)) - 1UL);

    _U1TXIP = UART_IPL;
    _U1TXIF = 0;
    _U1TXIE = 0;
    _U1RXIE = 0;

    U1MODEbits.UARTEN = 1;
    U1STAbits.UTXEN = 1;                /* must follow UARTEN */
}

void uart_putc(char c)
{
    uint8_t next = (uint8_t)((txHead + 1u) & TX_BUF_MASK);

    while (next == txTail)
    {
        /* Ring full. At 115200 one tick drains ~11 chars. */
        if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
        {
            vTaskDelay(1);
        }
    }

    txBuf[txHead] = (uint8_t)c;
    txHead = next;

    _U1TXIE = 1;
    _U1TXIF = 1;                        /* kick the ISR to load the FIFO */
}

void uart_puts(const char *s)
{
    while (*s != '\0')
    {
        uart_putc(*s++);
    }
}

int uart_getc(void)
{
    if (U1STAbits.URXDA)
    {
        return (int)(U1RXREG & 0xFF);
    }

    if (U1STAbits.OERR)
    {
        U1STAbits.OERR = 0;             /* FIFO is empty by now; restart rx */
    }
    return -1;
}

void __attribute__((__interrupt__, no_auto_psv)) _U1TXInterrupt(void)
{
    _U1TXIF = 0;

    while (!U1STAbits.UTXBF && (txTail != txHead))
    {
        U1TXREG = txBuf[txTail];
        txTail = (uint8_t)((txTail + 1u) & TX_BUF_MASK);
    }

    if (txTail == txHead)
    {
        _U1TXIE = 0;
    }
}
