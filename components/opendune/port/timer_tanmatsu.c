// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Timer for the Tanmatsu badge: a faithful copy of opendune/src/timer.c,
// which is excluded from the build and replaced by this file (CMakeLists.txt
// leaves it out of OD_ENGINE_SRCS). Only the platform parts differ:
//
// - SIGALRM from setitimer(ITIMER_REAL) at s_timerSpeed (8333 us, 120 Hz)
//   becomes an esp_timer periodic alarm. Its callback runs on the esp_timer
//   task (task context, ESP_TIMER_TASK dispatch): it bumps the same
//   s_timer_count the engine's signal handler used and gives a counting
//   semaphore.
// - pause() becomes xSemaphoreTake() on that semaphore.
// - Timer_GetTime() stays gettimeofday() in milliseconds, exactly like the
//   engine's POSIX branch, so the catch-up arithmetic in Timer_InterruptRun
//   sees the same units.
//
// Everything else — the TimerNode list, Timer_InterruptRun's catch-up loops,
// the five volatile g_timer* counters, Timer_Tick, Timer_SetTimer,
// Timer_Sleep — is copied from the engine's timer.c so the engine sees the
// semantics it expects (NOTES.md, "Build 2 design").

#include <stdbool.h>  // First, so `bool` is _Bool here and the engine's
                      // types.h:112 typedef is skipped (#ifndef bool).
#include <stdlib.h>
#include <sys/time.h>

#include "types.h"  // Engine typedefs: uint8, uint16, uint32, bool.
/* Engine headers reached by relative path: opendune/src is deliberately NOT
 * an include dir (its src/string.h would shadow the system <string.h>). */
#include "../../../opendune/src/timer.h"    // Engine API: prototypes + g_timer* externs.
#include "../../../opendune/src/os/error.h" // Engine Warning().

/* Engine headers under opendune/src are reached by relative path: that
 * directory is deliberately NOT an include dir (its src/string.h would
 * shadow the system <string.h>). */
#include "../../../opendune/src/os/sleep.h"  // sleepIdle() macro
#include "input_tanmatsu.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

volatile uint32 g_timerGUI = 0;     /*!< Tick counter. Increases with 1 every tick when Timer 1 is enabled. Used for GUI. */
volatile uint32 g_timerGame = 0;    /*!< Tick counter. Increases with 1 every tick when Timer 2 is enabled. Used for game timing (units, ..). */
volatile uint32 g_timerInput = 0;   /*!< Tick counter. Increases with 1 every tick. Used for input timing. */
volatile uint32 g_timerSleep = 0;   /*!< Tick counter. Increases with 1 every tick. Used for sleeping. */
volatile uint32 g_timerTimeout = 0; /*!< Tick counter. Decreases with 1 every tick when non-zero. Used to timeout. */

static uint16 s_timersActive = 0;

typedef struct TimerNode {
	uint32 usec_left;
	uint32 usec_delay;
	void (*callback)(void);
	bool callonce;
} TimerNode;

static TimerNode *s_timerNodes = NULL;
static int s_timerNodeCount = 0;
static int s_timerNodeSize  = 0;

static uint32 s_timerLastTime;

static const uint32 s_timerSpeed = 1000000 / 120; /* Our timer runs at 120Hz */

/* The engine's POSIX branch counts SIGALRM deliveries in a volatile counter
 * and blocks on pause(); here the esp_timer alarm counts in the same way
 * and wakes the engine task through this semaphore. */
static volatile int s_timer_count = 0;
static SemaphoreHandle_t s_timer_count_semaphore = NULL;
static esp_timer_handle_t s_timer_alarm = NULL;

uint32 Timer_GetTime(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

/**
 * Run the timer interrupt handler.
 *
 * Copied from opendune/src/timer.c:88-131.
 */
static void Timer_InterruptRun(int arg)
{
	TimerNode *node;
	uint32 new_time, usec_delta, delta;
	int i;

	/* Lock the timer, to avoid double-calls */
	static bool timerLock = false;
	if (timerLock) return;
	timerLock = true;

	/* Calculate the time between calls */
	new_time   = Timer_GetTime();
	usec_delta = (new_time - s_timerLastTime) * 1000;
	s_timerLastTime = new_time;

	/* Walk all our timers, see which (and how often) it should be triggered */
	node = s_timerNodes;
	for (i = 0; i < s_timerNodeCount; i++, node++) {
		delta = usec_delta;

		/* No delay means: as often as possible, but don't worry about it */
		if (node->usec_delay == 0) {
			node->callback();
			continue;
		}

		if (node->callonce) {
			if (node->usec_left <= delta) {
				delta -= node->usec_left;
				node->usec_left = node->usec_delay;
				if(arg == 0) node->callback();
				while (node->usec_left <= delta) delta -= node->usec_left;
			}
		} else while (node->usec_left <= delta) {
			delta -= node->usec_left;
			node->usec_left = node->usec_delay;
			node->callback();
		}
		node->usec_left -= delta;
	}

	timerLock = false;
}

/* The esp_timer alarm callback: replaces the engine's SIGALRM handler
 * (timer.c:165-171). Runs on the esp_timer task. */
static void timer_alarm_callback(void* arg)
{
	(void)arg;
	s_timer_count++;
	xSemaphoreGive(s_timer_count_semaphore);
}

/* Replaces the engine's POSIX SleepAndProcessBackgroundTasks
 * (timer.c:173-197): the same counter logic, with the semaphore taking the
 * place of pause(). */
void SleepAndProcessBackgroundTasks(void)
{
	/* On the badge, drain the input queue before waiting for the next timer
	 * tick. Input_Tanmatsu_Pump() moves the USB mouse and processes scancode
	 * events into the engine history. Without this, the engine would sleep
	 * forever in Input_Keyboard_NextKey() when no timer is set. */
	Input_Tanmatsu_Pump();

	while (s_timer_count == 0) {
		xSemaphoreTake(s_timer_count_semaphore, portMAX_DELAY);
	}
	if (s_timer_count > 1) {
		Warning("s_timer_count = %d\n", (int)s_timer_count);
	}
	s_timer_count = 0;
	Timer_InterruptRun(0);
	if (s_timer_count > 0) {
		/* one more iteration if the alarm has been triggered
		 * during Timer_InterruptRun() */
		s_timer_count = 0;
		Timer_InterruptRun(1);	/* don't run "callonce" timers */
	}
}

/**
 * Initialize the timer.
 *
 * Copied from opendune/src/timer.c:258-286, POSIX branch: the sigaction
 * and setitimer become the esp_timer periodic alarm.
 */
void Timer_Init(void)
{
	s_timerLastTime = Timer_GetTime();

	s_timer_count_semaphore = xSemaphoreCreateCounting(0x7FFF, 0);
	if (s_timer_count_semaphore == NULL) {
		Warning("No semaphore for the timer alarm\n");
		return;
	}

	esp_timer_create_args_t args = {
		.callback       = timer_alarm_callback,
		.dispatch_method = ESP_TIMER_TASK,
		.name           = "od-timer",
	};
	esp_err_t err = esp_timer_create(&args, &s_timer_alarm);
	if (err != ESP_OK) {
		Warning("esp_timer_create failed: %d\n", (int)err);
		return;
	}
	err = esp_timer_start_periodic(s_timer_alarm, s_timerSpeed);
	if (err != ESP_OK) {
		Warning("esp_timer_start_periodic failed: %d\n", (int)err);
	}
}

/**
 * Uninitialize the timer.
 *
 * Copied from opendune/src/timer.c:291-303, POSIX branch: the itimer stop
 * becomes the alarm stop.
 */
void Timer_Uninit(void)
{
	if (s_timer_alarm != NULL) {
		esp_timer_stop(s_timer_alarm);
		esp_timer_delete(s_timer_alarm);
		s_timer_alarm = NULL;
	}

	free(s_timerNodes); s_timerNodes = NULL;
	s_timerNodeCount = 0;
	s_timerNodeSize = 0;
}

/**
 * Add a timer.
 * @param callback the callback for the timer.
 * @param usec_delay The interval of the timer.
 *
 * Copied from opendune/src/timer.c:310-323.
 */
void Timer_Add(void (*callback)(void), uint32 usec_delay, bool callonce)
{
	TimerNode *node;
	if (s_timerNodeCount == s_timerNodeSize) {
		s_timerNodeSize += 2;
		s_timerNodes = (TimerNode *)realloc(s_timerNodes, s_timerNodeSize * sizeof(TimerNode));
	}
	node = &s_timerNodes[s_timerNodeCount++];

	node->usec_left  = usec_delay;
	node->usec_delay = usec_delay;
	node->callback   = callback;
	node->callonce   = callonce;
}

/**
 * Change the interval of a timer.
 * @param callback The callback to change the timer of.
 * @param usec_delay The interval.
 *
 * Copied from opendune/src/timer.c:330-340.
 */
void Timer_Change(void (*callback)(void), uint32 usec_delay)
{
	int i;
	TimerNode *node = s_timerNodes;
	for (i = 0; i < s_timerNodeCount; i++, node++) {
		if (node->callback == callback) {
			node->usec_delay = usec_delay;
			return;
		}
	}
}

/**
 * Remove a timer from the queue.
 * @param callback Which callback to remove.
 *
 * Copied from opendune/src/timer.c:346-356.
 */
void Timer_Remove(void (*callback)(void))
{
	int i;
	TimerNode *node = s_timerNodes;
	for (i = 0; i < s_timerNodeCount; i++, node++) {
		if (node->callback == callback) {
			*node = s_timerNodes[--s_timerNodeCount];
			return;
		}
	}
}

/**
 * Handle game timers.
 *
 * Copied from opendune/src/timer.c:361-369.
 */
void Timer_Tick(void)
{
	if ((s_timersActive & TIMER_GUI)  != 0) g_timerGUI++;
	if ((s_timersActive & TIMER_GAME) != 0) g_timerGame++;
	g_timerInput++;
	g_timerSleep++;

	if (g_timerTimeout != 0) g_timerTimeout--;
}

/**
 * Set timers on and off.
 *
 * Copied from opendune/src/timer.c:378-393.
 *
 * @param timer The timer to switch.
 * @param set True sets the timer on, false sets it off.
 * @return True if timer was set, false if it was not set.
 */
bool Timer_SetTimer(TimerType timer, bool set)
{
	uint8 t;
	bool ret;

	t = (1 << (timer - 1));
	ret = (s_timersActive & t) != 0;

	if (set) {
		s_timersActive |= t;
	} else {
		s_timersActive &= ~t;
	}

	return ret;
}

/**
 * Sleep for an amount of ticks.
 * @param ticks The amount of ticks to sleep.
 *
 * Copied from opendune/src/timer.c:399-403.
 */
void Timer_Sleep(uint16 ticks)
{
	uint32 tick = g_timerSleep + ticks;
	while (tick >= g_timerSleep) sleepIdle();
}