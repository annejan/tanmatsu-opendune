// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Set up presenting a landscape RGB565 picture of width x height on the panel.
/// The picture is scaled up by the largest factor that fits (in steps of 1/16
/// with the PPA, whole steps without), rotated to match the panel and centred.
esp_err_t display_init(size_t width, size_t height);

/// Change the size of the pictures display_present() gets, between frames.
esp_err_t display_set_picture_size(size_t width, size_t height);

/// Allocate a picture buffer that display_present() can hand to the PPA as-is.
uint16_t* display_alloc_buffer(size_t width, size_t height);

/// Put a picture on the panel. Blocks until the PPA has finished reading it.
void display_present(const uint16_t* picture);

/// Start putting a picture on the panel and return at once. A task on core 1
/// scales and flips it. Do not write the picture until display_present_wait()
/// returns or the next display_present_async() call has returned.
void display_present_async(const uint16_t* picture);

/// Time spent since the last call, in microseconds: on the present task
/// converting 8-bit pictures and scaling, rotating and showing them, and on
/// the caller waiting for the present task to take the next picture.
typedef struct {
    uint32_t frames;
    uint32_t convert_us;
    uint32_t present_us;
    uint32_t wait_us;
} display_stats_t;
void display_take_stats(display_stats_t* out);

/// Allocate an 8-bit picture buffer for display_present_l8_async().
uint8_t* display_alloc_l8_buffer(size_t width, size_t height);

/// Like display_present_async(), for an 8-bit picture and its palette (256
/// ARGB8888 entries). The PPA turns it into RGB565 on the present task. Do not
/// write the picture or the palette until it is done (as above).
void display_present_l8_async(const uint8_t* picture, const uint32_t* palette);

/// Wait until the picture from display_present_async() is on the panel.
void display_present_wait(void);

#ifdef __cplusplus
}
#endif
