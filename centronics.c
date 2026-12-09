/*
 * File:   centronics.c
 *
 * Centronics (LPT) output to the printer.
 *
 * A character cycle will:
 *   1) Wait for BUSY from printer to be low
 *   2) Set the 8 data bits LAT
 *   3) Set the data lines and STROBE to output (avoids in-between states)
 *   4) Pulse STROBE output to printer low briefly
 *   5) Wait for ACK from printer (INT1, RD8)
 *   6) Set data lines and STROBE back to inputs
 *   7) Delay before the next byte
 *
 * Timings match what the 18F actually produced: its delay1us() was 20 NOPs
 * at 5 MIPS = 4 us.
 *
 * Unlike the 18F (which spun forever), the waits are blocking RTOS waits
 * with timeouts, so a printer that is off or unplugged can't hang the console.
 *
 * Must be called from a task (uses task notifications / vTaskDelay), and only
 * from the extserial task, which owns the printer.
 */

#include "global_includes.h"
#include <libpic30.h>       /* __delay_us(), uses FCY */

#define CENT_SETUP_US           4       /* data valid before strobe   */
#define CENT_STROBE_US          8       /* strobe low width           */
#define CENT_HOLD_US            16      /* after ACK, before next byte */

#define CENT_BUSY_TIMEOUT_MS    5000
#define CENT_ACK_TIMEOUT_MS     100

/* When a line turns the ribbon relay on, wait this long before sending so the
   relay/motor switching noise is over before the first strobe. */
#define RIBBON_SETTLE_MS        150

/* Send ESC U 1 (unidirectional printing, Epson and IBM modes) before every
   line. Off: on this rig it stopped printing altogether. */
#define PRINT_UNIDIRECTIONAL    0

/* Task waiting for ACK, NULL when nobody is waiting. */
static TaskHandle_t volatile ackWaitTask = NULL;

void centronics_init(void)
{
    SET_CENT_INPUT;
    SET_CENT_HIGH;

    /* INT1 (RD8) = ACK. Rising edge, same as the 18F INT1 default. */
    _INT1EP = 0;                    /* 0 = positive edge */
    _INT1IP = configKERNEL_INTERRUPT_PRIORITY;
    _INT1IF = 0;
    _INT1IE = 1;
}

static inline void setCentByte(char c)
{
    uint16_t b = (uint8_t)c;

    /* D0..D5 -> RB0..RB5, D6 -> RB11, D7 -> RB12 */
    LATB = (LATB & ~CENT_DATA_MASK_B) | (b & 0x3F) | ((b & 0xC0) << 5);
}

/* Returns pdFALSE if BUSY never went low (byte not sent). */
static BaseType_t sendPrinterByte(char c)
{
    TickType_t start = xTaskGetTickCount();
    BaseType_t gotAck;

    while (BUSY_IN == 1)
    {
        if ((TickType_t)(xTaskGetTickCount() - start) >= pdMS_TO_TICKS(CENT_BUSY_TIMEOUT_MS))
        {
            systemData.busyTimeouts++;
            return pdFALSE;
        }
        vTaskDelay(1);
    }

    setCentByte(c);

    /* Arm the ACK wait before the strobe so an early ACK isn't missed. */
    (void)ulTaskNotifyTake(pdTRUE, 0);
    ackWaitTask = xTaskGetCurrentTaskHandle();

    /* Setup + strobe must not be stretched by a task switch (the console
       task has the same priority and is time sliced with this one). Masking
       IPL 1 for ~12 us holds off the tick and INT1; an ACK that lands in here
       stays pending and is taken right after. */
    taskENTER_CRITICAL();

    //Assert
    SET_CENT_OUTPUT;
    __delay_us(CENT_SETUP_US);

    //pulse strobe
    STROBE_LAT = 0;
    __delay_us(CENT_STROBE_US);
    STROBE_LAT = 1;

    taskEXIT_CRITICAL();

    gotAck = (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CENT_ACK_TIMEOUT_MS)) != 0);
    ackWaitTask = NULL;
    if (!gotAck)
    {
        systemData.ackTimeouts++;
    }

    SET_CENT_INPUT;
    __delay_us(CENT_HOLD_US);

    return pdTRUE;
}

void sendPrinterString(const char *str_in)
{
    int ipl;
    int safety = PRINT_LINE_MAX;
    int i = 0;
    uint8_t ribbonWasOn = systemData.ribbonOn;

    ribbon_start();
    if (!ribbonWasOn)
    {
        vTaskDelay(pdMS_TO_TICKS(RIBBON_SETTLE_MS));
    }

    /* These are shared with the carriage ISRs. */
    SET_AND_SAVE_CPU_IPL(ipl, 7);
    systemData.prnState = PRN_STATE_PRINTING;
    systemData.left_counts_p = 0;
    systemData.right_counts_p = 0;
    RESTORE_CPU_IPL(ipl);

#if PRINT_UNIDIRECTIONAL
    if (!sendPrinterByte(0x1B) || !sendPrinterByte('U') || !sendPrinterByte(1))
    {
        return;
    }
#endif

    while ((safety > 0) && (str_in[i] != '\0'))
    {
        if (!sendPrinterByte(str_in[i]))
        {
            return;                 /* printer stuck busy, give up */
        }

        safety--;
        i++;
    }

    if (sendPrinterByte('\r'))
    {
        sendPrinterByte('\n');
    }
}

void testPrintCycle(void)
{
    sendPrinterString("Here are some words");

    systemData.printCycles++;
}

/*-----------------------------------------------------------------------*/

/* ack pin */
void __attribute__((__interrupt__, auto_psv)) _INT1Interrupt(void)
{
    BaseType_t woken = pdFALSE;
    TaskHandle_t waiter;

    _INT1IF = 0;
    systemData.int1_ints++;

    waiter = ackWaitTask;
    if (waiter != NULL)
    {
        vTaskNotifyGiveFromISR(waiter, &woken);
    }

    if (woken != pdFALSE)
    {
        taskYIELD();
    }
}
