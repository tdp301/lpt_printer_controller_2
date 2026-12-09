/*
 * File:   extserial.c
 *
 * External serial input on UART2: U2RX = RF4 (pin 28), U2TX = RF5 (pin 27).
 * Text received here gets printed.
 *
 *  - A message ends at "\r\n". '\r' is dropped on receive, so a bare "\n"
 *    also ends a message. Empty messages are ignored.
 *  - A message longer than PRINT_LINE_MAX characters is broken at the last
 *    space that fits (hard-broken mid-word if there is no space), and the
 *    pieces are printed as separate lines, LAST PIECE FIRST. The printer
 *    prints each line right to left, so on the tape whatever is printed
 *    first reads last; printing the pieces in reverse makes the whole
 *    message read in order.
 *  - Each line waits until the previous one has finished printing (carriage
 *    stopped) and at least PRINT_LINE_GAP_MS since it was sent, whether
 *    they're pieces of one message or separate messages. Sending
 *    lines back to back makes the printer try to print the next line
 *    backwards (bidirectional printing), which this rig can't do; the pause
 *    lets it return to the start.
 *  - This task owns the printer. The console's 'p' test print is run from
 *    here too, so two tasks never drive the centronics port at once.
 *
 * Text with no "\r\n" yet is thrown away if nothing more arrives for
 * RX_STALE_MS (stray noise bytes, or a sender that gave up mid-message), so
 * it doesn't end up glued to the front of the next real message.
 *
 * Receive is interrupt driven into a ring buffer. Because of the reversed
 * order, nothing prints until the whole message is in, so a message can be
 * at most RX_BUF_SIZE-1 (127) characters, about two printed lines. If the
 * buffer fills before "\r\n", what's buffered is printed as if it were a
 * whole message and the rest follows as another one (each part in the right
 * order inside itself, but the parts themselves come out swapped).
 * The message stays in the buffer until all its pieces are printed, so bytes
 * sent during printing can overflow it; they're dropped and counted
 * (console screen 3). Pace messages to the printer.
 */

#include "global_includes.h"

#define EXT_BAUD            115200UL
#define EXT_STACK_WORDS     140         /* check "stack free" on screen 4 */
#define EXT_PRIORITY        ( tskIDLE_PRIORITY + 1 )
#define EXT_POLL_MS         20          /* how often to look for a full line */
#define PRINT_LINE_GAP_MS   1000        /* min time between lines to the printer */
#define PRINT_DONE_TIMEOUT_MS 20000u    /* max wait for the carriage to stop */
#define RX_STALE_MS         1000u       /* unfinished text idle this long is dropped */

#define RX_BUF_SIZE         128u        /* power of 2, holds RX_BUF_SIZE-1 bytes */
#define RX_BUF_MASK         ( RX_BUF_SIZE - 1u )

#if (PRINT_LINE_MAX + 1) >= (RX_BUF_SIZE - 1)
#error "RX buffer must hold more than PRINT_LINE_MAX + 1 bytes or a full buffer could never be printed"
#endif

static volatile uint8_t rxBuf[RX_BUF_SIZE];
static volatile uint8_t rxHead = 0;     /* written by ISR  */
static volatile uint8_t rxTail = 0;     /* written by task */

static char lineBuf[PRINT_LINE_MAX + 1];

static TaskHandle_t extTaskHandle = NULL;
static volatile uint8_t testPrintRequested = 0;

static TickType_t lastLineEnd;
static uint8_t havePrinted = 0;

/*-----------------------------------------------------------------------*/

static void ext_uart_init(void)
{
    U2MODE = 0;                         /* 8N1 */
    U2STA = 0;                          /* URXISEL = 0: int on every byte */

    U2BRG = (uint16_t)(((FCY + 8UL * EXT_BAUD) / (16UL * EXT_BAUD)) - 1UL);

    _U2RXIP = UART_IPL;
    _U2RXIF = 0;
    _U2TXIE = 0;

    U2MODEbits.UARTEN = 1;
    U2STAbits.UTXEN = 1;                /* not used yet; holds TX idle high */

    while (U2STAbits.URXDA)
    {
        (void)U2RXREG;
    }
    _U2RXIF = 0;
    _U2RXIE = 1;
}

/* Byte i of the buffered text, counting from the oldest. */
static inline uint8_t rxAt(uint8_t i)
{
    return rxBuf[(uint8_t)(rxTail + i) & RX_BUF_MASK];
}

static inline uint8_t rxAvail(void)
{
    return (uint8_t)((rxHead - rxTail) & RX_BUF_MASK);
}

/*
 * Find a message in the buffer.
 * Returns how many bytes it takes up, including its '\n' (0 = no complete
 * message yet). *end is its text length (offset of the '\n'), *ended is 0 if
 * there is no '\n' and the buffer is simply full.
 */
static uint8_t findMessage(uint8_t *end, uint8_t *ended)
{
    uint8_t i;
    uint8_t avail = rxAvail();

    for (i = 0; i < avail; i++)
    {
        if (rxAt(i) == '\n')
        {
            *end = i;
            *ended = 1;
            return (uint8_t)(i + 1);
        }
    }

    if (avail >= (RX_BUF_SIZE - 1u))
    {
        *end = avail;                   /* full with no "\r\n": print it anyway */
        *ended = 0;
        return avail;
    }

    return 0;
}

/* Set when the previous chunk was cut because the buffer filled, so the next
   chunk continues the same message (its leading spaces are dropped). */
static uint8_t continuation = 0;

/*
 * Piece of the message text [pos, end) that starts at pos.
 * Leading spaces are skipped if skipLead. The piece is everything left if it
 * fits in PRINT_LINE_MAX, otherwise up to the last space that fits (the space
 * is dropped), otherwise PRINT_LINE_MAX characters. Trailing spaces trimmed.
 * Sets *start and *len, and returns where the next piece starts.
 */
static uint8_t nextPiece(uint8_t pos, uint8_t end, uint8_t skipLead,
                         uint8_t *start, uint8_t *len)
{
    uint8_t i, n;

    if (skipLead)
    {
        while ((pos < end) && (rxAt(pos) == ' '))
        {
            pos++;
        }
    }
    *start = pos;

    if ((uint8_t)(end - pos) <= PRINT_LINE_MAX)
    {
        n = (uint8_t)(end - pos);
        pos = end;
    }
    else
    {
        for (i = PRINT_LINE_MAX; i > 0; i--)
        {
            if (rxAt((uint8_t)(pos + i)) == ' ')
            {
                break;
            }
        }

        if (i > 0)
        {
            n = i;
            pos = (uint8_t)(pos + i + 1u);
        }
        else
        {
            n = PRINT_LINE_MAX;
            pos = (uint8_t)(pos + PRINT_LINE_MAX);
        }
    }

    while ((n > 0) && (rxAt((uint8_t)(*start + n - 1u)) == ' '))
    {
        n--;
    }
    *len = n;
    return pos;
}

/*
 * Walk the pieces of the message text [0, end). If want < the number of
 * pieces, copies piece number 'want' into lineBuf and returns its length.
 * Always sets *count to the number of pieces (at least 1; an empty message
 * is one empty piece).
 */
static uint8_t loadPiece(uint8_t end, uint8_t want, uint8_t *count)
{
    uint8_t pos = 0, k = 0, start, len, got = 0, i;

    do
    {
        pos = nextPiece(pos, end, (k == 0) ? continuation : 1u, &start, &len);
        if (k == want)
        {
            for (i = 0; i < len; i++)
            {
                lineBuf[i] = (char)rxAt((uint8_t)(start + i));
            }
            lineBuf[len] = '\0';
            got = len;
        }
        k++;
    } while (pos < end);

    *count = k;
    return got;
}

/* Hold off until the previous line has physically finished printing, then
   PRINT_LINE_GAP_MS more.
   The printer buffers a line and prints it after the bytes are sent, so the
   bytes going out says nothing about when the carriage is done. The ribbon
   logic in carriage.c already tracks that: ribbonOn drops 1 s after the
   carriage quadrature stops (or 3 s after start if it never moved).
   (16-bit ticks wrap every ~65 s; after a long idle that can cause one
   unnecessary pause of up to PRINT_LINE_GAP_MS, which is harmless.) */
static void waitLineGap(void)
{
    if (havePrinted)
    {
        TickType_t gap = pdMS_TO_TICKS(PRINT_LINE_GAP_MS);
        TickType_t since;
        uint16_t waited = 0;

        while (systemData.ribbonOn && (waited < PRINT_DONE_TIMEOUT_MS))
        {
            vTaskDelay(pdMS_TO_TICKS(EXT_POLL_MS));
            waited += EXT_POLL_MS;
        }

        since = (TickType_t)(xTaskGetTickCount() - lastLineEnd);
        if (since < gap)
        {
            vTaskDelay((TickType_t)(gap - since));
        }
    }
}

static void markLineEnd(void)
{
    lastLineEnd = xTaskGetTickCount();
    havePrinted = 1;
}

/*
 * Called each idle poll (no complete line buffered). Drops the buffered text
 * once no byte has arrived for RX_STALE_MS. The ISR can't read the RTOS tick
 * (IPL 2), so activity is spotted by extRxBytes changing between polls.
 */
static void dropStaleRx(void)
{
    static uint16_t lastCount = 0;
    static uint16_t idleMs = 0;
    uint16_t count = systemData.extRxBytes;

    if ((count != lastCount) || (rxAvail() == 0))
    {
        lastCount = count;
        idleMs = 0;
        return;
    }

    idleMs += EXT_POLL_MS;
    if (idleMs >= RX_STALE_MS)
    {
        rxTail = rxHead;                /* only the task writes rxTail */
        continuation = 0;
        idleMs = 0;
        systemData.extRxStale++;
    }
}

static void extTask(void *pvParameters)
{
    (void)pvParameters;

    ext_uart_init();

    for (;;)
    {
        uint8_t consume, end, ended, count, k, len;

        if (testPrintRequested)
        {
            testPrintRequested = 0;
            waitLineGap();
            testPrintCycle();
            markLineEnd();
            continue;
        }

        consume = findMessage(&end, &ended);
        if (consume == 0)
        {
            dropStaleRx();
            vTaskDelay(pdMS_TO_TICKS(EXT_POLL_MS));
            continue;
        }

        /* Last piece first; see the top of the file. The message stays in
           the buffer until every piece is out. */
        (void)loadPiece(end, 0xFF, &count);
        for (k = count; k-- > 0; )
        {
            len = loadPiece(end, k, &count);
            if (len > 0)
            {
                waitLineGap();
                sendPrinterString(lineBuf);
                markLineEnd();
                systemData.extLines++;
            }
        }

        rxTail = (uint8_t)((rxTail + consume) & RX_BUF_MASK);
        continuation = !ended;
        if (ended)
        {
            systemData.extMessages++;
        }
    }
}

void extserial_start(void)
{
    BaseType_t ok = xTaskCreate(extTask, "extser", EXT_STACK_WORDS,
                                NULL, EXT_PRIORITY, &extTaskHandle);
    configASSERT(ok == pdPASS);
}

TaskHandle_t extserial_task_handle(void)
{
    return extTaskHandle;
}

/* Last line taken for printing (console diagnostics). Always terminated:
   lineBuf[PRINT_LINE_MAX] is only ever written with '\0'. */
const char *extserial_last_line(void)
{
    return lineBuf;
}

void extserial_request_test_print(void)
{
    testPrintRequested = 1;
}

/*-----------------------------------------------------------------------*/

void __attribute__((__interrupt__, no_auto_psv)) _U2RXInterrupt(void)
{
    _U2RXIF = 0;                        /* clear first: a byte landing now re-triggers */

    while (U2STAbits.URXDA)
    {
        uint8_t c = (uint8_t)U2RXREG;
        uint8_t next;

        systemData.extRxBytes++;

        if (c == '\r')
        {
            continue;
        }

        next = (uint8_t)((rxHead + 1u) & RX_BUF_MASK);
        if (next == rxTail)
        {
            systemData.extRxOverflows++;    /* buffer full: drop */
        }
        else
        {
            rxBuf[rxHead] = c;
            rxHead = next;
        }
    }

    if (U2STAbits.OERR)
    {
        U2STAbits.OERR = 0;                 /* hardware FIFO overran */
        systemData.extRxOverflows++;
    }
}
