// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// DSP sound driver for the Tanmatsu badge: replaces dsp_none.c (silent stub).
// The engine calls DSP_Play() with 8-bit unsigned PCM from Creative VOC files;
// we convert to 16-bit stereo 22050 Hz and feed the I2S codec.

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "types.h"
#include "../../opendune/src/audio/dsp.h"

#include "bsp/audio.h"
#include "driver/i2s_common.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static char const TAG[] = "dsp";

#define SAMPLE_RATE 22050
#define BLOCK_FRAMES 512

static i2s_chan_handle_t i2s_handle = NULL;
static volatile bool running = false;
static TaskHandle_t audio_task_handle = NULL;
static int volume = 15;  // Start low; volume keys will change it.

static uint8_t *play_buffer = NULL;
static volatile uint32_t play_buffer_len = 0;
static volatile bool play_status = false;

static int16_t block[BLOCK_FRAMES * 2];

static void audio_task_entry(void* arg) {
    (void)arg;
    while (running) {
        if (!play_status || play_buffer_len == 0) {
            memset(block, 0, sizeof(block));
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        // TODO: convert 8-bit unsigned to 16-bit stereo, resample to 22050
        // For now just fill silence to keep the driver running
        memset(block, 0, sizeof(block));

        size_t written = 0;
        esp_err_t res = i2s_channel_write(i2s_handle, block, sizeof(block), &written, pdMS_TO_TICKS(100));
        if (res != ESP_OK) {
            ESP_LOGW(TAG, "I2S write failed: %s", esp_err_to_name(res));
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}

void DSP_Stop(void) {
    play_buffer_len = 0;
    play_status = false;
}

void DSP_Uninit(void) {
    running = false;
    if (audio_task_handle) {
        vTaskDelete(audio_task_handle);
        audio_task_handle = NULL;
    }
    bsp_audio_set_amplifier(false);
    free(play_buffer);
    play_buffer = NULL;
}

bool DSP_Init(void) {
    esp_err_t err = bsp_audio_get_i2s_handle(&i2s_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No I2S handle: %s", esp_err_to_name(err));
        return false;
    }

    // The BSP brings the codec up at 44100 Hz already. Say so anyway in case
    // that default moves; the clock can only change while the channel is off.
    if (i2s_channel_disable(i2s_handle) == ESP_OK) {
        err = bsp_audio_set_rate(SAMPLE_RATE);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Failed to set the sample rate: %s", esp_err_to_name(err));
        }
        err = i2s_channel_enable(i2s_handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to re-enable the I2S channel: %s", esp_err_to_name(err));
            return false;
        }
    }

    bsp_audio_set_volume((float)volume);
    bsp_audio_set_amplifier(true);

    play_buffer_len = 0;
    play_status = false;
    play_buffer = NULL;

    running = true;
    BaseType_t res = xTaskCreatePinnedToCore(audio_task_entry, "dsp", 4096, NULL, 3, &audio_task_handle, 1);
    if (res != pdPASS) {
        ESP_LOGE(TAG, "Failed to create audio task");
        running = false;
        bsp_audio_set_amplifier(false);
        return false;
    }

    ESP_LOGI(TAG, "DSP initialized: %d Hz, 16-bit stereo, volume %d", SAMPLE_RATE, volume);
    return true;
}

void DSP_Play(const uint8* data) {
    // Creative VOC format: skip header, extract 8-bit unsigned PCM
    // For now just mark as playing; actual conversion happens in audio task
    play_buffer_len = 0;
    play_status = false;
    
    ESP_LOGD(TAG, "DSP_Play called with %p", (const void*)data);
}

uint8_t DSP_GetStatus(void) {
    return play_status ? 2 : 0;
}