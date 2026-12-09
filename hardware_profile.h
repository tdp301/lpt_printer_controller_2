/*
 * File:   hardware_profile.h
 *
 * Pin map and clock for the dsPIC30F4013 printer controller.
 * Port of printer_controller_18f (PIC18F45K80).
 *
 * dsPIC30F4013, 40-pin DIP
 *
 *   Conn                Pin fcn          Pin | Pin  Pin fcn          Conn
 *   ------------------  ---------------  --- | ---  ---------------  ------------------
 *   MCLR                MCLR               1 | 40   AVDD
 *   Centronics D0       RB0                2 | 39   AVSS
 *   Centronics D1       RB1                3 | 38   RB9              (unused, no CN)
 *   Centronics D2       RB2                4 | 37   RB10             (unused, no CN)
 *   Centronics D3       RB3                5 | 36   RB11             Centronics D6
 *   Centronics D4       RB4                6 | 35   RB12             Centronics D7
 *   Centronics D5       RB5                7 | 34   RD0
 *   (PGC)               RB6                8 | 33   RD1              Centronics STROBE
 *   (PGD)               RB7                9 | 32   VDD
 *                       RB8               10 | 31   VSS
 *   VDD                                   11 | 30   RF0              QEI A out
 *   VSS                                   12 | 29   RF1              QEI B out
 *   20 MHz xtal         OSC1              13 | 28   RF4/U2RX         ext serial rx (text to print)
 *   20 MHz xtal         OSC2              14 | 27   RF5/U2TX         ext serial tx (idle, unused)
 *   QEI B in            RC13/CN1          15 | 26   RF2/U1RX         debug console rx
 *   QEI A in            RC14/CN0          16 | 25   RF3/U1TX         debug console tx
 *   Centronics BUSY     RA11/INT0         17 | 24   RF6              Ribbon motor out
 *                       RD9/INT2          18 | 23   RD8/INT1         Centronics ACK
 *   Fake limit sw out   RD3               19 | 22   RD2              LED 1
 *   VSS                                   20 | 21   VDD
 *
 * Differences vs. the "dspic30F4013" tab of printer driver pinout.xlsx:
 *   - QEI A/B in moved from RB9/RB10 (pins 38/37) to RC14/RC13 (pins 16/15).
 *     RB9/RB10 have no change-notification interrupt on this part.
 *   - STROBE on RD1 (pin 33). The sheet listed pin 20, which is VSS.
 *   - ACK on RD8/INT1 (pin 23). INT1 is only available on that pin.
 */

#ifndef HARDWARE_PROFILE_H
#define HARDWARE_PROFILE_H

#include <xc.h>

/* ------------------------------------------------------------------ clock */
/* 20 MHz crystal, FOSFPR = HS2_PLL8: Fosc = 20/2 * 8 = 80 MHz, Fcy = Fosc/4 */
#define SYS_XTAL_HZ     20000000UL
#define FCY             20000000UL      /* also used by libpic30 __delay_us() */

#define OUTPUT_PIN 0
#define INPUT_PIN  1

/* --------------------------------------------- carriage stepper quadrature */
/*
 * Wiring (same as the 18F board, only the uC pins changed):
 *  <- Pin 14 (InB) --- RF1 "OUT_B" ---------------------------\  inv logic
 *  -> Signal for 14 -- Inverter --> 470 ohm --> RC13 "IN B" --/
 *  <- Pin 5  (InA) --- RF0 "OUT_A" ---------------------------\  inv logic
 *  -> Signal for 5  -- Inverter --> 470 ohm --> RC14 "IN A" --/
 */
#define IN_A            _RC14           /* pin 16, CN0  (18F: RB5) */
#define IN_B            _RC13           /* pin 15, CN1  (18F: RB4) */
#define OUT_A           _LATF0          /* pin 30       (18F: RD7) */
#define OUT_B           _LATF1          /* pin 29       (18F: RD6) */

/* Two-bit quadrature state: bit1 = A, bit0 = B. Same encoding as the
   18F's (PORTB >> 4), where bit1 was RB5 (A) and bit0 was RB4 (B). */
#define QUAD_IN_READ()  ((uint8_t)((PORTC >> 13) & 0x3))

/* ------------------------------------------------------------ centronics */
#define BUSY_IN         _RA11           /* pin 17 */
#define ACK_IN          _RD8            /* pin 23, INT1 */
#define STROBE_LAT      _LATD1          /* pin 33 */
#define STROBE_TRIS     _TRISD1

/* D0..D5 = RB0..RB5, D6 = RB11, D7 = RB12 */
#define CENT_DATA_MASK_B    0x183Fu

#define SET_CENT_INPUT  { TRISB |= CENT_DATA_MASK_B; STROBE_TRIS = INPUT_PIN; }
#define SET_CENT_OUTPUT { TRISB &= ~CENT_DATA_MASK_B; STROBE_TRIS = OUTPUT_PIN; }
#define SET_CENT_HIGH   { LATB |= CENT_DATA_MASK_B; STROBE_LAT = 1; }

/* --------------------------------------------------------- limit switch */
/* Pseudo open drain: LAT held low, TRIS switched to drive/release. */
#define LIMIT_SW_DRAIN  _LATD3          /* pin 19 */
#define LIMIT_SW_TRIS   _TRISD3

/* ------------------------------------------------------------- outputs */
#define STATUS_LED1     _LATD2          /* pin 22 */

/* Ink ribbon motor enable. Runs from the start of a print cycle until the
   carriage quadrature has been still for a while (see carriage.c). */
#define RIBBON_LAT      _LATF6          /* pin 24 */
#define RIBBON_ON       1               /* active level for relay on */
#define RIBBON_OFF      (!RIBBON_ON)

/* Pins that are driven from reset. Everything else stays an input. */
#define INIT_HW_TRIS {                                  \
        _TRISD2 = OUTPUT_PIN;   /* LED 1 */             \
        _TRISF0 = OUTPUT_PIN;   /* OUT_A */             \
        _TRISF1 = OUTPUT_PIN;   /* OUT_B */             \
        _TRISF6 = OUTPUT_PIN;   /* ribbon motor */      \
    }

/* --------------------------------------------------- interrupt priorities */
/*
 * The FreeRTOS port masks only IPL 1 (configKERNEL_INTERRUPT_PRIORITY) in
 * critical sections. Anything above that is never delayed by the kernel but
 * must NOT call any FreeRTOS API.
 *
 * The CN (quadrature) and T2 (10 ms) ISRs share state, so they run at the
 * same priority and can never preempt each other (the 18F ran both in one
 * low-priority vector).
 */
#define CARRIAGE_IPL    6               /* _CNInterrupt, _T2Interrupt   */
#define UART_IPL        2               /* _U1TXInterrupt, _U2RXInterrupt (no RTOS API) */
/* INT1 (ACK) uses configKERNEL_INTERRUPT_PRIORITY since it notifies a task */

#endif /* HARDWARE_PROFILE_H */
