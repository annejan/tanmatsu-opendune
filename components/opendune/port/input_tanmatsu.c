// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Input pump for the Tanmatsu badge: drain the BSP queue into the engine's
// Input_EventHandler. Design in NOTES.md "Build 3 input pump".
//
// - SCANCODE events only (games read them; KEYBOARD ascii events ignored).
// - BSP release encoding scancode|0x80 matches engine expectation.
// - ESCAPED scancodes (0xE0 prefix): split into 0xE0 then lowbyte.
// - Space keys: NAV SPACE_L/M/R → synthetic left/right click pairs.
// - Arrows: pump uses scancode path only (BSP sends duplicate NAV events);
//   port must synthesize hold-repeat at ~15-20 Hz (BSP repeat thread disabled).

#include <stdbool.h>  // First, so `bool` is _Bool; engine types.h typedef skipped.
#include <stdint.h>
#include <stdio.h>

#include "sdlog.h"
#include "types.h"  // Engine typedefs: uint8, uint16, uint32, bool.
#include "../../../opendune/src/input/input.h"  // Engine input API.
#include "../../../opendune/src/input/mouse.h"  // Mouse_EventHandler.
#include "../../../opendune/src/opendune.h"  // Game_LoadScenario, g_gameMode, g_scenarioID, GM_NORMAL.
#include "../../../opendune/src/house.h"  // g_playerHouseID.
#include "../../../opendune/src/gui/widget.h"  // g_curWidgetYBase.
#include "../../../opendune/src/gui/font.h"  // g_fontCurrent.

#include "bsp/audio.h"
#include "bsp/device.h"
#include "bsp/input.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "usb_mouse.h"

// BSP queue has 32 places (badge_bsp_input.c); a key press can be three events.
#define QUEUE_TIMEOUT_MS 0  // Non-blocking drain.

static const char *TAG = "Input";

// Arrow key hold-repeat: track when each arrow was pressed, repeat faster over time.
#define ARROW_REPEAT_START_MS 300   // First repeat after 300 ms hold
#define ARROW_REPEAT_MIN_MS 50      // Minimum gap between repeats when fast
#define ARROW_REPEAT_MAX_MS 200     // Maximum gap between repeats when slow
typedef struct {
    uint32_t press_tick;      // When first pressed (0 = not held)
    uint32_t last_repeat_tick; // Last repeat
    uint8_t arrow_scancode;    // 0x48, 0x4B, 0x4D, 0x50 (after 0xE0 translation)
} arrow_hold_t;
static arrow_hold_t s_arrows[4]; // UP, LEFT, RIGHT, DOWN (index 0-3)

#ifndef INPUT_TANMATSU_RELEASE
// Unattended test: autorun.txt controls how long the app runs.
static int autorun_volume = -1;
static char autorun_what[32] = "";
static bool autorun_active = false;
static unsigned autorun_seconds = 0;
static TickType_t autorun_start_ticks = 0;

// Step 1: autorun-running marker file to prevent orphaned app after crash.
static void autorun_marker_create(void) {
    FILE *f = fopen("/sd/opendune/autorun-running", "w");
    if (f) fclose(f);
}

static void autorun_marker_delete(void) {
    remove("/sd/opendune/autorun-running");
}

static bool autorun_marker_check(void) {
    FILE *f = fopen("/sd/opendune/autorun-running", "r");
    if (f) { fclose(f); return true; }
    return false;
}

static bool autorun_read(char *what, size_t size, unsigned *seconds) {
    FILE *f = fopen("/sd/opendune/autorun.txt", "r");
    if (f == NULL) return false;
    char line[32] = "";
    bool ok = fgets(what, size, f) != NULL;
    if (ok) what[strcspn(what, "\r\n")] = '\0';
    if (!ok || fgets(line, sizeof(line), f) == NULL || sscanf(line, "%u", seconds) != 1) *seconds = 0;
    // Third line: volume 0-100. -1 if absent.
    int vol = -1;
    if (fgets(line, sizeof(line), f) != NULL) sscanf(line, "%d", &vol);
    fclose(f);
    remove("/sd/opendune/autorun-done.txt");
    rename("/sd/opendune/autorun.txt", "/sd/opendune/autorun-done.txt");  // before the run: no crash loop
    if (vol >= 0 && vol <= 100) autorun_volume = vol;
    if (ok) {
        snprintf(autorun_what, sizeof(autorun_what), "%s", what);
        ESP_LOGI(TAG, "AUTORUN start: %s, %u s, volume %d", what, *seconds, autorun_volume);
    }
    return ok && what[0] != '\0';
}

// Check for an unfinished autorun run from a previous crash.
static void autorun_check_crashed(void) {
    if (autorun_marker_check()) {
        autorun_marker_delete();
        sdlog_printf("previous autorun run did not finish: back to the launcher");
        sdlog_sync();
        vTaskDelay(pdMS_TO_TICKS(500));  // Let SD writer flush
        bsp_device_restart_to_launcher();
    }
}
#endif

#ifndef INPUT_TANMATSU_RELEASE
static void autorun_exit_task(void* arg) {
    (void)arg;
    ESP_LOGE(TAG, "autorun_exit_task started, will exit after %u s", autorun_seconds);
    vTaskDelay(pdMS_TO_TICKS(autorun_seconds * 1000));
    ESP_LOGE(TAG, "AUTORUN done");
    sdlog_sync();
    // sdlog_sync() only sets a flag and notifies the writer task; the writer
    // wakes after a 200ms delay, drains the ring, and flushes. Without this
    // wait the restart may beat the writer to the card.
    vTaskDelay(pdMS_TO_TICKS(500));
    autorun_marker_delete();
    bsp_device_restart_to_launcher();
    // Should not reach here.
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}

static void autorun_keys_task(void* arg) {
    (void)arg;
    ESP_LOGE(TAG, "KEYS task started");
    vTaskDelay(pdMS_TO_TICKS(10000));  // 10 s after start
    ESP_LOGE(TAG, "KEYS test: arrow keys");
    // Test four arrows: UP, LEFT, RIGHT, DOWN (extended scancode prefix 0xE0).
    for (uint8_t i = 0; i < 4; i++) {
        uint32_t sc = 0xE048;  // UP
        if (i == 1) sc = 0xE04B;  // LEFT
        if (i == 2) sc = 0xE04D;  // RIGHT
        if (i == 3) sc = 0xE050;  // DOWN
        ESP_LOGE(TAG, "KEYS test: arrow %d before: mouse=(%d,%d)", i, g_mouseX, g_mouseY);
        Input_EventHandler(0xE0);
        Input_EventHandler((uint8_t)(sc & 0x7F));
        vTaskDelay(pdMS_TO_TICKS(500));
        ESP_LOGE(TAG, "KEYS test: arrow %d after: mouse=(%d,%d)", i, g_mouseX, g_mouseY);
    }
    
    // Test hold-repeat: set the arrow state and let the pump's repeat logic fire.
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGE(TAG, "KEYS test: hold-repeat RIGHT 2.5s");
    g_mouseX = 0;  // Start from left edge to measure full movement.
    int x_before = g_mouseX;
    TickType_t start = xTaskGetTickCount();
    // Simulate holding RIGHT: set press_tick so the pump's repeat logic fires.
    s_arrows[2].press_tick = xTaskGetTickCount();
    s_arrows[2].last_repeat_tick = xTaskGetTickCount();
    s_arrows[2].arrow_scancode = 0x4D;  // RIGHT
    // Let the pump's repeat fire for 2.5 seconds.
    vTaskDelay(pdMS_TO_TICKS(2500));
    s_arrows[2].press_tick = 0;  // Release
    vTaskDelay(pdMS_TO_TICKS(500));
    int x_after = g_mouseX;
    uint32_t ms = (xTaskGetTickCount() - start) * portTICK_PERIOD_MS;
    ESP_LOGE(TAG, "KEYS test: hold-repeat X %d->%d (delta %d) in %u ms", x_before, x_after, x_after - x_before, ms);
    
    vTaskDelete(NULL);
}

static void autorun_mission_task(void* arg) {
    (void)arg;
    ESP_LOGE(TAG, "MISSION task started");
    
    // Wait for engine boot to intro animation
    vTaskDelay(pdMS_TO_TICKS(10000));
    ESP_LOGE(TAG, "MISSION: initial gameMode %d, scenario %d", g_gameMode, g_scenarioID);
    
    // Skip intro: press space (0x39), then release (0xB9)
    ESP_LOGE(TAG, "MISSION: pressing space to skip intro");
    Input_EventHandler(0x39);
    vTaskDelay(pdMS_TO_TICKS(100));
    Input_EventHandler(0xB9);
    vTaskDelay(pdMS_TO_TICKS(3000));
    
    ESP_LOGE(TAG, "MISSION: after intro skip, gameMode %d", g_gameMode);
    
    // Click "Play a game" on the menu. Widget 21, first item.
    // g_curWidgetYBase set at opendune.c:798, used to position widget text.
    // Main menu has 3-5 items; first is "Play a game".
    ESP_LOGE(TAG, "MISSION: clicking Play a game");
    uint16 yBase = g_curWidgetYBase + 160;
    ESP_LOGE(TAG, "MISSION: yBase=%d", yBase);
    
    Mouse_EventHandler(160, yBase, false, false);  // move
    vTaskDelay(pdMS_TO_TICKS(200));
    uint16 in = Mouse_CheckButtons(0x01);  // left down
    if (in != 0x2D) Input_HandleInput(in);
    vTaskDelay(pdMS_TO_TICKS(200));
    in = Mouse_CheckButtons(0x00);  // left up
    if (in != 0x2D) Input_HandleInput(in);
    
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGE(TAG, "MISSION: gameMode after Play a game click: %d", g_gameMode);
    
    // Now should be GM_PICKHOUSE. Click Atreides at (16, 56) + widget offset.
    // GUI_PickHouse allocates widgets at (16,56), (112,56), (208,56) for A, O, H.
    // Widget width=96, height=104, so center Atreides at (16+48, 56+52) = (64, 108).
    ESP_LOGE(TAG, "MISSION: clicking Atreides at (64, 108)");
    Mouse_EventHandler(64, 108, false, false);  // move
    vTaskDelay(pdMS_TO_TICKS(200));
    in = Mouse_CheckButtons(0x01);  // left down
    if (in != 0x2D) Input_HandleInput(in);
    vTaskDelay(pdMS_TO_TICKS(200));
    in = Mouse_CheckButtons(0x00);  // left up
    if (in != 0x2D) Input_HandleInput(in);
    
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGE(TAG, "MISSION: gameMode after Atreides click: %d", g_gameMode);
    
    // Now should be GM_RESTART; engine will load scenario and show briefing.
    // Click through mentat dialogs: widget at (168, 168) and (240, 168).
    // GUI_Mentat_ShowDialog allocates widgets for PROCEED/REPEAT.
    ESP_LOGE(TAG, "MISSION: clicking through mentat dialogs");
    for (int i = 0; i < 5; i++) {
        Mouse_EventHandler(200, 168, false, false);  // move to dialog area
        vTaskDelay(pdMS_TO_TICKS(200));
        in = Mouse_CheckButtons(0x01);  // left down
        if (in != 0x2D) Input_HandleInput(in);
        vTaskDelay(pdMS_TO_TICKS(200));
        in = Mouse_CheckButtons(0x00);  // left up
        if (in != 0x2D) Input_HandleInput(in);
        vTaskDelay(pdMS_TO_TICKS(2000));
        ESP_LOGE(TAG, "MISSION: dialog %d, gameMode %d", i, g_gameMode);
    }
    
    ESP_LOGE(TAG, "MISSION: done, gameMode %d, scenario %d", g_gameMode, g_scenarioID);
    vTaskDelete(NULL);
}
#endif

void Input_Tanmatsu_Init(void) {
	Input_Flags_SetBits(INPUT_FLAG_MOUSE_EMUL);
	usb_mouse_start();

#ifndef INPUT_TANMATSU_RELEASE
	char what[32] = "";
	unsigned seconds = 0;
	// Check for crashed autorun run from previous boot
	autorun_check_crashed();
	if (autorun_read(what, sizeof(what), &seconds)) {
		autorun_active = true;
		autorun_marker_create();
		autorun_seconds = seconds;
		autorun_start_ticks = xTaskGetTickCount();
		ESP_LOGI(TAG, "AUTORUN armed for %u seconds", seconds);
		// Independent exit task: works even when the engine never calls the pump.
		xTaskCreate(autorun_exit_task, "autorun", 2048, NULL, 1, NULL);
		if (strcmp(what, "keys") == 0) {
			xTaskCreate(autorun_keys_task, "keys", 4096, NULL, 1, NULL);
		}
		if (strcmp(what, "mission") == 0) {
			xTaskCreate(autorun_mission_task, "mission", 4096, NULL, 1, NULL);
		}
	}
#endif
}

int Input_Tanmatsu_GetAutorunVolume(void) {
#ifndef INPUT_TANMATSU_RELEASE
	return autorun_volume;
#else
	return -1;
#endif
}

int Input_Tanmatsu_GetAutorunTone(void) {
#ifndef INPUT_TANMATSU_RELEASE
	return strcmp(autorun_what, "tone") == 0;
#else
	return 0;
#endif
}

void Input_Tanmatsu_Pump(void) {
	// USB mouse: relative motion → absolute cursor position, then engine event.
	usb_mouse_t mouse = {0};
	if (usb_mouse_poll(&mouse)) {
		// Do nothing when nothing moved and no buttons changed.
		if (mouse.dx != 0 || mouse.dy != 0) {
			int x = g_mouseX + mouse.dx;
			int y = g_mouseY + mouse.dy;
			// Clamp to 320x200 (Dune II screen).
			if (x < 0) x = 0;
			if (x > 319) x = 319;
			if (y < 0) y = 0;
			if (y > 199) y = 199;
			bool left = (mouse.buttons & 0x01) != 0;
			bool right = (mouse.buttons & 0x02) != 0;
			Mouse_EventHandler(x, y, left, right);
		}
		// Mouse buttons with MOUSE_EMUL flag: engine only handles buttons
		// when flag is NOT set, so we call Input_HandleInput ourselves.
		// Call on EVERY poll so releases are seen too.
		uint16_t input = Mouse_CheckButtons(mouse.buttons & 0x03);
		if (input != 0x2D) {  // 0x2D = "no change"
			Input_HandleInput(input);
		}
	}

	QueueHandle_t queue = NULL;
	if (bsp_input_get_queue(&queue) != ESP_OK || queue == NULL) {
		return;
	}

	bsp_input_event_t event;
	while (xQueueReceive(queue, &event, QUEUE_TIMEOUT_MS) == pdTRUE) {
		if (event.type == INPUT_EVENT_TYPE_SCANCODE) {
			uint32_t sc = event.args_scancode.scancode;
			uint8_t release_bit = ((sc & BSP_INPUT_SCANCODE_RELEASE_MODIFIER) ? 0x80 : 0x00);
			uint32_t sc_low = sc & 0x7F;  // Clear release bit for low byte.

			// ESCAPED scancodes (0xE0 prefix): arrow keys 0xE048/4B/4D/50.
			if ((sc & 0xFF00) == 0xE000) {
				Input_EventHandler(0xE0);  // Escape code.
				Input_EventHandler((uint8_t)(sc_low | release_bit));
				// Track arrow key hold for repeat.
				if (sc_low == 0x48 || sc_low == 0x4B || sc_low == 0x4D || sc_low == 0x50) {
					int idx = (sc_low == 0x48) ? 0 : (sc_low == 0x4B) ? 1 : (sc_low == 0x4D) ? 2 : 3;
					if (release_bit) {
						s_arrows[idx].press_tick = 0;  // Key released.
					} else {
						s_arrows[idx].press_tick = xTaskGetTickCount();
						s_arrows[idx].last_repeat_tick = xTaskGetTickCount();
						s_arrows[idx].arrow_scancode = sc_low;
					}
				}
			} else {
				Input_EventHandler((uint8_t)(sc_low | release_bit));
			}
		}
		// NAVIGATION events: ignore arrows (SCONCODE path handles them);
		// volume, space, power handled below.
		else if (event.type == INPUT_EVENT_TYPE_NAVIGATION) {
			if (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP) {
				float vol = 1.0f;
				bsp_audio_get_volume(&vol);
				vol += 0.1f;
				if (vol > 1.0f) vol = 1.0f;
				bsp_audio_set_volume(vol);
			} else if (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN) {
				float vol = 1.0f;
				bsp_audio_get_volume(&vol);
				vol -= 0.1f;
				if (vol < 0.0f) vol = 0.0f;
				bsp_audio_set_volume(vol);
			} else if (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_SPACE_L && event.args_navigation.state) {
				Input_EventHandler(0x52);  // KP0 press → left click under MOUSE_EMUL.
				Input_EventHandler(0x52 | 0x80);  // KP0 release.
			} else if (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_SPACE_R && event.args_navigation.state) {
				Input_EventHandler(0x53);  // KPDOT press → right click under MOUSE_EMUL.
				Input_EventHandler(0x53 | 0x80);  // KPDOT release.
			}
		} else if (event.type == INPUT_EVENT_TYPE_ACTION) {
			if (event.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON && event.args_action.state) {
				bsp_device_restart_to_launcher();
			}
		}
		// KEYBOARD (ascii) events: ignore (games read SCANCODE only).
	}

	// Arrow key hold-repeat: synthesize repeated key presses while held.
	TickType_t now = xTaskGetTickCount();
	for (int i = 0; i < 4; i++) {
		if (s_arrows[i].press_tick == 0) continue;  // Not held.
		uint32_t held_ms = (now - s_arrows[i].press_tick) * portTICK_PERIOD_MS;
		if (held_ms < ARROW_REPEAT_START_MS) continue;  // Too early.
		
		// Growing speed: start at 200ms gap, accelerate to 50ms over 2 seconds.
		uint32_t repeat_gap_ms = ARROW_REPEAT_MAX_MS;
		if (held_ms > 500) {
			repeat_gap_ms = ARROW_REPEAT_MAX_MS - ((held_ms - 500) * (ARROW_REPEAT_MAX_MS - ARROW_REPEAT_MIN_MS) / 1500);
			if (repeat_gap_ms < ARROW_REPEAT_MIN_MS) repeat_gap_ms = ARROW_REPEAT_MIN_MS;
		}
		
		// Growing step: 1, 2, 4, 8 pixels as time passes (capped at 8 to avoid jumping over buttons).
		int step = 1;
		if (held_ms > 800) step = 8;
		else if (held_ms > 600) step = 4;
		else if (held_ms > 400) step = 2;
		
		if ((now - s_arrows[i].last_repeat_tick) * portTICK_PERIOD_MS >= repeat_gap_ms) {
			s_arrows[i].last_repeat_tick = now;
			// Send repeat: Input_EventHandler will translate it.
			for (int j = 0; j < step; j++) {
				Input_EventHandler(0xE0);
				Input_EventHandler(s_arrows[i].arrow_scancode);
			}
		}
	}
}