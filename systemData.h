/*
 * File:   systemData.h
 *
 * Shared state between the carriage ISRs, the centronics driver and the
 * console task.
 */

#ifndef SYSTEMDATA_H
#define SYSTEMDATA_H

#include <stdint.h>

typedef enum
{
    PRN_STATE_STARTUP = 0,
    PRN_STATE_IDLE,
    PRN_STATE_PRINTING,
} printerStateType;

typedef enum
{
    DIRECTION_LEFT_TO_STOP,
    DIRECTION_RIGHT_FROM_STOP,
    DIRECTION_ERR,
} directionType;

typedef struct
{
    uint16_t int1_ints;             /* centronics ACK interrupts            */
    uint16_t quad_ints;             /* CN interrupts      (18F: portb_ints) */
    uint16_t lastQuad;              /* last A/B state     (18F: lastPortb)  */
    uint16_t resetOutputCountdown;  /* 10 ms ticks until outputs are parked */
    uint16_t leftCounts;            /* toward stop */
    uint16_t rightCounts;           /* toward ctr  */
    uint16_t left_counts_p;         /* since last print started */
    uint16_t right_counts_p;
    uint16_t errCounts;
    uint16_t bounceCounts;

    uint8_t limitSwDelay;
    uint8_t limitSwToggles;
    uint8_t printCycles;
    uint16_t b_toggles;             /* 18F: b4_toggles */
    uint16_t a_toggles;             /* 18F: b5_toggles */

    uint8_t rollingInputBuffer[32];

    printerStateType prnState;
    uint16_t startupCounts;

    directionType curDirection;

    /* new on the dsPIC build */
    uint16_t ackTimeouts;           /* ACK never arrived after a strobe     */
    uint16_t busyTimeouts;          /* BUSY stuck high, print aborted       */

    /* ink ribbon motor (owned by the carriage ISRs) */
    uint8_t ribbonOn;
    uint8_t ribbonSawMotion;        /* quadrature moved since ribbon_start  */
    uint16_t ribbonIdleTicks;       /* 10 ms ticks since start / last edge  */
    uint16_t ribbonRuns;
    uint16_t ribbonGiveUps;         /* stopped because no motion was seen   */

    /* external serial (UART2) */
    uint16_t extRxBytes;
    uint16_t extRxOverflows;        /* bytes dropped: ring or FIFO full     */
    uint16_t extLines;              /* lines sent to the printer            */
    uint16_t extMessages;           /* complete "\r\n" messages             */
    uint16_t extRxStale;            /* unfinished text dropped after idle   */
} SYSTEM_DATA_TYPE;

/* Defined in carriage.c. Zeroed by the C startup, same as the 18F. */
extern volatile SYSTEM_DATA_TYPE systemData;

#endif /* SYSTEMDATA_H */
