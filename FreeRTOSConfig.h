/*
 * FreeRTOS V10.3.1 configuration for the dsPIC30F4013 printer controller.
 *
 * RAM is tight (2 KB total). Current budget:
 *   heap (configTOTAL_HEAP_SIZE)      1240 B
 *     console task  240 words + TCB    534 B
 *     extser task   140 words + TCB    334 B
 *     idle task     128 words + TCB    310 B
 *     heap_4 end marker                  4 B   -> ~58 B spare
 *     (TCB = 46 B, each allocation +4 B)
 *   UART1 tx ring                       64 B
 *   UART2 rx ring + print line buf     194 B
 *   systemData + kernel globals      ~ 220 B
 *   C stack (used until the scheduler starts) gets the rest.
 * Console screen '4' shows the live stack high-water marks and free heap.
 *
 * See http://www.freertos.org/a00110.html
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <xc.h>

#define configUSE_PREEMPTION                1
#define configUSE_IDLE_HOOK                 0
#define configUSE_TICK_HOOK                 0
#define configTICK_RATE_HZ                  ( ( TickType_t ) 1000 )
#define configCPU_CLOCK_HZ                  ( ( unsigned long ) 20000000 )  /* Fcy */
#define configMAX_PRIORITIES                ( 4 )
#define configMINIMAL_STACK_SIZE            ( 128 )     /* words */
#define configTOTAL_HEAP_SIZE               ( ( size_t ) 1240 )
#define configMAX_TASK_NAME_LEN             ( 8 )
#define configUSE_TRACE_FACILITY            0
#define configUSE_16_BIT_TICKS              1
#define configIDLE_SHOULD_YIELD             1
#define configUSE_MUTEXES                   1
#define configUSE_TIMERS                    0
#define configUSE_CO_ROUTINES               0
#define configMAX_CO_ROUTINE_PRIORITIES     ( 2 )
#define configCHECK_FOR_STACK_OVERFLOW      2
#define configUSE_MALLOC_FAILED_HOOK        1
#define configSUPPORT_DYNAMIC_ALLOCATION    1
#define configSUPPORT_STATIC_ALLOCATION     0

/* Set the following definitions to 1 to include the API function, or zero
to exclude the API function. */
#define INCLUDE_vTaskPrioritySet            0
#define INCLUDE_uxTaskPriorityGet           0
#define INCLUDE_vTaskDelete                 0
#define INCLUDE_vTaskCleanUpResources       0
#define INCLUDE_vTaskSuspend                1
#define INCLUDE_vTaskDelayUntil             1
#define INCLUDE_vTaskDelay                  1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetCurrentTaskHandle   1
#define INCLUDE_xTaskGetIdleTaskHandle      1
#define INCLUDE_xTaskGetSchedulerState      1

/* The PIC24/dsPIC port only supports 1 here. ISRs at IPL 1 may call the
FromISR API; ISRs above 1 are never masked by the kernel and must not. */
#define configKERNEL_INTERRUPT_PRIORITY     0x01

/* The stock pdMS_TO_TICKS multiplies in TickType_t, which with 16-bit ticks
on a 16-bit int overflows for anything over 65 ms. Do the math in 32 bits. */
#define pdMS_TO_TICKS( xTimeInMs )  ( ( TickType_t ) ( ( ( unsigned long ) ( xTimeInMs ) * ( unsigned long ) configTICK_RATE_HZ ) / 1000UL ) )

#ifndef __ASSEMBLER__
    void fatalError( unsigned int code );       /* main.c */
    #define configASSERT( x )   if( ( x ) == 0 ) { fatalError( 1 /* FAULT_ASSERT */ ); }
#endif

#endif /* FREERTOS_CONFIG_H */
