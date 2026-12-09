# Printer controller (dsPIC30F4013 + FreeRTOS)

Connects to a KXP-1150 and spoofs some physical states. The carriage motor drives a
paper tape: this board feeds text to the printer over centronics, relays the carriage
stepper quadrature in only one direction, and fakes the carriage end-stop switch.

This replaces `../printer_controller_code/printer_controller_18f` (PIC18F45K80).

## Build

MPLAB X 5.45 / XC16 1.61 / dsPIC30F_DFP 1.3.82. Open this folder as a project.

* `MPLAB_DSPIC_PORT` must stay defined (project macro). Without it the FreeRTOS port
  builds an initial task stack without the DSP registers and the first context
  switch crashes.
* The FreeRTOS 10.3.1 kernel is copied into `FreeRTOS/Source` (only the files used),
  so this project doesn't depend on the old folder.

## Files

| file | contents |
|---|---|
| `main.c` | `main()`, fault/trap handlers, RTOS hooks |
| `init.c` | config bits, port setup |
| `carriage.c` | quadrature CN ISR, 10 ms T2 ISR, limit switch, `resetState()` |
| `centronics.c` | LPT byte/string send, INT1 (ACK) ISR |
| `console.c` | console task (replaces the 18F `main()` serial loop) |
| `uart.c` | UART1 driver, interrupt driven tx |
| `extserial.c` | UART2 external serial input, line splitting, print task |
| `hardware_profile.h` | pin map, clock, interrupt priorities |

## Pinout changes vs. `printer driver pinout.xlsx` (dspic30F4013 tab)

| signal | sheet | used | why |
|---|---|---|---|
| QEI A in | RB9, pin 38 | **RC14, pin 16** (CN0) | RB9/RB10 have no change-notification interrupt |
| QEI B in | RB10, pin 37 | **RC13, pin 15** (CN1) | same |
| Centronics STROBE | pin 20 | **RD1, pin 33** | pin 20 is VSS |
| Centronics ACK | (INT1, no pin) | **RD8, pin 23** (INT1) | INT1 is only on RD8 |

Added after the port: **ink ribbon motor out on RF6, pin 24** (active high,
`RIBBON_ON` in `hardware_profile.h`).
**External serial in on U2RX = RF4, pin 28** (U2TX RF5, pin 27, enabled but unused).

The rest matches the sheet.

## External serial (UART2)

115200 8N1 (`EXT_BAUD` in `extserial.c`), 3.3/5 V logic levels, not RS-232.
Send text ending in `\r\n` (a bare `\n` also works) and it gets printed.

* Lines longer than `PRINT_LINE_MAX` (65, `global_includes.h`) break at the last
  space that fits, or mid-word if there is none. Spaces at the break are dropped.
* The pieces print **last piece first**. The printer prints each line right to
  left, so on the tape what prints first reads last; reversing the pieces makes the
  message read in order. That means nothing prints until the whole message is in.
* A message can be at most 127 characters (the receive buffer), about two printed
  lines. If the buffer fills before `\r\n`, what's buffered prints as its own message
  and the rest follows as another, so those two parts come out swapped.
* Each line waits until the previous one has finished printing (ribbon off, i.e. the
  carriage quadrature has been still for 1 s) and at least 1 s
  (`PRINT_LINE_GAP_MS`) since it was sent, so the printer returns to the start instead
  of printing the next line backwards. That applies between separate messages too.
* `PRINT_UNIDIRECTIONAL` in `centronics.c` can prefix each line with `ESC U 1`
  (unidirectional printing). It's off: with it on, nothing printed at all.
* When a line switches the ribbon relay on, sending waits 150 ms so the switching
  noise is over first.
* A message stays in the receive buffer until all its pieces have printed, so bytes
  sent meanwhile can overflow it; they're dropped and counted. A host should wait for
  each message to print before sending the next one if they add up to more than
  127 bytes.
* The extserial task is the only one that drives the printer. Console `p` asks it to
  do the test print.
* Text with no `\r\n` yet is thrown away after 1 s with no new bytes
  (`RX_STALE_MS`), so stray noise bytes don't get printed in front of the next message.
* Counts (bytes, dropped, stale, messages, lines printed) and the last line received
  are on console screen 3.

## Ink ribbon motor

Turns on at the start of every print cycle (`sendPrinterString`). Turns off 1 s after
the carriage quadrature stops changing, or after 3 s if no quadrature motion is seen
at all (e.g. the printer board is unpowered). `r` also turns it off. Status and counts
are on console screen 3. Timings are `RIBBON_STOP_TICKS` / `RIBBON_NO_MOTION_TICKS` in
`carriage.c`. The full pin table is at the top of `hardware_profile.h`.

## Behavior differences vs. the 18F

* Clock: 20 MHz crystal, HS/2 x PLL8, 20 MIPS (was 5 MIPS). Console is still 115200
  8N1 on UART1 (RF3 tx / RF2 rx), actual rate 113.6 k (-1.4 %).
* The 18F's single low-priority ISR is now two vectors (CN + T2) at IPL 6. They share
  a priority so they never preempt each other, and the RTOS never masks them.
* The console loop is a FreeRTOS task with a 100 ms `vTaskDelayUntil` instead of a
  flag from the T2 ISR.
* Centronics waits are RTOS waits with timeouts instead of infinite spins:
  BUSY 5 s (aborts the string), ACK 100 ms (counts and moves on). Counts are on
  screen 3. Strobe timings match what the 18F actually produced (its `delay1us()`
  was 4 us).
* Watchdog is off. The 18F's WDT was on at 1:1048576 (~70 min) and never cleared.
* New console screen `4`: stack high-water marks, free heap, boot RCON, last fault.
  Traps / stack overflow / failed malloc record a fault code and reset (they halt
  instead in a debug build).

## Console

`0`-`4` select screen, `r` reset state (so the stock board can be power cycled),
`p` test print.

## RAM

2 KB total, ~91 % used at build. FreeRTOS heap is 1240 B (console stack 240 words,
extserial 140 words, idle 128 words, ~58 B spare). The UART1 tx ring was cut to 64 B
to make room. Check the stack free numbers on screen 4 on the real board; if either
task is near 0, take words from one with headroom. The budget is in `FreeRTOSConfig.h`.
