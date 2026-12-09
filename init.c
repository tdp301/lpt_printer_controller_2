/*
 * File:   init.c
 *
 * Configuration bits and port setup for the dsPIC30F4013.
 */

// dsPIC30F4013 Configuration Bit Settings

// FOSC
#pragma config FOSFPR = HS2_PLL8        // 20 MHz xtal /2 x8 -> Fosc 80 MHz, Fcy 20 MHz
#pragma config FCKSMEN = CSW_FSCM_OFF   // Clock switching and fail-safe monitor disabled

// FWDT
#pragma config FWPSB = WDTPSB_16
#pragma config FWPSA = WDTPSA_512
#pragma config WDT = WDT_OFF            // Watchdog disabled (see readme)

// FBORPOR
#pragma config FPWRT = PWRT_64          // 64 ms power-up timer, lets the 5 V rail settle
#pragma config BODENV = BORV27          // Brown-out at 2.7 V
#pragma config BOREN = PBOR_ON          // Brown-out reset enabled
#pragma config MCLRE = MCLR_EN          // MCLR enabled

// FGS
#pragma config GWRP = GWRP_OFF
#pragma config GCP = CODE_PROT_OFF

// FICD
#pragma config ICS = ICS_PGD            // Debug on PGC/EMUC, PGD/EMUD (pins 8/9)

#include "global_includes.h"

void init_pins(void)
{
    /* All of RB is analog at reset on this part: make every AN pin digital
       (centronics data lines live on RB0-RB5, RB11, RB12). */
    ADPCFG = 0xFFFF;

    TRISA = 0xFFFF;
    TRISB = 0xFFFF;
    TRISC = 0xFFFF;
    TRISD = 0xFFFF;
    TRISF = 0xFFFF;

    /* Set output levels before switching TRIS so nothing glitches. */
    OUT_A = 1;
    OUT_B = 1;
    STATUS_LED1 = 0;
    RIBBON_LAT = RIBBON_OFF;

    INIT_HW_TRIS;

    /* Limit switch: latch low is applied only when asserted. The pin is left
       as an input (released) for now, same as the 18F. */
    LIMIT_SW_DRAIN = 1;
    LIMIT_SW_TRIS = INPUT_PIN;
}
