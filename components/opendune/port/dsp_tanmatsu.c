// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// DSP sound driver for the Tanmatsu badge: replaces dsp_none.c (silent stub).
// The engine calls DSP_Play() with 8-bit unsigned PCM from Creative VOC files;
// we convert to 16-bit stereo 22050 Hz and feed the I2S codec.

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "input_tanmatsu.h"
#include "types.h"
#include "../../opendune/src/audio/dsp.h"
#include "../../opendune/src/os/endian.h"
#include "music_tanmatsu.h"

#include "bsp/audio.h"
#include "driver/i2s_common.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static char const TAG[] = "dsp";

#define SAMPLE_RATE 22050
#define BLOCK_FRAMES 512

static i2s_chan_handle_t i2s_handle = NULL;
static volatile bool running = false;
static TaskHandle_t audio_task_handle = NULL;
static int volume = 50;  // Percent 0-100, as bsp_audio_set_volume wants; same as
                         // BSP's own init default. Overridden by the third line of
                         // autorun.txt in debug builds.
static volatile bool tone_mode = false;  // Test: 1000 Hz sine for 2 s.

static uint8_t *play_buffer = NULL;
static volatile uint32_t play_buffer_len = 0;
static volatile uint32_t play_buffer_cap = 0;  // Capacity (not length) of play_buffer.
static volatile bool play_status = false;
static volatile uint32_t play_sample_rate = SAMPLE_RATE;
static volatile uint32_t play_frame = 0;  // Frame counter for resampling (set to 0 in DSP_Play).
static SemaphoreHandle_t buffer_mutex = NULL;

static int16_t block[BLOCK_FRAMES * 2];

static void audio_task_entry(void* arg) {
    (void)arg;

    // Test tone: 3 bursts of 2 s of 1000 Hz sine, 2 s silence between.
    // Starts 20 s after DSP_Init so the microphone has time to record.
    if (tone_mode) {
        vTaskDelay(pdMS_TO_TICKS(20000));
        for (int burst = 0; burst < 3; burst++) {
            ESP_LOGI(TAG, "TONE start %d", burst + 1);
            int32_t phase = 0;
            for (int i = 0; i < 2 * SAMPLE_RATE / BLOCK_FRAMES; i++) {
                for (int j = 0; j < BLOCK_FRAMES; j++) {
                    int16_t s = (int16_t)(8000.0f * sinf(2.0f * (float)M_PI * 1000.0f * (float)phase / (float)SAMPLE_RATE));
                    block[j * 2] = s;
                    block[j * 2 + 1] = s;
                    phase++;
                }
                const uint8_t *data = (const uint8_t *)block;
                size_t remaining = sizeof(block);
                while (remaining > 0) {
                    size_t written = 0;
                    i2s_channel_write(i2s_handle, data, remaining, &written, 200);
                    data += written;
                    remaining -= written;
                }
            }
            ESP_LOGI(TAG, "TONE end %d", burst + 1);
            if (burst < 2) vTaskDelay(pdMS_TO_TICKS(2000));
        }
        // FreeRTOS task must never return: delete self.
        audio_task_handle = NULL;
        vTaskDelete(NULL);
    }

    while (running) {
        // Fill one block: 8-bit unsigned → 16-bit stereo, resample to SAMPLE_RATE.
        xSemaphoreTake(buffer_mutex, portMAX_DELAY);
        uint32_t resample_ratio = (play_sample_rate * 65536) / SAMPLE_RATE;
        for (uint32_t i = 0; i < BLOCK_FRAMES; i++) {
            uint32_t src_pos = (play_frame * resample_ratio) >> 16;
            if (play_status && play_buffer_len > 0 && src_pos < play_buffer_len) {
                uint8_t sample = play_buffer[src_pos];
                int16_t s16 = ((int16_t)sample - 128) << 8;
                block[i * 2] = s16;
                block[i * 2 + 1] = s16;
            } else {
                block[i * 2] = 0;
                block[i * 2 + 1] = 0;
            }
            play_frame++;
        }
        xSemaphoreGive(buffer_mutex);

        // Add the OPL3 music for this block (midi_tanmatsu.c -> components/opl).
        music_tanmatsu_mix(block, BLOCK_FRAMES);

        // Write ALL of the block; codec clock runs this task.
        const uint8_t *data = (const uint8_t *)block;
        size_t remaining = sizeof(block);
        while (remaining > 0 && running) {
            size_t written = 0;
            esp_err_t res = i2s_channel_write(i2s_handle, data, remaining, &written, 200);
            if (res == ESP_ERR_INVALID_STATE) {
                // Something disabled the channel under us; bring it back.
                if (i2s_channel_enable(i2s_handle) == ESP_OK) {
                    bsp_audio_set_amplifier(true);
                }
                vTaskDelay(1);  // at least one tick; pdMS_TO_TICKS(2) is 0 at 100 Hz
            } else if (res == ESP_ERR_TIMEOUT) {
                // Codec not consuming: block write timed out.
                static uint32_t timeout_count = 0;
                if (++timeout_count % 100 == 1) {
                    ESP_LOGW(TAG, "I2S write timeout %u times", timeout_count);
                }
                data += written;
                remaining -= written;
            } else if (res != ESP_OK && written == 0) {
                ESP_LOGW(TAG, "I2S write failed: 0x%x", res);
                vTaskDelay(1);
                break;
            } else {
                data += written;
                remaining -= written;
            }
        }

        // One sound played to its end: stop.
        xSemaphoreTake(buffer_mutex, portMAX_DELAY);
        if (play_status && play_frame * ((play_sample_rate * 65536) / SAMPLE_RATE) / 65536 >= play_buffer_len) {
            play_status = false;
            play_frame = 0;
            ESP_LOGI(TAG, "Sound finished");
        }
        xSemaphoreGive(buffer_mutex);
    }
}

void DSP_Stop(void) {
    xSemaphoreTake(buffer_mutex, portMAX_DELAY);
    play_buffer_len = 0;
    play_status = false;
    play_frame = 0;
    xSemaphoreGive(buffer_mutex);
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
    play_buffer_cap = 0;
    if (buffer_mutex) {
        vSemaphoreDelete(buffer_mutex);
        buffer_mutex = NULL;
    }
}

bool DSP_Init(void) {
    buffer_mutex = xSemaphoreCreateMutex();
    if (buffer_mutex == NULL) {
        ESP_LOGE(TAG, "Failed to create mutex");
        return false;
    }

    // Check for autorun volume override.
    int vol = Input_Tanmatsu_GetAutorunVolume();
    ESP_LOGI(TAG, "Autorun volume from input: %d", vol);
    if (vol >= 0 && vol <= 100) {
        volume = vol;
        ESP_LOGI(TAG, "Applied autorun volume override: %d", vol);
    }

    esp_err_t err = bsp_audio_get_i2s_handle(&i2s_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No I2S handle: %s", esp_err_to_name(err));
        vSemaphoreDelete(buffer_mutex);
        buffer_mutex = NULL;
        return false;
    }

    // The BSP brings the codec up at 44100 Hz already. Say so anyway in case
    // that default moves; the clock can only change while the channel is off.
    esp_err_t dis = i2s_channel_disable(i2s_handle);
    ESP_LOGI(TAG, "i2s_channel_disable: 0x%x", dis);
    if (dis == ESP_OK) {
        err = bsp_audio_set_rate(SAMPLE_RATE);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Failed to set the sample rate: 0x%x", err);
        }
        err = i2s_channel_enable(i2s_handle);
        ESP_LOGI(TAG, "i2s_channel_enable: 0x%x", err);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to re-enable the I2S channel: 0x%x", err);
            vSemaphoreDelete(buffer_mutex);
            buffer_mutex = NULL;
            return false;
        }
    }

    // bsp_audio_set_volume takes a percentage 0-100 (BSP calls it with 50.0),
    // NOT a 0.0-1.0 fraction. Passing 0.6 meant 0.6 percent: the bottom of
    // the codec's dB range, silent. 60 percent is about -42 dB.
    bsp_audio_set_volume((float)volume);
    {
        float got = -1.0f;
        esp_err_t gre = bsp_audio_get_volume(&got);
        ESP_LOGI(TAG, "Set volume to %d, codec now %.2f (get 0x%x)", volume, got, gre);
    }
    bsp_audio_set_amplifier(true);
    ESP_LOGI(TAG, "Amplifier enabled");

    play_buffer_len = 0;
    play_buffer_cap = 0;
    play_status = false;
    play_sample_rate = SAMPLE_RATE;
    play_frame = 0;

    // Check for test tone mode.
    tone_mode = Input_Tanmatsu_GetAutorunTone();

    running = true;
    BaseType_t res = xTaskCreatePinnedToCore(audio_task_entry, "dsp", 4096, NULL, 3, &audio_task_handle, 1);
    if (res != pdPASS) {
        ESP_LOGE(TAG, "Failed to create audio task");
        running = false;
        bsp_audio_set_amplifier(false);
        vSemaphoreDelete(buffer_mutex);
        buffer_mutex = NULL;
        return false;
    }

    ESP_LOGI(TAG, "DSP initialized: %d Hz, 16-bit stereo, volume %d", SAMPLE_RATE, volume);
    return true;
}

void DSP_Play(const uint8* data) {
    xSemaphoreTake(buffer_mutex, portMAX_DELAY);
    play_buffer_len = 0;
    play_status = false;
    play_frame = 0;
    xSemaphoreGive(buffer_mutex);

    // Creative VOC format: skip header (20 bytes), check sound card ID
    data += READ_LE_UINT16(data + 20);

    if (*data != 1) return;  // Not sound data

    // Extract sample count: 24-bit LE at offset 0, shift right 8 bits
    uint32_t sample_count = (READ_LE_UINT32(data) >> 8) - 2;
    
    // Extract sample rate: byte at offset 4 is (256 - rate/1000)
    uint32_t src_rate = 1000000 / (256 - data[4]);

    // Allocate buffer if needed (only when capacity grows).
    if (sample_count > play_buffer_cap) {
        xSemaphoreTake(buffer_mutex, portMAX_DELAY);
        free(play_buffer);
        play_buffer = heap_caps_malloc(sample_count, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        play_buffer_cap = sample_count;
        xSemaphoreGive(buffer_mutex);
        if (play_buffer == NULL) {
            ESP_LOGE(TAG, "Failed to allocate %u bytes for audio", sample_count);
            return;
        }
    }

    // Copy 8-bit unsigned PCM data (starts at offset 6)
    xSemaphoreTake(buffer_mutex, portMAX_DELAY);
    memcpy(play_buffer, data + 6, sample_count);
    play_buffer_len = sample_count;
    play_sample_rate = src_rate;
    play_frame = 0;
    play_status = true;
    xSemaphoreGive(buffer_mutex);

    ESP_LOGD(TAG, "DSP_Play: %u samples at %u Hz", sample_count, src_rate);
}

int DSP_GetVolume(void) {
    return volume;
}

uint8_t DSP_GetStatus(void) {
    return play_status ? 2 : 0;
}