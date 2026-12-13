// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// OpenDUNE for Tanmatsu, build 1: eyes only. Brings up the badge, finds the
// game data on the SD card, keeps a log and a crash record on the card, and
// beats a heartbeat so a hang shows up in the log. The engine arrives in
// build 2 (components/opendune); upstream stays unmodified.

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/input.h"
#include "bsp/power.h"
#include "bsp/storage.h"
#include "input_tanmatsu.h"
#include "od_crashlog.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "od_tanmatsu.h"
#include "pax_fonts.h"
#include "pax_gfx.h"
#include "pax_text.h"
#include "sdlog.h"

// Engine main, renamed by -Dmain=od_engine_main in components/opendune/CMakeLists.txt.
extern int od_engine_main(int argc, char** argv);

static char const TAG[] = "main";

// Draws a screen with a title, a message and a footer. Only used before the
// engine owns the display.
static void show_screen(const char* message, const char* footer) {
    size_t                     h_res = 0, v_res = 0;
    bsp_display_color_format_t format = 0;
    bsp_display_endianness_t   endian = 0;
    if (bsp_display_get_parameters(&h_res, &v_res, &format, &endian) == ESP_OK) {
        pax_buf_t fb = {0};
        pax_buf_init(&fb, NULL, h_res, v_res, PAX_BUF_16_565RGB);
        pax_buf_reversed(&fb, endian == BSP_DISPLAY_ENDIAN_BIG);
        switch (bsp_display_get_default_rotation()) {
            case BSP_DISPLAY_ROTATION_90:
                pax_buf_set_orientation(&fb, PAX_O_ROT_CCW);
                break;
            case BSP_DISPLAY_ROTATION_180:
                pax_buf_set_orientation(&fb, PAX_O_ROT_HALF);
                break;
            case BSP_DISPLAY_ROTATION_270:
                pax_buf_set_orientation(&fb, PAX_O_ROT_CW);
                break;
            default:
                break;
        }
        pax_background(&fb, 0xFF000000);
        pax_draw_text(&fb, 0xFFFF4040, pax_font_sky_mono, 24, 48, 40, "OpenDUNE");
        pax_draw_text(&fb, 0xFFFFFFFF, pax_font_sky_mono, 16, 48, 80, message);
        pax_draw_text(&fb, 0xFFA0A0A0, pax_font_sky_mono, 16, 48, pax_buf_get_height(&fb) - 56, footer);
        bsp_display_blit(0, 0, h_res, v_res, pax_buf_get_pixels(&fb));
        bsp_display_wait(UINT32_MAX);
        pax_buf_destroy(&fb);
    }
}

// Shows a message on the panel until a key is pressed, then returns to the
// launcher.
static void fatal_message(const char* message) {
    ESP_LOGE(TAG, "%s", message);
    show_screen(message, "Press any key to return to the launcher");

    QueueHandle_t queue = NULL;
    if (bsp_input_get_queue(&queue) == ESP_OK) {
        bsp_input_event_t event;
        // A key that was held when the screen came up must not close it with
        // its release: wait a moment, forget what came in, take presses only.
        vTaskDelay(pdMS_TO_TICKS(500));
        xQueueReset(queue);
        while (xQueueReceive(queue, &event, portMAX_DELAY) == pdTRUE) {
            if (event.type == INPUT_EVENT_TYPE_KEYBOARD
                || (event.type == INPUT_EVENT_TYPE_NAVIGATION && event.args_navigation.state)) {
                break;
            }
        }
    }
    bsp_device_restart_to_launcher();
}

// The BSP owns the SD card. A card that was busy in the launcher a moment ago
// can need a second try.
static esp_err_t mount_sd_card(void) {
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 3; attempt++) {
        // More open files than the BSP's default of 10: the log, the crash
        // record and, from build 2 on, the engine's PAK archives.
        err = bsp_storage_mount_advanced(BSP_STORAGE_TYPE_SDCARD, OD_SD_MOUNT, 32, false);
        if (err == ESP_OK) {
            return ESP_OK;
        }
        ESP_LOGW(TAG, "SD mount attempt %d failed: %s", attempt + 1, esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return err;
}

static bool file_exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

// Beats once every 10 seconds: free heap and the low-water mark. A hang or a
// leak shows up in the log on the card.
static void heartbeat_task(void* arg) {
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        ESP_LOGI(TAG, "heartbeat: free heap %u bytes, %u bytes in the largest block, low water %u",
                 (unsigned)esp_get_free_heap_size(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                 (unsigned)xPortGetMinimumEverFreeHeapSize());
    }
}

void app_main(void) {
    esp_err_t res = nvs_flash_init();
    if (res == ESP_ERR_NVS_NO_FREE_PAGES || res == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    const bsp_configuration_t bsp_configuration = {
        .display =
            {
                .requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB,
                .num_fbs                = 2,  // the PPA draws into one while the other is on screen
            },
    };
    res = bsp_device_initialize(&bsp_configuration);
    if (res != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize BSP: %s", esp_err_to_name(res));
        return;
    }

    // No network play yet: keep the radio off so SD card reads do not stall.
    bsp_radio_state_t radio_state = BSP_POWER_RADIO_STATE_OFF;
    bsp_power_get_radio_state(&radio_state);
    if (radio_state != BSP_POWER_RADIO_STATE_OFF) {
        bsp_power_set_radio_state(BSP_POWER_RADIO_STATE_OFF);
    }

    if (mount_sd_card() != ESP_OK) {
        fatal_message("No SD card found.\n\nCopy the OpenDUNE game data to " OD_CARD_DIR " on the SD card.");
        return;
    }

    mkdir(OD_DATA_DIR, 0777);
#ifndef OD_RELEASE
    // The P4 has no serial console on the Tanmatsu: keep the log on the card.
    sdlog_start(OD_DATA_DIR "/log.txt", OD_DATA_DIR "/log.old.txt");
    // The engine's own messages. With picolibc, stderr is a plain global
    // pointer that shares one static stream with stdout, and freopen() on
    // that does not take: point it at a new stream instead.
    FILE* engine_log = fopen(OD_DATA_DIR "/stderr.txt", "w");
    if (engine_log != NULL) {
        setvbuf(engine_log, NULL, _IONBF, 0);
        stderr = engine_log;
    }
#endif
    ESP_LOGI(TAG, "OpenDUNE for Tanmatsu starting, build 1 (eyes only)");

#ifndef OD_RELEASE
    // The report of the last crash, if any (crashlog.h).
    bool crashed = crashlog_report();
    crashed     = crashlog_report_stall() || crashed;
    if (crashed) {
        ESP_LOGW(TAG, "The previous run did not end well; see above.");
    }
#endif

    if (!file_exists(OD_DATA_DIR "/DUNE.PAK")) {
        fatal_message("Game data not found.\n\n"
                      "Copy the freeware Dune II PAK set\n"
                      "(DUNE.PAK, ENGLISH.PAK, SCENARIO.PAK, ...)\n"
                      "to " OD_CARD_DIR " on the SD card.");
        return;
    }
    ESP_LOGI(TAG, "Game data found in %s", OD_DATA_DIR);

    xTaskCreatePinnedToCore(heartbeat_task, "heartbeat", 3072, NULL, 1, NULL, 0);

    // The engine reads opendune.ini and writes dune.cfg in CWD (opendune.c:1304,1327).
    if (chdir(OD_DATA_DIR) != 0) {
        ESP_LOGE(TAG, "chdir %s failed", OD_DATA_DIR);
    }

    ESP_LOGI(TAG, "Starting OpenDUNE engine");
    Input_Tanmatsu_Init();
    od_engine_main(0, NULL);
    ESP_LOGE(TAG, "Engine returned unexpectedly");
    bsp_device_restart_to_launcher();
}

void __wrap_exit(int status) {
    ESP_LOGW(TAG, "Engine exit called with status %d", status);
    // Build 3 debug: show the crash screen instead of restarting to launcher,
    // so the badge stays in debug mode and we can read the log.
    fatal_message("Engine exit called");
}
