/*
 * File:   console.c
 *
 * Debug console task. Replaces the 18F main() loop that called
 * send_serial() / read_serial() every 100 ms.
 *
 * Keys:
 *   '0'..'9'  select screen
 *   'r'       reset the state of everything so the stock board can be
 *             power cycled
 *   'p'       run a test print cycle (done by the extserial task)
 */

#include "global_includes.h"
#include "uart.h"

#define CONSOLE_BAUD            115200UL
#define CONSOLE_PERIOD_MS       100
#define CONSOLE_STACK_WORDS     240     /* check "stack free" on screen 4 */
#define CONSOLE_PRIORITY        ( tskIDLE_PRIORITY + 1 )

static int serialScreen = 0;
static TaskHandle_t consoleTaskHandle = NULL;

/* Format one row and send it. Every row is well under sizeof(rowBuf).
   (sprintf rather than snprintf: snprintf isn't declared by every XC16 libc.) */
#define ROW(...)    do { sprintf(rowBuf, __VA_ARGS__); uart_puts(rowBuf); } while (0)

static void send_serial(void)
{
    static int clearCtr = 0;
    char rowBuf[64];
    int i;

    uart_puts("\x1B[H");

    //every 4th time, clear screen
    if (++clearCtr >= 4)
    {
        clearCtr = 0;
        uart_puts("\x1B[J");
    }

    uart_puts("Printer test brd " __DATE__ " " __TIME__);
    ROW(", up %lu \r\n", (unsigned long)getGlobalTmr());

    switch (serialScreen)
    {
        case 0:
            uart_puts("0- This screen\r\n1- Genl status\r\n2- buffer\r\n3- print stat\r\n4- rtos\r\n");
            break;

        case 1:
            uart_puts("General status:\r\n");
            ROW("INT1 ints %u, state %u \r\n", systemData.int1_ints, (unsigned)systemData.prnState);
            ROW("quad ints %u, last %u \r\n", systemData.quad_ints, systemData.lastQuad);
            ROW("limit sw %u \r\n", systemData.limitSwToggles);
            ROW("l/r/e %u %u %u \r\n", systemData.leftCounts, systemData.rightCounts, systemData.errCounts);
            ROW("pr l/r %u %u \r\n", systemData.left_counts_p, systemData.right_counts_p);
			ROW("ribbon lat %u \r\n", RIBBON_LAT);

            uart_puts("Current dir: ");
            if (systemData.curDirection == DIRECTION_LEFT_TO_STOP)
            {
                uart_puts("Left to stop \r\n");
            }
            else if (systemData.curDirection == DIRECTION_RIGHT_FROM_STOP)
            {
                uart_puts("right from stop \r\n");
            }
            else
            {
                uart_puts("err \r\n");
            }

            ROW("toggles b/a %u %u \r\n", systemData.b_toggles, systemData.a_toggles);
            break;

        case 2:
            uart_puts("Buffer:\r\n");
            for (i = 0; i < 32; i++)
            {
                ROW("%u,", systemData.rollingInputBuffer[i]);
            }
            uart_puts(" \r\n");
            break;

        case 3:
            uart_puts("Print status:\r\n");
            ROW("INT1 ints %u, state %u \r\n", systemData.int1_ints, (unsigned)systemData.prnState);
            ROW("print counts %u, busy in %u \r\n", systemData.printCycles, (unsigned)BUSY_IN);
            ROW("ack t/o %u, busy t/o %u \r\n", systemData.ackTimeouts, systemData.busyTimeouts);
            ROW("ribbon %s, runs %u, no-motion %u \r\n",
                systemData.ribbonOn ? "on " : "off",
                systemData.ribbonRuns, systemData.ribbonGiveUps);
            ROW("ext rx %u, dropped %u, stale %u \r\n", systemData.extRxBytes,
                systemData.extRxOverflows, systemData.extRxStale);
            ROW("ext msgs %u, lines printed %u \r\n", systemData.extMessages, systemData.extLines);
            ROW("last [%.46s] \r\n", extserial_last_line());
            break;

        case 4:
            uart_puts("RTOS status:\r\n");
            ROW("stack free (words) con %u ext %u idle %u \r\n",
                (unsigned)uxTaskGetStackHighWaterMark(NULL),
                (unsigned)uxTaskGetStackHighWaterMark(extserial_task_handle()),
                (unsigned)uxTaskGetStackHighWaterMark(xTaskGetIdleTaskHandle()));
            ROW("heap free %u, min %u \r\n",
                (unsigned)xPortGetFreeHeapSize(),
                (unsigned)xPortGetMinimumEverFreeHeapSize());
            ROW("boot RCON 0x%04X, last fault %u \r\n", bootRCON, lastFault);
            break;

        default:
            break;
    }
}

static void process_read(char byte)
{
    if ((byte >= '0') && (byte <= '9'))
    {
        serialScreen = byte - '0';
        return;
    }

    switch (byte)
    {
        case 'r':
            resetState();
            break;
        case 'p':
            extserial_request_test_print();     /* the extserial task owns the printer */
            break;
        default:
            break;
    }
}

static void read_serial(void)
{
    int c;

    while ((c = uart_getc()) >= 0)
    {
        process_read((char)c);
    }
}

static void consoleTask(void *pvParameters)
{
    TickType_t lastWake;

    (void)pvParameters;

    uart_init(CONSOLE_BAUD);
    lastWake = xTaskGetTickCount();

    for (;;)
    {
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(CONSOLE_PERIOD_MS));

        send_serial();
        read_serial();
    }
}

void console_start(void)
{
    BaseType_t ok = xTaskCreate(consoleTask, "console", CONSOLE_STACK_WORDS,
                                NULL, CONSOLE_PRIORITY, &consoleTaskHandle);
    configASSERT(ok == pdPASS);
}
