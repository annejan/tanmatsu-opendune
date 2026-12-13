// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Temporary stand-ins for the platform side of the engine, so the engine
// sources link while the real port drivers are written one at a time
// (NOTES.md, build order a-d). Each definition moves to its real file and
// disappears from here:
//   video_tanmatsu.c -> Video_* (build step b, DONE)
//   timer_tanmatsu.c -> Timer_*, SleepAndProcessBackgroundTasks (c)
//   main.c            -> __wrap_exit (d)

#include <stddef.h>

#include "types.h"
/* Engine headers reached by relative path: opendune/src is deliberately NOT
 * an include dir (its src/string.h would shadow the system <string.h>). */
#include "../../../opendune/src/timer.h"

volatile uint32 g_timerGUI = 0;
volatile uint32 g_timerGame = 0;
volatile uint32 g_timerInput = 0;
volatile uint32 g_timerSleep = 0;
volatile uint32 g_timerTimeout = 0;

uint32 Timer_GetTime(void) { return 0; }
void Timer_Sleep(uint16 ticks) { (void)ticks; }
bool Timer_SetTimer(TimerType timer, bool set) { (void)timer; (void)set; return false; }
void Timer_Init(void) {}
void Timer_Uninit(void) {}
void Timer_Tick(void) {}
void Timer_Add(void (*callback)(void), uint32 usec_delay, bool callonce)
{
	(void)callback; (void)usec_delay; (void)callonce;
}
void Timer_Change(void (*callback)(void), uint32 usec_delay)
{
	(void)callback; (void)usec_delay;
}
void Timer_Remove(void (*callback)(void)) { (void)callback; }
void SleepAndProcessBackgroundTasks(void) {}

void __wrap_exit(int status) { (void)status; for (;;) {} }