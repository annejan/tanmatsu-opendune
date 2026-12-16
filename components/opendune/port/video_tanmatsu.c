// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Video driver for the Tanmatsu badge: the engine's 320x200 8-bit picture
// goes straight to the panel through display.c, which turns it into RGB565
// with the engine's own palette (the PPA's L8 colour look-up table, added to
// the ESP-IDF driver by components/esp_driver_ppa) and scales and rotates it
// onto the 480x800 portrait DPI panel.
//
// Build 2 decisions (NOTES.md, "Build 2 design"):
// - Video_GetFrameBuffer() returns one L8 buffer for every size. gfx.c only
//   takes SCREEN_0 (0xFA00 = 64000 bytes) from it and calloc's the other
//   three screens itself (gfx.c:174-184); video_sdl2.c does the same with a
//   single buffer of width * (height + 4) bytes (video_sdl2.c:362), which is
//   what this port allocates.
// - Video_SetOffset() is a no-op. It is the VGA CRTC start-address register:
//   the SDL2 backend only stores it for its own repaint path
//   (video_sdl2.c:743) and the engine uses it for the explosion screen
//   shake (explosion.c:141,148). Emulating it would mean wrap-copying the
//   frame buffer on every call; not worth it in build 2.
// - Video_Mouse_SetPosition()/SetRegion() are no-ops. The engine draws the
//   cursor into SCREEN_0 itself (gui.c:3924) and tracks the position in
//   g_mouseX/Y under INPUT_FLAG_MOUSE_EMUL (mouse.c:91).
// - Video_Tick() presents synchronously: the engine renders into the one
//   frame buffer, so the PPA must have finished reading it before the next
//   frame overwrites it. display_present_l8_async() plus a wait per frame.
//   Double-buffered async presenting can come after playtest.
// - Video_Tick() is driven by the engine's own timer, not by the main loop:
//   opendune.c:1169 Timer_Add(Video_Tick, 1000000 / frame_rate, true),
//   frame_rate default 60 from opendune.ini.

#include <stdbool.h>  // First, so `bool` is _Bool here and the engine's
                      // types.h:112 typedef is skipped (#ifndef bool).
#include <stdlib.h>
#include <string.h>

#include "types.h"  // Engine typedefs: uint8, uint16, uint32, bool.
/* Engine headers reached by relative path: opendune/src is deliberately NOT
 * an include dir (its src/string.h would shadow the system <string.h>). */
#include "../../../opendune/src/video/video.h"  // Engine video.h, the API to implement.
#include "display.h"
#include "input_tanmatsu.h"

#include "esp_log.h"
#include "esp_timer.h"

#define OD_SCREEN_WIDTH  320
#define OD_SCREEN_HEIGHT 200

// The SDL2 backend keeps width * (height + 4) bytes for its frame buffer
// (video_sdl2.c:362); match that so any engine overshoot past the 64000-byte
// SCREEN_0 size is safe.
#define OD_FRAMEBUFFER_BYTES ((size_t)OD_SCREEN_WIDTH * (OD_SCREEN_HEIGHT + 4))

static const char* TAG = "od-video";

static uint8_t* s_framebuffer = NULL;  // L8 picture the engine draws into
static uint32_t s_palette[256];         // ARGB8888 entries (0xAARRGGBB)
static bool     s_initialized  = false;

// Frame rate measurement (debug build only).
#ifndef INPUT_TANMATSU_RELEASE
static uint32_t s_frame_count = 0;
static int64_t s_total_time_us = 0;
static int64_t s_max_time_us = 0;
static int64_t s_last_log_us = 0;
#endif

bool Video_Init(int screen_magnification, VideoScaleFilter filter)
{
	(void)screen_magnification;
	(void)filter;

	if (s_initialized) {
		return true;
	}

	// display_init() sizes the picture for display.c's scale/rotate pass and
	// brings up the panel; the L8 picture is 320x200 (SCREEN_0, gfx.c:184).
	if (display_init(OD_SCREEN_WIDTH, OD_SCREEN_HEIGHT) != ESP_OK) {
		ESP_LOGE(TAG, "display_init failed");
		return false;
	}

	s_framebuffer = display_alloc_l8_buffer(OD_SCREEN_WIDTH, OD_SCREEN_HEIGHT + 4);
	if (s_framebuffer == NULL) {
		ESP_LOGE(TAG, "No memory for the frame buffer");
		return false;
	}

	memset(s_palette, 0, sizeof(s_palette));
	s_initialized = true;
	ESP_LOGI(TAG, "Video up: %dx%d L8, %u-byte frame buffer",
	         OD_SCREEN_WIDTH, OD_SCREEN_HEIGHT, (unsigned)OD_FRAMEBUFFER_BYTES);
	return true;
}

void Video_Uninit(void)
{
	// The engine never uninitialises video in normal operation; quitting
	// goes through exit(), which the port wraps into a restart to the
	// launcher (main.c), so there is nothing to tear down here.
}

void Video_Tick(void)
{
	if (!s_initialized) {
		return;
	}

#ifndef INPUT_TANMATSU_RELEASE
	int64_t start_us = esp_timer_get_time();
#endif

	// Pump badge input into the engine before presenting. Single-threaded:
	// Video_Tick runs on the engine thread via the timer, and Input_EventHandler
	// is called directly (no injection layer). See NOTES.md "Build 3 input pump".
	Input_Tanmatsu_Pump();

	// Synchronous present: wait until the PPA has read the frame buffer
	// before the engine renders the next frame into it.
	display_present_l8_async(s_framebuffer, s_palette);
	display_present_wait();

#ifndef INPUT_TANMATSU_RELEASE
	int64_t end_us = esp_timer_get_time();
	int64_t delta_us = end_us - start_us;
	s_frame_count++;
	s_total_time_us += delta_us;
	if (delta_us > s_max_time_us) {
		s_max_time_us = delta_us;
	}
	
	// Log once every 10 seconds.
	if (end_us - s_last_log_us >= 10000000) {  // 10 s in microseconds.
		if (s_frame_count > 0) {
			int64_t avg_us = s_total_time_us / s_frame_count;
			ESP_LOGI(TAG, "Frame rate: %u frames in 10s, avg %lld us/tick, max %lld us", 
			         s_frame_count, avg_us, s_max_time_us);
		}
		s_frame_count = 0;
		s_total_time_us = 0;
		s_max_time_us = 0;
		s_last_log_us = end_us;
	}
#endif
}

void Video_SetPalette(void *palette, int from, int length)
{
	uint8_t *p = (uint8_t *)palette;
	int      i;

	// The engine hands over VGA triples of 6-bit values (video_sdl2.c does
	// the same conversion): each channel is (v * 0x41) >> 4, an 8-bit value.
	for (i = from; i < from + length; i++) {
		uint32_t r = (uint32_t)(p[0] & 0x3F) * 0x41;
		uint32_t g = (uint32_t)(p[1] & 0x3F) * 0x41;
		uint32_t b = (uint32_t)(p[2] & 0x3F) * 0x41;
		s_palette[i] = 0xFF000000u | ((r >> 4) << 16) | ((g >> 4) << 8) | (b >> 4);
		p += 3;
	}
}

void Video_Mouse_SetPosition(uint16 x, uint16 y)
{
	(void)x;
	(void)y;
	// The engine tracks the cursor itself under MOUSE_EMUL and draws it
	// into SCREEN_0 (gui.c:3924); there is no hardware cursor to move.
}

void Video_Mouse_SetRegion(uint16 minX, uint16 maxX, uint16 minY, uint16 maxY)
{
	(void)minX;
	(void)maxX;
	(void)minY;
	(void)maxY;
	// Likewise: no region clipping needed, the engine does it in software.
}

void Video_SetOffset(uint16 offset)
{
	(void)offset;
	// VGA CRTC start address; only the explosion shake uses it. See above.
}

void *Video_GetFrameBuffer(uint16 size)
{
	(void)size;
	// One buffer for every screen size, like video_sdl2.c:362.
	return s_framebuffer;
}