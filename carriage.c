/*
 * File:   carriage.c
 *
 * Carriage stepper quadrature interception and fake limit switch.
 * This is the 18F low-priority ISR (t2Int) split into its two sources:
 *
 *   _T2Interrupt  - 10 ms tick
 *     1. If the limit switch delay is on, decrement it and release
 *        LIMIT_SW_TRIS when it reaches zero. With limitSwDelay = 5 the
 *        switch is asserted then auto-released after ~50 ms.
 *     2. Status LED toggle / uptime counter (~1 s).
 *     3. Park the stepper outputs once resetOutputCountdown runs out.
 *     (The 18F also raised runSerialFlag here; the console task now paces
 *      itself with vTaskDelayUntil.)
 *
 *   _CNInterrupt  - change notification on IN_A (RC14/CN0), IN_B (RC13/CN1)
 *     These come from a couple of motor windings through an inverter.
 *     OUT_A (RF0) / OUT_B (RF1) are the outgoing bits.
 *     Depending on prnState, the output may be relayed from the input. In
 *     the PRN_STATE_PRINTING state, the output is only stepped while the head
 *     is moving left (toward the stop), always in the same sequence, so the
 *     paper tape only runs one way.
 *
 * Both ISRs run at CARRIAGE_IPL, so they never preempt each other and can
 * share lastOutput / systemData without locking. Task code that touches the
 * same fields must use CARRIAGE_LOCK/UNLOCK.
 */

#include "global_includes.h"

/* ---- Output control mode (pick one) ---- */
#define FWD_ONLY
//#define ALWAYS_RELAY
//#define NORMAL_DIR

volatile SYSTEM_DATA_TYPE systemData;

static volatile uint32_t globalTmr = 0;

/* Last value driven onto OUT_A/OUT_B (2-bit, pre-inversion), -1 = none yet.
   Was a static inside the 18F ISR; shared here by both carriage ISRs. */
static int lastOutput = -1;

#define CARRIAGE_LOCK(save)     SET_AND_SAVE_CPU_IPL(save, 7)
#define CARRIAGE_UNLOCK(save)   RESTORE_CPU_IPL(save)

/* Ink ribbon motor timing, in 10 ms T2 ticks.
   On at the start of a print cycle. Off once the quadrature has been still
   for RIBBON_STOP_TICKS after moving, or after RIBBON_NO_MOTION_TICKS if it
   never moved at all (e.g. printer board not powered). */
#define RIBBON_STOP_TICKS       100     /* 1 s */
#define RIBBON_NO_MOTION_TICKS  300     /* 3 s */

static inline void ribbonOff(void)
{
    RIBBON_LAT = RIBBON_OFF;
    systemData.ribbonOn = 0;
}

void carriage_init(void)
{
    /* Timer 2: 10 ms. Fcy / 64 = 312.5 kHz -> 3125 counts. */
    T2CON = 0;
    T2CONbits.TCKPS = 2;            /* 1:64 */
    TMR2 = 0;
    PR2 = (uint16_t)((FCY / 64UL / 100UL) - 1UL);
    _T2IP = CARRIAGE_IPL;
    _T2IF = 0;
    _T2IE = 1;
    T2CONbits.TON = 1;

    /* Change notification on RC14 (CN0, IN_A) and RC13 (CN1, IN_B). */
    CNEN1 = 0;
    CNEN2 = 0;
    CNPU1 = 0;                      /* inputs are driven by the inverter */
    CNPU2 = 0;
    _CN0IE = 1;
    _CN1IE = 1;
    (void)PORTC;
    _CNIP = CARRIAGE_IPL;
    _CNIF = 0;
    _CNIE = 1;
}

void resetState(void)
{
    int ipl;

    CARRIAGE_LOCK(ipl);
    systemData.startupCounts = 0;
    systemData.prnState = PRN_STATE_STARTUP;

    systemData.leftCounts = 0;
    systemData.rightCounts = 0;
    systemData.errCounts = 0;
    systemData.curDirection = DIRECTION_ERR;

    ribbonOff();
    CARRIAGE_UNLOCK(ipl);
}

/* Called at the start of each print cycle. Restarts the timeout if the
   ribbon is already running. */
void ribbon_start(void)
{
    int ipl;

    CARRIAGE_LOCK(ipl);
    systemData.ribbonSawMotion = 0;
    systemData.ribbonIdleTicks = 0;
    systemData.ribbonOn = 1;
    systemData.ribbonRuns++;
    RIBBON_LAT = RIBBON_ON;
    CARRIAGE_UNLOCK(ipl);
}

uint32_t getGlobalTmr(void)
{
    uint32_t v;
    int ipl;

    CARRIAGE_LOCK(ipl);             /* 32-bit read is not atomic on a 16-bit core */
    v = globalTmr;
    CARRIAGE_UNLOCK(ipl);
    return v;
}

static inline void assertLimitSwitch(void)
{
    LIMIT_SW_DRAIN = 0;
    LIMIT_SW_TRIS = OUTPUT_PIN;
    systemData.limitSwDelay = 5;    /* 5 cycles on */
    systemData.limitSwToggles++;
}

/*-----------------------------------------------------------------------*/

void __attribute__((__interrupt__, no_auto_psv)) _T2Interrupt(void)
{
    static uint16_t counter = 0;

    _T2IF = 0;

    if (systemData.limitSwDelay > 0)
    {
        systemData.limitSwDelay--;
    }
    else
    {
        LIMIT_SW_TRIS = INPUT_PIN;  /* in case was driving */
    }

    if (counter++ > 100)
    {
        counter = 0;

        STATUS_LED1 = !STATUS_LED1;
        globalTmr++;
    }

    if (systemData.resetOutputCountdown > 0)
    {
        systemData.resetOutputCountdown--;
    }
    if (systemData.resetOutputCountdown == 0)
    {
        lastOutput = 3;
        OUT_A = 0;
        OUT_B = 0;
    }

    /* Ink ribbon motor */
    if (systemData.ribbonOn)
    {
        systemData.ribbonIdleTicks++;

        if (systemData.ribbonSawMotion)
        {
            if (systemData.ribbonIdleTicks >= RIBBON_STOP_TICKS)
            {
                ribbonOff();
            }
        }
        else if (systemData.ribbonIdleTicks >= RIBBON_NO_MOTION_TICKS)
        {
            systemData.ribbonGiveUps++;
            ribbonOff();
        }
    }
}

/*-----------------------------------------------------------------------*/

//Note: expected in left direction toward stop (after inv)
//  A (5)  0 1 1 0 0
//  B (14) 0 0 1 1 0
//         0 2 3 1 0
// In right direction after inv
//  A      0 0 1 1 0
//  B      0 1 1 0 0
//         0 1 3 2 0

void __attribute__((__interrupt__, no_auto_psv)) _CNInterrupt(void)
{
    static uint8_t bufferIndex = 0;
    uint8_t currentQuad;

    /* Clear the flag before sampling so an edge that lands while this ISR is
       running re-triggers it rather than being lost. */
    _CNIF = 0;
    currentQuad = QUAD_IN_READ();

    systemData.quad_ints++;

    systemData.rollingInputBuffer[bufferIndex] = currentQuad;
    bufferIndex++;
    if (bufferIndex >= 32)
        bufferIndex = 0;

    if ((currentQuad & 0x1) != (systemData.lastQuad & 0x1))
    {
        systemData.b_toggles++;
    }
    if ((currentQuad & 0x2) != (systemData.lastQuad & 0x2))
    {
        systemData.a_toggles++;
    }

    if (currentQuad != systemData.lastQuad)
    {
        /* Any real edge counts as motion for the ribbon motor timeout. */
        if (systemData.ribbonOn)
        {
            systemData.ribbonSawMotion = 1;
            systemData.ribbonIdleTicks = 0;
        }

        switch (systemData.lastQuad)
        {
            case 0:
                if (currentQuad == 2)
                    systemData.curDirection = DIRECTION_LEFT_TO_STOP;
                else if (currentQuad == 1)
                    systemData.curDirection = DIRECTION_RIGHT_FROM_STOP;
                break;
            case 1:
                if (currentQuad == 0)
                    systemData.curDirection = DIRECTION_LEFT_TO_STOP;
                else if (currentQuad == 3)
                    systemData.curDirection = DIRECTION_RIGHT_FROM_STOP;
                break;
            case 2:
                if (currentQuad == 3)
                    systemData.curDirection = DIRECTION_LEFT_TO_STOP;
                else if (currentQuad == 0)
                    systemData.curDirection = DIRECTION_RIGHT_FROM_STOP;
                break;
            case 3:
                if (currentQuad == 1)
                    systemData.curDirection = DIRECTION_LEFT_TO_STOP;
                else if (currentQuad == 2)
                    systemData.curDirection = DIRECTION_RIGHT_FROM_STOP;
                break;
            default:
                break;
        }   //end switch (last pin state)

        if (systemData.curDirection == DIRECTION_ERR)
        {
            systemData.errCounts++;
        }
        else
        {
            if (systemData.curDirection == DIRECTION_RIGHT_FROM_STOP)
            {
                systemData.rightCounts++;
                systemData.right_counts_p++;
            }
            else if (systemData.curDirection == DIRECTION_LEFT_TO_STOP)
            {
                systemData.leftCounts++;
                systemData.left_counts_p++;
            }

            //----------------------------------------------------
            // Limit sw control
            if (systemData.prnState == PRN_STATE_STARTUP)
            {
                systemData.startupCounts++;
                if (systemData.startupCounts >= 50)
                {
                    systemData.prnState = PRN_STATE_IDLE;

                    assertLimitSwitch();
                }
            }
        }   //end if NO ERROR
    }   //end if PINS CHANGED
    else
        systemData.bounceCounts++;

    //----------------------------------------------------
    // Output control
#ifdef ALWAYS_RELAY
    //relay
    OUT_A = !IN_A;
    OUT_B = !IN_B;
#elif defined(NORMAL_DIR)
    if (systemData.prnState == PRN_STATE_IDLE)
    {
        //relay
        OUT_A = IN_A;
        OUT_B = IN_B;
    }
    else if (systemData.prnState == PRN_STATE_PRINTING)
    {
        if (systemData.curDirection != DIRECTION_LEFT_TO_STOP)
        {
            OUT_A = IN_A;
            OUT_B = IN_B;
        }
        else if (systemData.leftCounts > 260)
        {
            OUT_A = IN_A;
            OUT_B = IN_B;
        }
    }
#elif defined(FWD_ONLY)
    {
        // 1 3 2 0 right
        // 0 2 3 1 left
        int currentOutput = -1;

        //279 counts is normal span
        // Current issue: If the entire 279*2 pulses are left in it seems to print at speed ok,
        //  but if any outside segments are removed it seems to always print when not moving.
        //  When reducing to ANY segment, left or right, we are left with nothing.
        int commutate = (systemData.prnState == PRN_STATE_PRINTING) && (
            (systemData.curDirection == DIRECTION_LEFT_TO_STOP)  ); //|| (lastOutput != 3)
//        ((systemData.curDirection == DIRECTION_LEFT_TO_STOP) && (systemData.left_counts_p > 100)) ||
//        ((systemData.curDirection == DIRECTION_RIGHT_FROM_STOP) && (systemData.right_counts_p <170)) );
//        (systemData.left_counts_p > 100) &&        (systemData.right_counts_p <50));
//        (systemData.left_counts_p > 200));
//        ((systemData.left_counts_p < 8) || (systemData.left_counts_p>200)) && (systemData.right_counts_p <100));

        if ((currentQuad != systemData.lastQuad) && commutate)
        {
            if (lastOutput == -1)
            {
                currentOutput = currentQuad;
            }
            else
            {
                switch (lastOutput)
                {
                    case 0:
                        currentOutput = 2;
                        break;
                    case 1:
                        currentOutput = 0;
                        break;
                    case 2:
                        currentOutput = 3;
                        break;
                    case 3:
                        currentOutput = 1;
                        break;
                    default:
                        break;
                }
            }
            // bit 1 is A, bit 0 is B (inverted on the way out)
            OUT_A = (currentOutput & 0x2) == 0;
            OUT_B = (currentOutput & 0x1) == 0;

            lastOutput = currentOutput;

            systemData.resetOutputCountdown = 25; //250 ms
        }   //end if (input changed)
    }
#endif

    systemData.lastQuad = currentQuad;
}
