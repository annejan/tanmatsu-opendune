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
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "sdlog.h"
#include "input_tanmatsu.h"  // Input_Tanmatsu_Init/Pump (prototypes); DSP_GetVolume comes from dsp_tanmatsu.c.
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

static const char *TAG __attribute__((unused)) = "Input";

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

#ifndef OD_RELEASE
// Unattended test: autorun.txt controls how long the app runs.
static int autorun_volume = -1;
static bool autorun_mission_wrote_ini = false;  // Set only if this run added the key, so the exit can remove it.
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
    if (ok && strcmp(what, "mission") == 0) {
        // The mission run needs past the Mentat PROCEED dialog (build 0c61e87:
        // clicks at (180,180) did not advance). The engine skips it via
        // g_debugSkipDialogs (opendune.c:1049), read from the [opendune]
        // section of opendune.ini (inifile.c:201, ini.c:31). The ini loads
        // after Input_Tanmatsu_Init() (Input_Tanmatsu_Init at main.c:233,
        // Load_IniFile at opendune.c:1304), so writing the file here is in
        // time. Merge: keep any key the player already set.
        const char* ini_dir  = "/sd/opendune/.config/opendune";
        char ini_path[128];
        snprintf(ini_path, sizeof(ini_path), "%s/opendune.ini", ini_dir);
        mkdir(ini_dir, 0777);
        FILE* fi = fopen(ini_path, "r");
        char buf[512] = ""; size_t len = 0;
        if (fi) {
            len = fread(buf, 1, sizeof(buf) - 1, fi);
            buf[len] = '\0';
            fclose(fi);
        }
        bool has_key = strstr(buf, "debug_skip_dialogs") != NULL;
        if (!has_key) {
            FILE* fo = fopen(ini_path, "w");
            if (fo) {
                if (len > 0) fwrite(buf, 1, len, fo);
                fputs("\n[opendune]\ndebug_skip_dialogs = 1\n", fo);
                fclose(fo);
                autorun_mission_wrote_ini = true;  // The exit task removes the key again.
                ESP_LOGI(TAG, "mission: wrote %s debug_skip_dialogs = 1", ini_path);
            }
        } else {
            ESP_LOGI(TAG, "mission: %s already sets debug_skip_dialogs", ini_path);
        }
    }
    return ok && what[0] != '\0';
}

// Remove debug_skip_dialogs = 1 from opendune.ini again, so a release build
// or a human player does not inherit the mission run's dialog skip. Only the
// key we wrote is removed (autorun_mission_wrote_ini). Line-based: the value
// line may or may not start with a space.
static void mission_remove_skip_key(void) {
    const char* ini_path = "/sd/opendune/.config/opendune/opendune.ini";
    FILE* fi = fopen(ini_path, "r");
    if (fi == NULL) return;
    static char buf[512];  // Same size the writer reads with; ini is small.
    size_t len = fread(buf, 1, sizeof(buf) - 1, fi);
    fclose(fi);
    buf[len] = '\0';

    // Find "debug_skip_dialogs" and cut its line.
    char* p = strstr(buf, "debug_skip_dialogs");
    if (p == NULL) return;
    // Cut back to the line start (keep the preceding newline).
    char* line_start = p;
    while (line_start > buf && *(line_start - 1) != '\n') line_start--;
    // Cut forward to the line end.
    char* line_end = strstr(p, "\n");
    size_t cut_from = (size_t)(line_start - buf);
    size_t cut_len = line_end ? (size_t)(line_end + 1 - line_start) : (len - cut_from);
    memmove(line_start, line_start + cut_len, len - (size_t)(line_start - buf) - cut_len + 1);
    len -= cut_len;

    FILE* fo = fopen(ini_path, "w");
    if (fo == NULL) return;
    fwrite(buf, 1, len, fo);
    fclose(fo);
    ESP_LOGI(TAG, "mission: removed debug_skip_dialogs from %s", ini_path);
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

#ifndef OD_RELEASE
static void autorun_exit_task(void* arg) {
    (void)arg;
    ESP_LOGE(TAG, "autorun_exit_task started, will exit after %u s", autorun_seconds);
    vTaskDelay(pdMS_TO_TICKS(autorun_seconds * 1000));
    ESP_LOGE(TAG, "AUTORUN done");
    // Mission run: take debug_skip_dialogs out of opendune.ini before the
    // restart, so the human player does not play without the Mentat dialogs.
    if (autorun_mission_wrote_ini) mission_remove_skip_key();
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

#ifndef OD_RELEASE
// Mission autorun: step table executed by Input_Tanmatsu_Pump() on the game task's
// stack. A separate 4096-byte task overflowed the stack (MCAUSE 0x1b, build 36bf44c):
// space-in-intro goes deeper into the engine than arrow keys did. One step per pump
// call; KEY press at at_ms, release on the next pump call. No vTaskDelay anywhere.
enum mission_kind { MK_KEY, MK_MOVE, MK_DOWN, MK_UP, MK_LOG };
typedef struct {
    uint32_t at_ms;
    uint8_t kind;
    uint16_t a;
    uint16_t b;
} mission_step_t;

// Positions from the engine source:
// - Main menu (opendune.c:428-431 GameLoop_HandleEvents): menu item rows start at
//   minY = g_curWidgetYBase + props->yBase, row height = g_fontCurrent->height.
//   "Play a game" is row 0. g_mouseClickX/Y range check at opendune.c:470.
// - House picker (gui.c:1786-1790 GUI_PickHouse): Atreides widget x=16, y=56,
//   96x104 → click centre (64, 108). y < 200.
// - Mentat dialog (mentat.c:95 GUI_Mentat_ShowDialog): PROCEED widget at (168,168);
//   click centre (180, 180). y < 200.
static const mission_step_t s_mission_steps[] = {
    { 12000, MK_KEY,  0x39, 0xB9 },   // space: skip intro (press here, release next pump)
    { 15000, MK_KEY,  0x39, 0xB9 },   // space again, 3 s later
    { 18000, MK_LOG,  0, 0 },
    { 18500, MK_MOVE, 160, 0 },        // first menu row; y patched at run time
    { 18700, MK_DOWN, 0, 0 },
    { 18900, MK_UP,   0, 0 },
    { 21000, MK_LOG,  0, 0 },
    { 23000, MK_MOVE, 64, 108 },       // Atreides house
    { 23200, MK_DOWN, 0, 0 },
    { 23400, MK_UP,   0, 0 },
    { 25500, MK_LOG,  0, 0 },
    // Five mentat PROCEED clicks, 3 s apart, LOG after each.
    { 28000, MK_MOVE, 180, 180 }, { 28200, MK_DOWN, 0, 0 }, { 28400, MK_UP, 0, 0 }, { 30500, MK_LOG, 0, 0 },
    { 31000, MK_MOVE, 180, 180 }, { 31200, MK_DOWN, 0, 0 }, { 31400, MK_UP, 0, 0 }, { 33500, MK_LOG, 0, 0 },
    { 34000, MK_MOVE, 180, 180 }, { 34200, MK_DOWN, 0, 0 }, { 34400, MK_UP, 0, 0 }, { 36500, MK_LOG, 0, 0 },
    { 37000, MK_MOVE, 180, 180 }, { 37200, MK_DOWN, 0, 0 }, { 37400, MK_UP, 0, 0 }, { 39500, MK_LOG, 0, 0 },
    { 40000, MK_MOVE, 180, 180 }, { 40200, MK_DOWN, 0, 0 }, { 40400, MK_UP, 0, 0 }, { 42500, MK_LOG, 0, 0 },
};
#define MISSION_STEP_COUNT (sizeof(s_mission_steps) / sizeof(s_mission_steps[0]))
static int s_mission_step = 0;
static bool s_mission_key_pending = false;  // press sent; release on next pump call
static bool s_mission_move_pending = false; // cursor moved; button next pump call
#endif
#endif

void Input_Tanmatsu_Init(void) {
	Input_Flags_SetBits(INPUT_FLAG_MOUSE_EMUL);
	usb_mouse_start();

#ifndef OD_RELEASE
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
		// "mission" word: no helper task. The step table runs inside the pump
		// (game task stack); a 4096-byte task overflowed (MCAUSE 0x1b).
	}
#endif
}

int Input_Tanmatsu_GetAutorunVolume(void) {
#ifndef OD_RELEASE
	return autorun_volume;
#else
	return -1;
#endif
}

int Input_Tanmatsu_GetAutorunTone(void) {
#ifndef OD_RELEASE
	return strcmp(autorun_what, "tone") == 0;
#else
	return 0;
#endif
}

void Input_Tanmatsu_Pump(void) {
#ifndef OD_RELEASE
	// Mission autorun: one script step per pump call, on the game task's stack.
	if (autorun_active && strcmp(autorun_what, "mission") == 0) {
		// KEY release: send the release byte on the pump call after the press.
		if (s_mission_key_pending) {
			s_mission_key_pending = false;
			uint16_t rel = Mouse_CheckButtons(0x00);  // keys use scancode path below
			(void)rel;
			// Space press was sent as 0x39; release as 0xB9 (scancode | 0x80).
			Input_EventHandler(0xB9);
		}
		uint32_t ms = (xTaskGetTickCount() - autorun_start_ticks) * portTICK_PERIOD_MS;
		while (s_mission_step < (int)MISSION_STEP_COUNT && s_mission_steps[s_mission_step].at_ms <= ms) {
			const mission_step_t *st = &s_mission_steps[s_mission_step];
			switch (st->kind) {
				case MK_KEY:
					ESP_LOGE(TAG, "MISSION step %d: KEY %02X", s_mission_step, st->a);
					Input_EventHandler((uint8_t)st->a);
					s_mission_key_pending = true;  // release on the next pump call
					break;
				case MK_MOVE: {
					uint16_t y = st->b;
					if (y == 0) {
						// First menu row: y = minY from GameLoop_HandleEvents
						// (opendune.c:429): g_curWidgetYBase + props->yBase.
						y = g_curWidgetYBase + 8;  // widget 21 yBase, small offset
						if (y > 199) y = 199;
					}
					ESP_LOGE(TAG, "MISSION step %d: MOVE (%d,%d)", s_mission_step, st->a, y);
					Mouse_EventHandler(st->a, y, false, false);
					s_mission_move_pending = true;
					break;
				}
				case MK_DOWN: {
					uint16_t in = Mouse_CheckButtons(0x01);
					if (in != 0x2D) Input_HandleInput(in);
					ESP_LOGE(TAG, "MISSION step %d: DOWN", s_mission_step);
					break;
				}
				case MK_UP: {
					uint16_t in = Mouse_CheckButtons(0x00);
					if (in != 0x2D) Input_HandleInput(in);
					ESP_LOGE(TAG, "MISSION step %d: UP", s_mission_step);
					break;
				}
				case MK_LOG:
					sdlog_printf("MISSION: gameMode %d, scenario %d, mouse (%d,%d)",
					             g_gameMode, g_scenarioID, g_mouseX, g_mouseY);
					break;
			}
			s_mission_step++;
		}
	}
#endif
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
			if (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP ||
			    event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN) {
				// bsp_audio_set_volume takes percent 0-100. Track it in a static:
				// bsp_audio_get_volume returns a value scaled by 0.70, so keying
				// off it drifts. Seed from what DSP_Init applied (autorun may set
				// 40, not 100). Like quake/port/q_input.c: +/-5 per press.
				static float vol = -1.0f;
				if (vol < 0.0f) vol = (float)DSP_GetVolume();
				if (!event.args_navigation.state) continue;  // Press only; the release also arrives here.
				vol += (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP) ? 5.0f : -5.0f;
				if (vol < 0.0f) vol = 0.0f;
				if (vol > 100.0f) vol = 100.0f;
				bsp_audio_set_volume(vol);
				ESP_LOGI(TAG, "NAV volume %s -> %.0f", event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP ? "up" : "down", vol);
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