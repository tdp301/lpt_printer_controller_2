/*
 * File:   global_includes.h
 */

#ifndef GLOBAL_INCLUDES_H
#define GLOBAL_INCLUDES_H

#include <xc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hardware_profile.h"

/* Scheduler includes. */
#include "FreeRTOS.h"
#include "task.h"

#include "systemData.h"

/* init.c */
void init_pins(void);

/* carriage.c */
void carriage_init(void);
void resetState(void);
uint32_t getGlobalTmr(void);
void ribbon_start(void);

/* centronics.c */
/* Longest line sent to the printer in one go. The printer's text-mode line is
   about 65-70 characters; past that it would continue printing backwards on
   the next line. */
#define PRINT_LINE_MAX  65

void centronics_init(void);
void sendPrinterString(const char *str_in);
void testPrintCycle(void);

/* console.c */
void console_start(void);

/* extserial.c */
void extserial_start(void);
TaskHandle_t extserial_task_handle(void);
void extserial_request_test_print(void);
const char *extserial_last_line(void);

/* main.c */
typedef enum
{
    FAULT_NONE = 0,
    FAULT_ASSERT,
    FAULT_STACK_OVERFLOW,
    FAULT_MALLOC,
    FAULT_OSC_FAIL,
    FAULT_ADDRESS_ERR,
    FAULT_STACK_ERR,
    FAULT_MATH_ERR,
} faultCode;

extern volatile uint16_t lastFault;     /* survives a reset */
extern uint16_t bootRCON;               /* reset cause captured at boot */

#define MAX_S16 32767

#endif /* GLOBAL_INCLUDES_H */
