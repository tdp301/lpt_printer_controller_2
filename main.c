/*
 * File:   main.c
 *
 * Author: Thomas Peterson (tdp301)
 *
 * Printer controller, dsPIC30F4013 + FreeRTOS.
 * Port of printer_controller_18f (PIC18F45K80).
 *
 * The carriage motor of a KXP-1150 dot matrix printer drives a paper tape.
 * This board feeds text to the printer over centronics, relays the carriage
 * stepper quadrature only in one direction, and fakes the carriage end-stop.
 *
 * Execution model:
 *   _CNInterrupt   (IPL 6)  quadrature edges -> direction, counts, output relay
 *   _T2Interrupt   (IPL 6)  10 ms housekeeping: limit sw release, LED, output park
 *   _INT1Interrupt (IPL 1)  centronics ACK -> notifies the waiting task
 *   _U1TXInterrupt (IPL 2)  console UART transmit
 *   _T1Interrupt   (IPL 1)  FreeRTOS tick (port.c)
 *   _U2RXInterrupt (IPL 2)  external serial receive -> ring buffer
 *   console task            replaces the 18F main() serial loop (100 ms)
 *   extser task             prints text from UART2; owns the printer
 */

#include "global_includes.h"

volatile uint16_t lastFault __attribute__((persistent));
uint16_t bootRCON;

int main(void)
{
    /* Record and clear the reset cause. lastFault is only meaningful if the
       last reset was not a power-on. */
    bootRCON = RCON;
    if (RCONbits.POR)
    {
        lastFault = FAULT_NONE;
    }
    RCON = 0;

    init_pins();
    carriage_init();        /* T2 + change notification on RC13/RC14 */
    centronics_init();      /* data lines, strobe, INT1 (ACK)        */

    console_start();        /* creates the console task (UART1 set up there) */
    extserial_start();      /* creates the external serial / print task (UART2) */

    vTaskStartScheduler();

    /* Only reached if there was not enough heap to create the idle task. */
    fatalError(FAULT_MALLOC);
    return 0;
}

/*-----------------------------------------------------------------------*/
/* Fault handling                                                         */
/*-----------------------------------------------------------------------*/

/* Stops everything. In a debug build it parks here so the debugger can be
   paused to inspect; in a release build it resets (lastFault survives and is
   shown on console screen 4). */
void fatalError(unsigned int code)
{
    SET_CPU_IPL(7);
    lastFault = code;

#ifdef __DEBUG
    for (;;)
    {
        Nop();
    }
#else
    asm volatile ("reset");
#endif
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    fatalError(FAULT_STACK_OVERFLOW);
}

void vApplicationMallocFailedHook(void)
{
    fatalError(FAULT_MALLOC);
}

void __attribute__((__interrupt__, no_auto_psv)) _OscillatorFail(void)
{
    INTCON1bits.OSCFAIL = 0;
    fatalError(FAULT_OSC_FAIL);
}

void __attribute__((__interrupt__, no_auto_psv)) _AddressError(void)
{
    INTCON1bits.ADDRERR = 0;
    fatalError(FAULT_ADDRESS_ERR);
}

void __attribute__((__interrupt__, no_auto_psv)) _StackError(void)
{
    INTCON1bits.STKERR = 0;
    fatalError(FAULT_STACK_ERR);
}

void __attribute__((__interrupt__, no_auto_psv)) _MathError(void)
{
    INTCON1bits.MATHERR = 0;
    fatalError(FAULT_MATH_ERR);
}
