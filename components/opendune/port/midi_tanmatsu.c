// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// MIDI music driver for the Tanmatsu badge: replaces midi_none.c (silent stub).
// OpenDUNE's mt32mpu.c parses the Dune II XMI music files into raw MIDI
// channel messages and sends them here, packed as status | (data1 << 8) |
// (data2 << 16). We forward them to the OPL3 (components/opl, ymfm) through
// opl_midi_event(); the chip renders at the DSP's 22050 Hz and the audio task
// mixes the result into each output block (dsp_tanmatsu.c calls
// music_tanmatsu_mix()).
//
// Dune II's XMI music uses General MIDI programs (the engine sends program
// changes on channels 1-8), not a Miles AIL timbre bank, so the OPL3's own
// 2-op patches stand in for the instruments.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "types.h"
#include "../../opendune/src/audio/midi.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "opl_chip.h"
#include "opl_midi.h"
#include "music_tanmatsu.h"

static bool s_midi_ready;
static uint32 s_midi_events;

bool midi_init(void) {
    // The engine calls this once per game session, from MPU_Init()
    // (mt32mpu.c:898). Reset the chip for the DSP's output rate, and load the
    // Westwood AdLib instrument bank (warcraft2.ad, from Duke3D's libADLMIDI
    // fm_banks/ail) so the OPL3 has timbres to play: Dune II's XMI music sends
    // program changes on channels 1-8, and without a bank opl_midi's note_on()
    // drops every note.
    static const uint8_t bank[] = {
        #include "warcraft2_ad.h"
    };
    bool ok = opl_midi_load_bank(bank, sizeof(bank));
    ESP_LOGI("music", "opl_midi_load_bank: %s (%d bytes)", ok ? "ok" : "FAILED", (int)sizeof(bank));
    opl_midi_reset(22050);
    s_midi_ready = true;
    return true;
}

void midi_uninit(void) {
    opl_midi_all_off();
    s_midi_ready = false;
}

void midi_send(uint32 data) {
    if (!s_midi_ready) return;
    s_midi_events++;
    // Packed by MPU_Send() (mt32mpu.c:94): status, data1, data2.
    opl_midi_event((uint8_t)(data & 0xFF),
                   (uint8_t)((data >> 8) & 0xFF),
                   (uint8_t)((data >> 16) & 0xFF));
}

uint16 midi_send_string(const uint8* data, uint16 len) {
    VARIABLE_NOT_USED(data);
    VARIABLE_NOT_USED(len);
    // System-exclusive dumps: the OPL3 has nothing for them. Consume and count
    // them as handled, exactly like the engine's midi_none.c stub does.
    return len;
}

void midi_reset(void) {
    if (!s_midi_ready) return;
    opl_midi_all_off();
}

// Called from the DSP audio task: add the OPL3's music for `frames` stereo
// frames to `stereo` (16-bit signed, interleaved), times gain/128.
void music_tanmatsu_mix(int16_t* stereo, int frames) {
    if (!s_midi_ready) return;
    opl_chip_render_i16(stereo, frames, 128);
    // Every 30 s: how many MIDI events arrived, and did the render produce
    // anything non-zero.
    static uint32 last_report = 0;
    uint32 now = xTaskGetTickCount() * portTICK_PERIOD_MS;
    if (now - last_report > 30000) {
        last_report = now;
        int32_t probe[4] = {0, 0, 0, 0};
        opl_chip_render(probe, 2, 128);
        // Count non-zero samples in the real mix block.
        int non_zero = 0;
        for (int i = 0; i < frames * 2; i++) if (stereo[i] != 0) non_zero++;
        ESP_LOGI("music", "events=%u probe L=%d R=%d block_nonzero=%d/%d",
                 (unsigned)s_midi_events, probe[0], probe[1], non_zero, frames * 2);
    }
}